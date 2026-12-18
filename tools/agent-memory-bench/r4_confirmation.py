"""Locked screen for use only after candidate freeze; no default dataset run."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
from types import SimpleNamespace

import numpy as np
from threadpoolctl import threadpool_limits

from r4_seal_inputs import OBJECTS
from r4_match_quality import graded, loss, measure, survival, unpack
from r4_match_windows import DEPTHS, order
from r4_matched_k1 import frozen, native
from r4_retention import run_encoder
from r4_screen_inputs import require, sha
from r4_screen_layers import lsq
from r4_screen_verify_codecs import normalized, pq_vectors, thq_cost

# Stable SHA256 pins supplement the two Git blob digests in OBJECTS.
TEST = {
    "scidocs": "dcd3d7f77417294bb6f338537f3c28d8a5ea72b30fe6633f407fa85528767e35",
    "nfcorpus": "f8fba6ef3d4dd9c3a242a8ba4ae38276fc3622fce7dcbae764766d564542fd2a",
}


def pinned(root, name):
    paths = []
    for repo, rev, filename, size, expected in OBJECTS:
        if repo.split("/")[-1] not in (name, name+"-qrels"):
            continue
        file = root / (repo.split("/")[-1]+"-"+Path(filename).name)
        require(file.stat().st_size == size, "unexpected size")
        if len(expected) != 64:
            require(hashlib.sha1(f"blob {size}\0".encode()+file.read_bytes()).hexdigest() == expected,
                    "test revision")
            expected = TEST[name]
        require(sha(file) == expected, "input changed")
        paths.append(file)
    require(len(paths) == 3, "missing file")
    return paths


def ids(keys):
    keys = [str(x) for x in keys if x is not None and str(x).strip()]
    require(len(keys) == len(set(keys)) > 0, "missing or duplicate id")
    return {key: i for i, key in enumerate(keys)}


def judged(dids, qids, records):
    seen = {}
    for q, d, raw in records:
        require(q in qids and d in dids and raw.isdecimal(), "uncovered qrels")
        labels = seen.setdefault(q, {})
        require(d not in labels, "duplicate judgment")
        require(q != d or int(raw) == 0, "self suppression removes relevant")
        labels[d] = int(raw)
    # A query parquet may include train and dev. The test query population
    # is exactly the union of the pinned test.tsv keys, in parquet order.
    selected = sorted(seen, key=qids.get)
    positives = [sorted(dids[d] for d, v in seen[q].items() if v > 0) for q in selected]
    require(bool(selected) and all(positives), "missing positives")
    return selected, positives, seen


def load_test(paths):
    import pyarrow.parquet as pq

    docs, queries = [pq.read_table(p).to_pydict() for p in paths[:2]]
    dids, qids = ids(docs["_id"]), ids(queries["_id"])
    require(len(dids) == len(docs["text"]) and len(qids) == len(queries["text"]), "invalid ID")
    with paths[2].open(encoding="utf-8-sig", newline="") as file:
        reader = csv.reader(file, delimiter="\t")
        require(next(reader) == ["query-id", "corpus-id", "score"], "columns")
        keys, pos, seen = judged(dids, qids, reader)
    passages = ["passage: " + ((h or "") + " " + (t or "")).strip()
                for h, t in zip(docs["title"], docs["text"], strict=True)]
    prompts = ["query: " + queries["text"][qids[q]] for q in keys]
    return passages, prompts, keys, pos, seen, dids


def embed_rows(strings, encode):
    rows = np.zeros((len(strings), 384), dtype="<f4")
    order = sorted(range(len(strings)), key=lambda i: len(strings[i]))
    for i in range(0, len(order), 16):
        batch = order[i:i+16]
        rows[batch] = encode([strings[j] for j in batch])[0]
    require(np.isfinite(rows).all() and np.allclose(np.linalg.norm(rows, axis=1), 1, atol=1e-5), "embeddings")
    return rows


def encode_sides(args, docs, queries):
    # Reuse the frozen C++ PQ encoder. Only its 152-row audit subset is
    # fixed-size. The independent rescorer below consumes *all* requests.
    import faiss

    faiss.omp_set_num_threads(4)
    require(152 <= len(queries) and len(docs) <= 65536, "unsupported geometry")
    opt = SimpleNamespace(work=args.out, root=args.raw, binary=args.binary)
    native(opt, "archive", docs, queries[:152])
    folder = args.out / "archive"
    n = len(docs)
    side = np.fromfile(folder / "rows", "u1", count=n*64, offset=n*96).reshape(n, 64)
    thresholds = np.fromfile(frozen(args.raw, "thresholds"), "<f4").reshape(384, 3)
    table = np.fromfile(frozen(args.raw, "base"), "<f4").reshape(384, 4)
    levels = (docs[:, :, None] > thresholds).sum(axis=2, dtype="u1")
    base = table[np.arange(384), levels]
    pq, norm, _ = pq_vectors(base, side, folder)
    packed = frozen(args.raw, "lsq32").read_bytes()
    columns = np.frombuffer(packed, "<u4", 3, 8).tolist()
    require(packed[:8] == b"AMLSQ01\0" and columns[:2] == [32, 384], "unrecognized LSQ32")
    start = 20 + columns[2]*36
    books = np.frombuffer(packed, "<f4", 32*256*384, start)
    end = start+books.nbytes
    require(packed[end:end+6144] == table.tobytes() and len(packed) == end+6144+4*columns[2],
            "unmatched shared base")
    with (folder / "lsq").open("xb") as file:
        for i in range(0, n, 1024):
            lsq(docs[i:i+1024], base[i:i+1024], books.reshape(1, 32, 256, 384)).tofile(file)
    decoded = unpack(slice(None), base, folder / "lsq", "lsq32", books)
    return levels, thresholds, {"pq": normalized(pq, norm), "lsq32": decoded}


def evaluate(docs, queries, levels, thresholds, sides, keys, pos, judgments, dids):
    require(set(sides) == {"pq", "lsq32"} and len(keys) == len(set(keys)) == len(queries)
            and len(dids) == len(docs) and len(docs) > max(DEPTHS), "confirmation inputs")
    gold = np.full((len(keys), max(map(len, pos))), -1, "i8")
    for row, relevant in zip(gold, pos, strict=True):
        require(bool(relevant), "missing positives")
        row[:len(relevant)] = relevant
    candidates = np.arange(len(docs), dtype="i8")
    arms = {"fp": docs.astype("f8"), "fp16": normalized(docs.astype("f2").astype("f8")), **sides}
    scores = {k: queries.astype("f8") @ v.T for k, v in arms.items()}
    ranked = {k: [] for k in scores}
    shortlist = []
    for i, key in enumerate(keys):
        active = candidates[candidates != dids.get(key, -1)]
        for k, matrix in scores.items():
            ranked[k].append(order(active, matrix[i, active])[:10])
        cost = thq_cost(levels, queries[i], thresholds)
        shortlist.append(order(active, cost[active])[:max(DEPTHS)])
    exact = np.asarray(ranked["fp"])
    truth = graded(exact, gold)
    direct, result = {}, {}
    labels = [{dids[d] for d in judgments[k]} for k in keys]

    def coverage(top):
        return float(np.mean([len(marked.intersection(row[:10]))/10
                              for marked, row in zip(labels, top, strict=True)]))

    for k, ranks in ranked.items():
        direct[k] = dict(loss=loss(truth, graded(np.asarray(ranks), gold)), judged=coverage(ranks))
    for k in DEPTHS:
        window = np.array(shortlist)[:, :k]
        narrowed = {key: np.take_along_axis(values, window, axis=1) for key, values in scores.items()}
        stats, rows = measure(narrowed, window, gold, keys, exact, exact)
        stats["ids"] = hashlib.sha256(window.astype("<u4").tobytes()).hexdigest()
        stats["teacher_survival"] = float(survival(window, exact).mean())
        for key in sides:
            info = stats["arms"][key]
            top = [order(ids, values)[:10] for ids, values in zip(window, narrowed[key], strict=True)]
            require(np.array_equal(graded(np.array(top), gold), rows[key]), "grade drift")
            info["judged"] = coverage(top)
            if k == 128:
                info["quality_gate_only"] = (stats["teacher_survival"] >= .95 and
                    info["total"]["mean"] <= .01 and info["total"]["worst"] <= .25)
        result[k] = stats
    return dict(direct=direct, windows=result, authority="NOT_RUN", release=False)


def run(args):
    passages, prompts, keys, pos, seen, dids = load_test(pinned(args.inputs, args.corpus))
    args.out.mkdir()
    encoder, record = run_encoder(args.model, 10)
    queries, docs = [embed_rows(strings, encoder) for strings in (prompts, passages)]
    stats = evaluate(docs, queries, *encode_sides(args, docs, queries), keys, pos, seen, dids)
    stats.update(corpus=args.corpus, input_sha256=TEST[args.corpus], commands=record, n=len(keys),
                 rows=len(docs), queries=hashlib.sha256(queries.tobytes()).hexdigest(),
                 documents=hashlib.sha256(docs.tobytes()).hexdigest(),
                 lsq=sha(args.out / "archive" / "lsq"), runner=sha(Path(__file__)))
    with (args.out / "evaluation.json").open("x", encoding="utf-8") as file:
        json.dump(stats, file, allow_nan=False, sort_keys=True, indent=2)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("inputs", "model", "raw", "binary", "out"):
        parser.add_argument(key, type=Path)
    parser.add_argument("--after-freeze", dest="corpus", choices=TEST, required=True)
    with threadpool_limits(4):
        run(parser.parse_args())
