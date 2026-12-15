"""Audit the separate PR-IVF stream; do not identify it with FF32 spherical."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from r4_match_quality import graded, survival
from r4_match_windows import order, select
from r4_matched_sweep import controls
from r4_reconstruct_heads import CORPUS
from r4_screen_inputs import require, sha

FILES = {
    "evaluation-query-vectors.f32": "fa6c467e01bbe8a8e725d75fd5ac84c90008235be921c4a4d360d756d0d0d7b2",
    "evaluation-document-ids.jsonl": "4496b62e6243a90d1b64cc97c7eb12239b397f71ddcf743ad18fa82b3dcf832c",
    "evaluation-query-ids.jsonl": "1a90547e872da84cd29d9eb02940813ae0471d914d5060ff100ad010f016d385",
    "evaluation-qrels.tsv": "5b3d22a491558ae0955a7a968c4fec9974ddc463cb5f83fc67334cbfc87ab071",
}
TRAIN = "1f581860cff679989f0661fb27623c650bc130e8ed4593b0abe08e5474c00b80"
ARCHIVE = "abbfb94b5aa9d20d2e7ef82b1322e7d447102f9bc8492f51d660af7229163cf6"


def judgments(source):
    for file, pin in FILES.items():
        require(sha(source / file) == pin, "wrong study")
    with (source / "evaluation-query-ids.jsonl").open(encoding="utf-8") as file:
        query = {json.loads(line)["id"]: i for i, line in enumerate(file)}
    require(len(query) == 305, "query order")
    targets, seen = {}, set()
    with (source / "evaluation-qrels.tsv").open(encoding="utf-8") as file:
        for line in file:
            q, _, doc, label = line.split()
            require((q, doc) not in seen and label in ("0", "1"), "invalid labels")
            seen.add((q, doc))
            if label == "1":
                targets.setdefault(doc, []).append(query[q])
    hits = [[] for _ in query]
    with (source / "evaluation-document-ids.jsonl").open(encoding="utf-8") as file:
        for i, line in enumerate(file):
            for q in targets.pop(json.loads(line)["id"], ()):
                hits[q].append(i)
    require(not targets and all(hits), "unresolved targets")
    return np.array([v + [-1]*(max(map(len, hits)) - len(v)) for v in hits])


def teacher(docs, queries):
    # Score each document once per query. Never trim ties by an unstable
    # local top-k or keep a million-by-305 temporary score matrix.
    ids = np.empty((len(queries), 0), dtype="<u4")
    values = np.empty(ids.shape, dtype="f8")
    q = queries.astype("f8")
    for start in range(0, len(docs), 8192):
        tile = docs[start:start+8192].astype("f8") @ q.T
        scores = np.hstack((values, tile.T))
        slots = np.arange(start, start+len(tile), dtype="<u4")
        keys = np.hstack((ids, np.broadcast_to(slots, tile.T.shape)))
        n = min(128, scores.shape[1])
        edge = np.partition(scores, -n, axis=1)[:, -n]
        top = []
        for i, row in enumerate(scores):
            keep = np.flatnonzero(row >= edge[i])
            top.append(keep[np.lexsort((keys[i, keep], -row[keep]))[:n]])
        ids = np.take_along_axis(keys, np.array(top), axis=1)
        values = np.take_along_axis(scores, np.array(top), axis=1)
    return ids


def validate(proof, stream):
    require(proof["source_hashes"] == dict(documents=CORPUS, train_vectors=TRAIN,
            queries=FILES["evaluation-query-vectors.f32"]) and
            proof["status"] == "PASS" and proof["nlist"] == 256 and proof["nprobe"] == 32
            and proof["training_rows"] == 25000 and proof["candidate_k"] == 5000 and
            proof["query_count"] == 305 and proof["output_sha256"] == sha(stream), "unbound stream")
    work = proof["query_work"]
    require(len(work) == 305 and all(
        r["retained_candidates"] == 5000 <= r["unique_candidates"] == r["postings_visited"]
        == r["scored_candidates"] <= 262144 for r in work), "work cutoff")
    return np.array([r["scored_candidates"] for r in work])


def run(args):
    docs, shared, original, qrels = controls(args.raw)
    study = args.raw / "legacy-tmp/native-ann-confirmation-v1/de-1m/e5"
    positives = judgments(study)
    queries = np.fromfile(study / "evaluation-query-vectors.f32", "<f4").reshape(305, 384)
    # Query vectors at 160 and 184 are identical; use original positions,
    # never the first or last occurrence of a possibly repeated embedding.
    for seed in range(2026082701, 2026082704):
        path = args.raw / "legacy-tmp" / f"semantic-anchor-replay-seed-{seed}.manifest.json"
        subset = np.array(json.loads(path.read_bytes())["query_indices"], "<u4")
        require(hashlib.sha256(subset.tobytes()).hexdigest() ==
                "ff572a7a0872587b74f67be958171490985c9c83ec2c39828df45dbd2c007b84", "query order")
    require(np.array_equal(queries[subset], shared) and len(np.unique(subset)) == 152 and
            all(set(a[a >= 0]) == set(b[b >= 0]) for a, b in zip(positives[subset], qrels, strict=True)),
            "common queries not comparable")
    inputs = args.out / "candidate.bin"
    proof = json.loads((args.out / "manifest.json").read_bytes())
    work = validate(proof, inputs)
    routes = np.fromfile(inputs, "<i4").reshape(305, 5000)
    print("PR-IVF", proof["output_sha256"], "old", proof["output_sha256"] == ARCHIVE, flush=True)
    truth = teacher(docs, queries)
    require(np.array_equal(truth[subset, :10], original), "different exact teacher")
    iterator = (({"prototype": row}, {}) for row in routes)
    rows = list(select(args, docs, queries, iterator, truth[:, :10]))
    routed = np.array([r[4] for r in rows])
    filtered = np.array([r[5] for r in rows])
    reranked = np.array([order(x[:128], docs[x[:128]].astype("f8") @ q)[:10]
                         for x, q in zip(filtered, queries, strict=True)])
    record = dict(stream=proof["output_sha256"], archive=ARCHIVE,
                  runner=sha(Path(__file__)), route_model=proof["route_model_sha256"],
                  matched_ordinals=hashlib.sha256(subset.astype("<u4").tobytes()).hexdigest())
    for name, ix in (("all", np.arange(305)), ("matched", subset)):
        ref, relevant = truth[ix], positives[ix]
        record[name] = dict(
            n=len(ix), avg_scored=float(work[ix].mean()), max_scored=int(work[ix].max()),
            top128_overlap=float(survival(routes[ix, :128], ref).mean()),
            routed=float(survival(routed[ix], ref[:, :10]).mean()),
            thq128=float(survival(filtered[ix, :128], ref[:, :10]).mean()),
            oracle=float(graded(ref, relevant).mean()),
            fp32=float(graded(routed[ix], relevant).mean()),
            archive_order=float(graded(routes[ix], relevant).mean()),
            thq128_fp32=float(graded(reranked[ix], relevant).mean()))
    output = args.out / "comparison.npz"
    with output.open("xb") as file:
        np.savez(file, truth=truth, route=routed, filtered=filtered, matched=subset, work=work)
    record["evidence"] = sha(output)
    print(record)
    with (args.out / "comparison.json").open("x", encoding="utf-8") as file:
        json.dump(record, file, indent=2, allow_nan=False)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("raw", type=Path)
    cli.add_argument("out", type=Path)
    with threadpool_limits(4):
        run(cli.parse_args())
