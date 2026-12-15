"""Paired K1 storage treatments, raw FP32-dot FF scoring and document reuse."""
import argparse
import json
from pathlib import Path
import subprocess
import time

import numpy as np
from threadpoolctl import threadpool_limits

from r4_matched_sweep import (SEEDS, controls, evaluate, gather, layout, rank, require,
                              save, self_test, sha)
from r4_screen_layers import INPUTS
from r4_screen_verify_codecs import pq_vectors, thq_cost

DEPTH = 8192
FAMILIES = ("rebuilt", "spherical")


def frozen(raw, key):
    path, pin = INPUTS[key]
    require(sha(raw / path) == pin, "model drift: " + key)
    return raw / path


def native(args, name, means, queries):
    # The binary sees no qrels, teacher or route predictions.
    src = args.work / name
    src.mkdir()
    n = len(means)
    require(means.shape == (n, 384) and 0 < n <= 65536, "K1 shape")
    means.astype("<f4").tofile(src / "means")
    queries.astype("<f4").tofile(src / "queries")
    base, th = frozen(args.root, "base"), frozen(args.root, "thresholds")
    tq = frozen(args.root, "tq").read_bytes()[-399360:]
    require(tq[:6144] == base.read_bytes(), "base table drift")
    (src / "pq").write_bytes(tq[6144:])
    path = src / "rows"
    subprocess.run([args.binary, "--score-k1", src, th, base, src / "pq", path], check=True)
    require(path.stat().st_size == n * (160 + 152 * 12), "K1 score extent")
    thq = np.fromfile(path, "u1", n*96).reshape(n, 96)
    side = np.fromfile(path, "u1", n*64, offset=n*96).reshape(n, 64)
    dtype = np.dtype([("thq", "<f4", (n,)), ("tqpq", "<f8", (n,))])
    data = np.fromfile(path, dtype, offset=n*160)
    table = np.fromfile(base, "<f4").reshape(384, 4)
    thresholds = np.fromfile(th, "<f4").reshape(384, 3)
    levels = ((thq[:, :, None] >> np.arange(0, 8, 2, dtype="u1")) & 3).reshape(n, 384)
    require(np.array_equal(levels, (means[:, :, None] > thresholds).sum(axis=2)), "wrong codes")
    peak_error = 0.
    for i in range(0, n, 2048):
        batch = levels[i:i+2048]
        vectors = table[np.arange(384), batch]
        decoded, _, _ = pq_vectors(vectors, side[i:i+2048], src)
        ref = queries.astype("f8") @ decoded.T
        peak_error = max(peak_error, float(np.max(abs(ref - data["tqpq"][:, i:i+2048]))))
        for q in range(len(queries)) if getattr(args, "all_costs", False) else (0, 77, 151):
            cost = thq_cost(batch, queries[q], thresholds)
            require(np.array_equal(cost, data["thq"][q, i:i+2048]), "THQ K1 mismatch")
    require(peak_error < 2e-6 and np.isfinite(data["thq"]).all() and
            np.isfinite(data["tqpq"]).all(), "K1 scores")
    record = dict(rows=n, sha256=sha(path), binary=sha(args.binary), max_pq_error=peak_error,
                  interval_queries=len(queries) if getattr(args, "all_costs", False) else 3,
                  queries=sha(src / "queries"), means=sha(src / "means"))
    (src / "receipt.json").write_text(json.dumps(record, sort_keys=True)+"\n", encoding="utf-8")
    print(name, record, flush=True)
    return data


def verification_scores(queries, docs, arm):
    # Score each document once, not once per stream. Offline lookup control:
    # dense score matrices are NOT a wall-time estimate of routed refinement.
    if arm == "fp32":
        vectors = docs
    else:
        vectors = np.empty_like(docs)
        for i in range(0, len(docs), 16384):
            chunk = docs[i:i+16384]
            if arm == "int8":
                scale = np.max(abs(chunk), axis=1, keepdims=True) / np.float32(127)
                require((scale > 0).all(), "zero vector")
                q = np.rint(chunk / scale)
                require(np.max(abs(q)) <= 127, "int8 overflow")
                vectors[i:i+len(chunk)] = q.astype("i1") * scale
            else:
                require(arm == "fp16", "unknown FF format")
                vectors[i:i+len(chunk)] = chunk.astype("<f2")
    scores = np.empty((len(queries), len(docs)), dtype="<f4")
    for start in range(0, len(queries), 16):
        scores[start:start+16] = queries[start:start+16] @ vectors.T
    require(np.isfinite(scores).all(), "FF numerical overflow")
    return scores


def wide_scores(args, name, means, queries):
    # Native rows are scored independently, never ranked per stripe.
    # Keep partial final stripes, including address 65536.
    stripes = [native(args, name + "-" + str(i), means[i:i+65536], queries)
               for i in range(0, len(means), 65536)]
    return {key: np.concatenate([stripe[key] for stripe in stripes], axis=1)
            for key in ("thq", "tqpq")}


def run(args):
    self_test()
    docs, queries, teacher, qrels = controls(args.root)
    bits = args.bits
    score = native if bits == 16 else wide_scores
    data_tag = args.tag if bits == 16 else f"{args.tag}-{bits}"
    rows = [layout(args.work, args.family, bits, seed) for seed in SEEDS]
    data = [score(args, f"{data_tag}-{args.family}-{seed}", row["mean"], queries)
            for seed, row in zip(SEEDS, rows, strict=True)]
    arms = {"fp32": [queries @ np.ascontiguousarray(r["mean"].T) for r in rows]}
    for label in ("thq", "tqpq"):
        arms[label] = [d[label] for d in data]
    for ff_arm in ("fp32", "int8", "fp16"):
        fine = verification_scores(queries, docs, ff_arm)
        for label, coarse in arms.items():
            start = time.perf_counter()
            metrics, windows = [], {}
            for q in range(len(queries)):
                streams = [rank(r, k[q], fine[q], DEPTH, teacher[q])
                           for r, k in zip(rows, coarse, strict=True)]
                if bits == 18:
                    ids, first, _ = gather(rows, streams)
                for m, ids in evaluate(rows, streams, teacher[q], qrels[q], DEPTH, q):
                    if bits == 18:
                        count = int(np.searchsorted(first, m["target"]))
                        require(count <= len(ids), "raw budget exceeds unique prefix")
                        m.update(raw_unique=count, raw_hits=int(np.isin(teacher[q], ids[:count]).sum()))
                    metrics.append(m)
                    if m["target"] == 5000:
                        windows[f"q{q}"] = ids
            args.label = f"{args.tag}-{label}-{ff_arm}"
            if label == ff_arm == "fp32":
                with np.load(args.work / f"{args.family}-{bits}-fp32.npz") as z:
                    require(all(np.array_equal(z[k], v) for k, v in windows.items()), "window drift")
            require(len(windows) == 152 and len(metrics) == 912, "incomplete route sweep")
            save(args, bits, rows, metrics, windows, start)
        del fine


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for key in ("root", "work", "binary"):
        cli.add_argument("--" + key, type=Path, required=True)
    cli.add_argument("--family", choices=FAMILIES, required=True)
    cli.add_argument("--bits", type=int, choices=(16, 18), default=16)
    cli.add_argument("--tag", choices=["k1", "k2", "k3"], required=True)
    cli.add_argument("--all-costs", action="store_true", help="audit all interval scores, not three probes")
    with threadpool_limits(4):
        run(cli.parse_args())
