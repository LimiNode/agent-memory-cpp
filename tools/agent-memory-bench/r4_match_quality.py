"""Separate route, THQ and paired representation losses. Diagnostic, not acceptance."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from r4_match_codes import WINDOWS, windows
from r4_match_codec_fit import SEED, SHAPES
from r4_match_windows import DEPTHS
from r4_matched_k1 import frozen
from r4_matched_sweep import controls
from r4_reconstruct_heads import CORPUS
from r4_screen_build import DOCS, load, matrix
from r4_screen_inputs import read_collection, require, sha
from r4_screen_verify_codecs import float_column, normalized, tq_inverse

DISCOUNT = 1 / np.log2(np.arange(2, 12))
EPSILON = .001


def unpack(v, base, path, key, books):
    splits, depth = SHAPES[key]
    codes = np.memmap(path, "u1", mode="r").reshape(-1, splits*depth + 4)[v]
    result = base.astype("f8").reshape(len(base), splits, -1)
    for i, sub in enumerate(books.reshape(splits, depth, 256, -1)):
        for j, stage in enumerate(sub):
            result[:, i] += stage[codes[:, i*depth+j]]
    return normalized(result.reshape(len(base), 384), float_column(codes[:, -4:]))


def data_sources(args, name):
    if name == "de":
        docs, queries, _, rel = controls(args.raw)
        return docs, queries, [str(i) for i in range(len(queries))], [r[r != -1] for r in rel]
    _, keys, positives, _ = read_collection(args.source, name)
    return (matrix(args.source, name), matrix(args.source, name, True), [k for k, _ in keys],
            [np.array(sorted(r)) for r in positives])


def verify(path, hashes):
    for key, digest in hashes.items():
        require(sha(path / key) == digest, f"changed {key}")


FLAT = {
    "lsq32": "04d4a744788e5789ad4e92f3a15122f8b2ce48d3ad82e5744e8c64ccc2645698",
    "lsq48": "7c17a0c6a630ff86d01fe1fa3b24467bd4861b94c1d9d4ffa6cf2e328989f5b8",
}


def flat_books(raw, name, key, path, ids, rows):
    path = path / key
    data = np.fromfile(path, "<f4")
    if name != "de" or key not in FLAT:
        return data
    # DE flat materialization uses *different books* from the #829
    # serving payloads, even at matching stage and centroid identities.
    packed = raw / "legacy/flat-finalist-materialization-v2" / (key+".payload.bin")
    require(sha(packed) == FLAT[key], "wrong flat side")
    stages = SHAPES[key][1]
    n = 1_000_000
    extent = 20 + n*(4+stages)
    packed_bytes = packed.read_bytes()
    require(packed_bytes[:8] == b"AMLSQ01\0" and
            np.frombuffer(packed_bytes, "<u4", 3, 8).tolist() == [stages, 384, n] and
            np.array_equal(np.frombuffer(packed_bytes, "<u4", n, 20), np.arange(n)), "flat order")
    books = np.frombuffer(packed_bytes, "<f4", stages*256*384, extent)
    p = extent + books.nbytes
    require(packed_bytes[p:p+6144] == frozen(raw, "base").read_bytes()
            and len(packed_bytes) == p+6144+4*n and len(ids) and not np.array_equal(books, data),
            "incorrect codebook binding")
    codes = np.frombuffer(packed_bytes, "u1", n*stages, 20+n*4).reshape(n, stages)
    norms = np.frombuffer(packed_bytes, "u1", n*4, p+6144).reshape(n, 4)
    require(np.array_equal(np.column_stack((codes[ids], norms[ids])).ravel(),
                           np.fromfile(rows / key, "u1")), "wrong ordinal payload")
    return books


def representations(args, name, ids, docs):
    archived = args.archived / name
    pin = json.loads((archived / "archived.json").read_bytes())
    verify(archived, pin["files"])
    require(pin["windows"] == WINDOWS[name] and
            np.array_equal(ids, np.fromfile(archived / "ids", "<u4")), "different ordinals")
    old = args.previous / "layers-1"
    curves = json.loads((old / "layers.json").read_bytes())
    verify(old, curves["models"])
    profiles = [("", archived, None)]
    for prefix, root in (("matched_", args.transfer if name == "de" else None),
                         ("new_", args.refitted)):
        if not root:
            continue
        current = root / name
        rec = json.loads((current / "recoded.json").read_bytes())
        transferred = prefix == "matched_"
        require(rec["windows"] == WINDOWS[name] and rec["rows"] == len(ids)
                and rec["transfer"] is transferred and set(rec["models"]) == {"pq", *SHAPES},
                "wrong calibration")
        verify(current, {k: v["sha"] for k, v in rec["models"].items()})
        if not transferred:
            fit = args.fit / name
            trained = json.loads((fit / "training.json").read_bytes())
            subset = np.random.default_rng(SEED).permutation(len(docs))[:min(4096, len(docs)*4//5)]
            require(trained["seed"] == SEED and trained["corpus"] == (CORPUS if name == "de" else DOCS[name][1])
                    and sha(fit / "training.ids") == trained["train_ids"]
                    and np.array_equal(np.fromfile(fit / "training.ids", "<u4"), subset)
                    and rec["training_hits"] == int(np.isin(ids, subset).sum()), "training provenance")
            for key, info in rec["models"].items():
                require(sha(fit / (key+".f32")) == info["books"] == trained["books"][key]["sha"],
                        "refitted model mismatch")
        profiles.append((prefix, current, rec))

    def book(key, prefix, receipt):
        if prefix == "new_":
            return np.fromfile(args.fit / name / (key+".f32"), "<f4")
        # A matched re-encode must use the training bytes that belong to
        # the historical stream, not the current rows or another LSQ model.
        data = flat_books(args.raw, name, key, old, ids, archived)
        if receipt is not None:
            require(hashlib.sha256(data.tobytes()).hexdigest() == receipt["models"][key]["books"],
                    "transferred model mismatch")
        return data

    values = docs[ids]
    yield "fp", values.astype("f8")
    yield "fp16", normalized(values.astype("f2").astype("f8"))
    for bits in (8, 16):
        scale = np.max(np.abs(values), axis=1)/np.float32(2**(bits-1)-1)
        require(np.all(scale > 0), "invalid vector")
        rounded = np.rint(values / scale[:, None]).astype("f8")
        yield f"int{bits}", normalized(rounded, np.linalg.norm(rounded, axis=1).astype("f4"))
        if bits == 8:
            yield "ip8", rounded * scale[:, None]
    table = np.fromfile(frozen(args.raw, "base"), "<f4").reshape(384, 4)
    thresholds = np.fromfile(frozen(args.raw, "thresholds"), "<f4").reshape(384, 3)
    levels = (values[:, :, None] > thresholds).sum(axis=2, dtype="u1")
    base = table[np.arange(384), levels]
    yield "centroid", normalized(base.astype("f8"))
    ref = load("rslm-faithful-reference")
    side = np.fromfile(archived / "rslm1", "u1").reshape(len(ids), 52)
    inner, outer = side[:, 48:].copy().view("<u2").T
    residual = ref.decode(side[:, :48].copy(), inner, 1)
    reconstructed = base.astype("f8") + residual
    yield "rslm1", reconstructed * np.array([ref.ue7m9_decode(int(code)) for code in outer])[:, None]
    yield "rslm1cos", normalized(reconstructed)
    del reconstructed, residual
    first = None
    for prefix, rows, receipt in profiles:
        side = np.fromfile(rows / "pq", "u1").reshape(len(ids), 64)
        if first is None:
            signs = (np.unpackbits(side[:, :48], axis=1, bitorder="little")*2.-1.)*0.7978846
            first = base + tq_inverse(signs)*float_column(side[:, 48:52])[:, None]
            fixed = side[:, :52].copy()
            del signs
            yield "tq", normalized(first)
        require(np.array_equal(side[:, :52], fixed), "TQ side changed")
        pq = book("pq", prefix, receipt).reshape(8, 256, 48)
        decoded = first + pq[np.arange(8), side[:, 52:60]].reshape(-1, 384)
        yield prefix+"pq", normalized(decoded, float_column(side[:, 60:]))
        del decoded
        for key in SHAPES:
            books = book(key, prefix, receipt)
            out = np.empty((len(ids), 384), dtype="f8")
            for lo in range(0, len(ids), 8192):
                block = slice(lo, lo+8192)
                out[block] = unpack(block, base[block], rows / key, key, books)
            yield prefix+key, out
            del out


def sorted_top(scores, ids):
    return np.lexsort((ids, -scores), axis=1)


def gather(values, order):
    return np.take_along_axis(values, order, 1)


def distribution(values):
    require(np.isfinite(values).all(), "nonfinite")
    q = np.percentile(values, [50, 95, 99, 100])
    return dict(mean=float(np.mean(values)), median=float(q[0]), p95=float(q[1]),
                p99=float(q[2]), worst=float(q[3]))


def graded(ids, positives):
    hits = np.any(ids[:, :10, None] == positives[:, None, :], axis=2)
    ideal = np.cumsum(DISCOUNT)[np.minimum(10, (positives >= 0).sum(axis=1))-1]
    return hits @ DISCOUNT / ideal


def survival(order, reference):
    found = np.any(reference[:, :, None] == order[:, None, :], axis=2)
    return found.mean(1)


def refine(rank, score, more, ids):
    best = rank[:, :20]
    close = np.any(-np.diff(gather(score, best[:, :11]), axis=1) <= EPSILON, axis=1)
    reranked = sorted_top(gather(more, best), gather(ids, best))
    result = best.copy()
    result[close] = gather(best, reranked)[close]
    return gather(ids, result[:, :10]), close


def loss(a, b):
    d = a - b
    return dict(**distribution(d), above_05=float((d > .05).mean()),
                better=int((d < 0).sum()), worse=int((d > 0).sum()))


def measure(scores, ids, positives, queries, full, routed):
    reference, approx16 = scores["fp"], scores["fp16"]
    truth = sorted_top(reference, ids)
    ordered = gather(ids, truth[:, :11])
    gaps = -np.diff(gather(reference, truth[:, :11]), axis=1)
    target = graded(ordered, positives)
    ideal = graded(full, positives)
    route = graded(routed, positives)
    rows = dict(teacher=ideal, route=route, prefilter=target)
    stages = dict(fp_ndcg=float(ideal.mean()), route_loss=loss(ideal, route),
                  filter_loss=loss(route, target), route_survival=float(survival(routed, full).mean()),
                  filter_survival=float(survival(ordered[:, :10], full).mean()),
                  prefilter_ndcg=float(target.mean()), fp_gaps=distribution(gaps),
                  fp_boundary_gap=distribution(gaps[:, -1]))
    report = {}
    for key, values in scores.items():
        rank = sorted_top(values, ids)
        result = gather(ids, rank[:, :11])
        achieved = graded(result, positives)
        rows[key] = achieved
        overlap = survival(result[:, :10], ordered[:, :10])
        i = int((target-achieved).argmax())
        head = truth[i, :11]
        changes = np.count_nonzero(result[:, 9] != ordered[:, 9])
        item = dict(ndcg=float(achieved.mean()), paired=loss(target, achieved),
                    total=loss(ideal, achieved), overlap=float(overlap.mean()),
                    changed_set=int((overlap < 1).sum()), changed_rank10=int(changes),
                    flip_10_11=int((gather(values, truth[:, 9:11])[:, 0] <
                                    gather(values, truth[:, 9:11])[:, 1]).sum()),
                    absolute_error=distribution(np.abs(values-reference)),
                    worst=dict(query=queries[i], ordinal=i, fp=ordered[i].tolist(),
                               result=result[i].tolist(), judgments=positives[i][positives[i] >= 0].tolist(),
                               fp_scores=reference[i, head].tolist(), test_scores=values[i, head].tolist(),
                               full=float(ideal[i]), routed=float(route[i]), before=float(target[i]),
                               after=float(achieved[i])))
        if key != "fp":
            for label, more, width in [("half", approx16, 768), ("exact", reference, 1536)]:
                corrected, triggered = refine(rank, values, more, ids)
                quality = graded(corrected, positives)
                rows[key+"_"+label] = quality
                item[label] = dict(paired=loss(target, quality), calls=int(triggered.sum()),
                                   extra_bytes=int(triggered.sum())*width*20)
        report[key] = item
    require(report["fp"]["changed_set"] == 0 and report["fp"]["paired"]["worst"] == 0, "oracle")
    return dict(stages=stages, arms=report), rows


def run(args, name):
    ids, a = windows(args.windows, name)
    docs, queries, labels, positive = data_sources(args, name)
    pad = np.full((len(queries), max(map(len, positive))), -1, "i8")
    for row, relevant in zip(pad, positive, strict=True):
        require(len(relevant) > 0 and min(relevant) >= 0 and max(relevant) < len(docs), "bad qrels")
        row[:len(relevant)] = relevant
    routes = sorted(k[:-4] for k in a if k.endswith("_ids"))
    selected = np.vstack([a[tag+"_ids"] for tag in routes])
    index = np.searchsorted(ids, selected)
    require(np.array_equal(ids[index], selected), "remap")
    repeated = np.tile(queries.astype("f8"), (len(routes), 1))
    matrices, distortion = {}, {}
    for key, decoded in representations(args, name, ids, docs):
        require(decoded.shape == (len(ids), 384) and np.isfinite(decoded).all(), "bad reconstruction")
        distortion[key] = distribution(np.linalg.norm(docs[ids] - decoded, axis=1))
        by_query = np.empty(selected.shape, dtype="f8")
        for lo in range(0, len(selected), 32):
            rows = slice(lo, lo+32)
            by_query[rows] = np.einsum("qnd,qd->qn", decoded[index[rows]], repeated[rows])
        require(np.isfinite(by_query).all() and key not in matrices, "wrong scores")
        matrices[key] = by_query
        print(name, key, flush=True)
        del decoded
    report, joined = {}, {}
    for j, tag in enumerate(routes):
        report[tag] = {}
        batch = slice(j*len(queries), (j+1)*len(queries))
        for depth in DEPTHS:
            scores = {k: v[batch, :depth] for k, v in matrices.items()}
            row, samples = measure(scores, selected[batch, :depth], pad, labels,
                                   a[tag+"_teacher"], a[tag+"_route"])
            report[tag][depth] = row
            joined.update({f"{tag}_{depth}_{k}": v for k, v in samples.items()})
    per_query = args.out / f"{name}.npz"
    require(not per_query.exists(), "used destination")
    np.savez(per_query, **joined)
    record = dict(corpus=name, windows=WINDOWS[name], runner=sha(Path(__file__)),
                  rows=len(ids), queries=len(queries), samples=sha(per_query),
                  reconstruction_l2=distortion, results=report)
    with (args.out / f"{name}.json").open("x", encoding="utf-8") as file:
        json.dump(record, file, sort_keys=True, indent=2, allow_nan=False)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for name in ("raw", "source", "previous", "windows", "archived", "out"):
        cli.add_argument(name, type=Path)
    cli.add_argument("--fit", type=Path)
    cli.add_argument("--transfer", type=Path, help="DE archived books encoded with matched effort")
    cli.add_argument("--refitted", type=Path)
    cli.add_argument("--datasets", choices=WINDOWS, nargs="+", default=["cran", "arg", "de"])
    opt = cli.parse_args()
    require(bool(opt.fit) == bool(opt.refitted), "missing calibration inputs")
    opt.out.mkdir(exist_ok=True)
    with threadpool_limits(4):
        for corpus in opt.datasets:
            run(opt, corpus)
