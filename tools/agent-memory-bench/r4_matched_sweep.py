"""Paired FF32 screens on the 152 retrospective queries. No acceptance tuning."""
import argparse
import json
from pathlib import Path
import time

import numpy as np
from threadpoolctl import threadpool_limits

from r4_reconstruct_heads import CORPUS, SEEDS
from r4_screen_inputs import require, sha


PIN = {
    "qrel-ids.i8": "45e3b9f01a551aad850c8ad77e41cfced815874a4d51ef6b105562cb042c64af",
    "qrel-scores.f32": "8034391872dff154f79b1327501d78c9c6112c204cba94f4a8f0f57f5ba8b7ec",
    "queries.f32": "abe14a8790bd488fc91b01b4b1d6ab664db1d2f2d69e67147ed8439f54c73191",
    "teacher-ids.i8": "bbb2e1b0010cf57eace33251d6844528eac54e9d699f8a9210c1128685e8594d"
}
DEPTHS = (1024, 4096, 8192, 16384)
TARGETS = (128, 256, 512, 1024, 2048, 5000)
DIM = 384


def controls(root):
    path = root / "legacy/fidelity-heavy-batch-v1/inputs"
    for name, value in PIN.items():
        require(sha(path / name) == value, name)
    queries = np.fromfile(path / "queries.f32", "<f4").reshape(152, DIM)
    teacher = np.fromfile(path / "teacher-ids.i8", "<i8").reshape(152, 10)
    ids = np.fromfile(path / "qrel-ids.i8", "<i8").reshape(152, 20)
    rel = np.fromfile(path / "qrel-scores.f32", "<f4").reshape(152, 20)
    require(np.isin(rel, (0, 1)).all() and (ids >= -1).all() and (ids < 1000000).all() and
            np.all(rel[ids == -1] == 0) and np.all(rel.sum(1) > 0) and int(rel.sum()) == 384 and
            int(((ids >= 0) & (rel == 0)).sum()) == 1173, "qrels")
    ids = np.where(rel == 1, ids, -1)  # exclude judged negatives as well as padding
    data = root / "legacy-tmp/native-ann-confirmation-v1/de-1m/e5/evaluation-document-vectors.f32"
    require(sha(data) == CORPUS, "document identity")
    return np.memmap(data, mode="r", dtype="<f4").reshape(1000000, DIM), queries, teacher, ids


def layout(work, family, bits, seed):
    src = work / f"{family}-{bits}-{seed}-ff.npz"
    meta = json.loads(src.with_suffix(".json").read_bytes())
    require(meta["sha256"] == sha(src) and meta["seed"] == seed and
            meta["bits"] == bits and meta["family"] == family, "layout digest")
    with np.load(src, allow_pickle=False) as data:
        row = dict(data)
    counts, ids, occupied = row["counts"], row["order"], row["occupied"]
    n, m = 1_000_000, len(counts)
    require(0 < m == meta["n"] <= 1 << bits and counts.shape == (m,) and
            np.issubdtype(counts.dtype, np.integer) and np.all(counts > 0) and
            int(counts.sum(dtype=np.uint64)) == n and np.max(counts) <= n and
            occupied.shape == (m,) and np.issubdtype(occupied.dtype, np.integer) and
            occupied[0] >= 0 and occupied[-1] < (1 << bits) and np.all(occupied[1:] > occupied[:-1])
            and np.issubdtype(row["starts"].dtype, np.integer) and
            np.array_equal(row["starts"], np.cumsum(counts, dtype="i8")-counts) and
            row["mean"].shape == (m, DIM) and np.isfinite(row["mean"]).all() and
            ids.shape == (n,) and np.issubdtype(ids.dtype, np.integer) and
            np.array_equal(np.sort(ids), np.arange(n)), "layout census")
    pos = np.repeat(np.arange(m, dtype=np.int32), counts)
    inverse = np.empty_like(pos)
    inverse[ids] = pos
    row.update(inverse=inverse, meta=meta)
    return row

def choose(score, limit):
    require(score.ndim == 1 and len(score) and limit > 0, "empty scoring budget")
    require(np.isfinite(score).all(), "nonfinite")
    n = min(len(score), limit)
    if n < len(score):
        floor = np.partition(score, -n)[-n]
        better = np.flatnonzero(score > floor)
        ties = np.flatnonzero(score == floor)
        keep = np.r_[better, ties[:n-len(better)]]
    else:
        keep = np.arange(len(score))
    return keep[np.lexsort((keep, -score[keep]))]


def rank(row, coarse, fine, depth, truth):
    cells = choose(coarse, depth)
    sizes = np.minimum(row["counts"][cells], 32)
    starts = np.cumsum(sizes, dtype=np.int64) - sizes
    index = np.repeat(row["starts"][cells].astype(np.int64) - starts, sizes)
    ids = row["order"][index + np.arange(len(index))]
    refined = np.maximum.reduceat(fine[ids], starts)
    order = np.lexsort((cells, -refined))
    hit = np.isin(row["inverse"][truth], cells)
    return cells[order], refined[order], len(ids), hit


def gather(rows, streams):
    # Stable sort of concatenated sorted streams is exactly head merge:
    # cell ordinal within stream, earlier stream wins equal scores.
    n = [len(k[0]) for k in streams]
    values = np.concatenate([r[1] for r in streams])
    merged = np.argsort(-values, kind="stable")
    counts = np.concatenate([r["counts"][s[0]] for r, s in zip(rows, streams)])[merged]
    # At most one occurrence per seed. This upper prefix always contains
    # enough unique IDs when the streams can supply them.
    end = int(np.searchsorted(counts.cumsum(), TARGETS[-1] * len(n))) + 1
    chosen = merged[:end]
    counts = counts[:end]
    starts = np.concatenate([r["starts"][s[0]] + len(r["order"])*i
                             for i, (r, s) in enumerate(zip(rows, streams))])[chosen]
    ends = counts.cumsum(dtype=np.int64)
    visits = np.repeat(starts.astype(np.int64) - ends + counts, counts) + np.arange(ends[-1])
    docs = np.full(len(visits), -1, dtype=np.int32)
    for i, row in enumerate(rows):
        offset = visits - len(row["order"]) * i
        mask = (offset >= 0) & (offset < len(row["order"]))
        docs[mask] = row["order"][offset[mask]]
    require(np.all(docs >= 0), "unresolved ordinal")
    first = np.sort(np.unique(docs, return_index=True)[1])
    return docs[first], first, ends

def evaluate(rows, streams, truth, qrel, depth, q):
    docs, first, ends = gather(rows, streams)
    covered = np.logical_or.reduce([s[3] for s in streams])
    work = sum(s[2] for s in streams)
    relevant = qrel[qrel >= 0]
    for goal in TARGETS:
        size = min(goal, len(docs))
        visits = int(first[size-1]+1) if size == goal else int(ends[-1])
        block = int(np.searchsorted(ends, visits))
        whole = int(ends[block])
        count = int(np.searchsorted(first, whole))
        valid = docs[:count]
        keep = np.isin(truth, valid)
        require(not np.any(keep & ~covered), "teacher outside coarse window")
        yield dict(q=q, depth=depth, streams=len(streams), target=goal,
                   refine=work, coarse=int(covered.sum()), postings=block+1,
                   visits=whole, unique=count, duplicate=whole-count,
                   reached=int(size == goal), clipped_visits=visits,
                   clipped=int(np.isin(truth, docs[:size]).sum()), hits=int(keep.sum()),
                   relevant=float(np.isin(relevant, valid).mean())), valid


def self_test():
    require(choose(np.array([2., 4., 4., 4.]), 2).tolist() == [1, 2], "lower tie")
    rows = [dict(order=np.array(ids), counts=np.array([2, 1]), starts=np.array([0, 2]))
            for ids in ([0, 1, 2], [2, 1, 0])]
    streams = [(np.array([0, 1]), np.array([3., 1.])), (np.array([0, 1]), np.array([3., 2.]))]
    ids, first, ends = gather(rows, streams)
    require(ids.tolist() == [0, 1, 2] and first.tolist() == [0, 1, 2] and
            ends.tolist() == [2, 4, 5, 6], "stream tie/dedup/overshoot")

def sweep(args, bits, data):
    docs, queries, teacher, qrels = data
    rows = [layout(args.work, args.family, bits, seed) for seed in SEEDS]
    start = time.perf_counter()
    coarse = [queries @ np.ascontiguousarray(r["mean"].T) for r in rows]
    metrics, windows = [], {}
    for chunk in range(0, len(queries), 16):
        # FP32 dot on documents once per query, indexed at representatives;
        # compare scores, not latency of a route implemented by a dense read.
        fine = queries[chunk:chunk+16] @ docs.T
        for offset, scores in enumerate(fine):
            q = chunk + offset
            for depth in DEPTHS:
                streams = [rank(row, c[q], scores, depth, teacher[q]) for row, c in zip(rows, coarse)]
                for n in range(1, 4):
                    for metric, ids in evaluate(rows[:n], streams[:n], teacher[q], qrels[q], depth, q):
                        metrics.append(metric)
                        if depth == 8192 and n == 3 and metric["target"] == 5000:
                            windows[f"q{q}"] = ids
    require(len(metrics) == 152*len(DEPTHS)*3*len(TARGETS), "incomplete sweep")
    save(args, bits, rows, metrics, windows, start)


def save(args, bits, rows, metrics, windows, start):
    path = args.work / f"{args.family}-{bits}-{args.label}"
    matrix = {key: np.asarray([m[key] for m in metrics]) for key in metrics[0]}
    np.savez(path.with_suffix(".npz"), **matrix, **windows)
    record = dict(family=args.family, bits=bits, label=args.label, corpus=CORPUS, controls=PIN,
                  sha256=sha(path.with_suffix(".npz")), script=sha(Path(__file__)),
                  inputs=[r["meta"]["sha256"] for r in rows],
                  seconds=time.perf_counter() - start, count=len(metrics), means=[])
    for depth in np.unique(matrix["depth"]):
        for n in np.unique(matrix["streams"]):
            for target in np.unique(matrix["target"]):
                chosen = (matrix["depth"] == depth) & (matrix["streams"] == n) & (matrix["target"] == target)
                if not chosen.any():
                    continue
                require(np.array_equal(matrix["q"][chosen], np.arange(152)), "query sample")
                means = {k: float(m[chosen].mean()) for k, m in matrix.items() if k != "q"}
                record["means"].append(means)
                if target == 5000 and depth == 8192 and n == 3:
                    print(args.family, bits, args.label, means, flush=True)
    path.with_suffix(".json").write_text(json.dumps(record, sort_keys=True, indent=2)+"\n", encoding="utf-8")

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--family", choices=["rebuilt", "spherical"], required=True)
    parser.add_argument("--bits", type=int, nargs="+", default=[16, 12, 14, 18])
    args = parser.parse_args()
    args.label = "fp32"
    self_test()
    data = controls(args.root)
    for bits in args.bits:
        sweep(args, bits, data)


if __name__ == "__main__":
    with threadpool_limits(4):
        main()
