"""Same-corpus 8-bit anchor sensitivity. Keep queries out of the training process."""
import argparse
import hashlib
from itertools import combinations
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from r4_matched_sweep import TARGETS, gather, rank
from r4_screen_build import DOCS, SEEDS, layout, load, matrix, train
from r4_screen_inputs import require, read_collection, sha
from r4_screen_routes import train_ivf


def train_only(source, work):
    for stride in (4, 1):
        output = work / str(stride)
        output.mkdir()
        for name in DOCS:
            train(source, output, name, 8, stride=stride)


def pairs(x):
    return (x*(x-1)).sum(dtype="f8") / 2


def ari(first, second):
    pair = first.astype(np.int64)*256 + second
    overlap = pairs(np.bincount(pair))
    a, b = [pairs(np.bincount(seq)) for seq in (first, second)]
    expected = a*b/(len(pair)*(len(pair)-1)/2)
    return float((overlap-expected)/((a+b)/2-expected))


def inspect(row, docs, learned):
    labels = row["addresses"]
    counts = row["counts"].astype("i8")
    ordered = docs[row["order"]].astype("f8")
    sums = np.add.reduceat(ordered, row["starts"].astype("i8"), axis=0)
    pairs_dot = np.sum(sums*sums) - np.sum(ordered*ordered)
    info = dict(cells=len(counts), smallest=int(counts.min()), largest=int(counts.max()),
                coefficient=float(counts.std()/counts.mean()), pair_cosine=float(pairs_dot/(2*pairs(counts))),
                assignment_sha=hashlib.sha256(labels.astype("<u4").tobytes()).hexdigest())
    if learned:
        bits = ((labels[:, None] >> np.arange(8, dtype="u4")) & 1)
        require(np.all(bits.std(0) > 0), "collapsed bit")
        corr = np.abs(np.corrcoef(bits.T))[np.triu_indices(8, 1)]
        info.update(mean_bit_corr=float(corr.mean()), max_bit_corr=float(corr.max()))
    return info

def build(args, docs, name, stride):
    output = []
    for seed in SEEDS:
        if stride:
            origin = args.previous if stride == 16 else args.out / str(stride)
            folder = origin / f"{name}-{len(docs)}-w8"
            config = json.loads((folder / f"{seed}.json").read_bytes())
            path = folder / f"{seed}-layout.npz"
            require(config.get("anchor_stride", 16) == stride and config["seed"] == seed and
                    config["source"] == DOCS[name][1] and sha(path) == config["layout"] and
                    sha(folder / f"{seed}-model.npz") == config["model"], "training drift")
            with np.load(path) as data:
                row = dict(data)
        else:
            _, labels = train_ivf(docs, seed, 256)
            row = layout(docs, labels, 8, load("run-neuroute-width-scale-budget"),
                         load("run-neuroute-r4-document-representatives"),
                         load("materialize-neuroute-r4-layout-benchmark"))
        require(np.array_equal(np.sort(row["order"]), np.arange(len(docs))), "partial layout")
        row["inverse"] = np.searchsorted(row["occupied"], row["addresses"])
        output.append(row)
    return output

def screen(args, name, stride):
    docs = matrix(args.source, name)
    rows = build(args, docs, name, stride)
    queries = matrix(args.source, name, True)
    ignored = read_collection(args.source, name)[-1]
    coarse = [queries @ np.ascontiguousarray(r["mean"].T) for r in rows]
    exact = queries.astype("f8") @ docs.astype("f8").T
    fine = queries @ docs.T
    results = {k: [] for k in TARGETS}
    fixed = {k: [] for k in TARGETS}
    full = np.arange(len(docs))
    for i, skipped in enumerate(ignored):
        pool = np.setdiff1d(full, list(skipped))
        truth = pool[np.lexsort((pool, -exact[i, pool]))][:10]
        # Score the same FF32 representatives irrespective of output
        # suppression. They are routing features, not returned candidates.
        streams = [rank(r, c[i], fine[i], 64, truth) for r, c in zip(rows, coarse, strict=True)]
        covered = np.logical_or.reduce([s[3] for s in streams])
        values, first, ends = gather(rows, streams)
        keep = ~np.isin(values, list(skipped))
        allowed, at = values[keep], first[keep]
        for goal in TARGETS:
            # Additional, post-hoc work control: consume at most this
            # many raw IDs, even when duplicates or suppression reduce
            # yield. Also price stopping before the last incomplete cell.
            visits = min(goal, int(ends[-1]))
            whole = int(ends[np.searchsorted(ends, visits, side="right")-1]) if ends[0] <= visits else 0
            valid = allowed[at < visits]
            fixed[goal].append([visits, len(valid), np.isin(truth, valid).mean(), whole,
                                np.isin(truth, allowed[at < whole]).mean()])
            cutoff = at[goal-1]+1 if len(at) >= goal else ends[-1]
            visits = ends[np.searchsorted(ends, cutoff)]
            candidates = allowed[at < visits]
            require(not (set(candidates) & skipped), "suppressed hit")
            hits = np.isin(truth, candidates)
            require(not np.any(hits & ~covered), "invalid coarse reach")
            results[goal].append([covered.mean(), hits.mean(), len(candidates),
                                  visits, visits - (first < visits).sum(),
                                  int(len(candidates) >= goal), sum(s[2] for s in streams)])
    return dict(geometry=[inspect(row, docs, stride) for row in rows],
                ari=[ari(a["addresses"], b["addresses"]) for a, b in combinations(rows, 2)],
                columns="coarse recall unique visits duplicate reached refine".split(),
                fixed_columns="visits unique recall whole_visits whole_recall".split(),
                fixed={k: np.mean(r, axis=0).tolist() for k, r in fixed.items()},
                sweep={k: np.mean(r, axis=0).tolist() for k, r in results.items()})


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("source", type=Path)
    cli.add_argument("previous", type=Path)
    cli.add_argument("out", type=Path)
    cli.add_argument("--train-only", action="store_true")
    options = cli.parse_args()
    with threadpool_limits(4):
        if options.train_only:
            options.out.mkdir()
            train_only(options.source, options.out)
        else:
            report = {}
            for corpus in DOCS:
                report[corpus] = {}
                for step in (16, 4, 1, 0):
                    record = screen(options, corpus, step)
                    print(corpus, step, record["sweep"][512], flush=True)
                    report[corpus][step or "ivf"] = record
            with (options.out / "geometry-work.json").open("x", encoding="utf-8") as file:
                json.dump(report, file, indent=2, allow_nan=False)
