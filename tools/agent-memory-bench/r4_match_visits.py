"""Post-hoc equal-work control; do not substitute for the frozen target plot."""
import argparse
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from r4_matched_sweep import SEEDS, TARGETS, choose, controls, gather, layout, rank, require, sha


def within(counts, ordered, cap):
    # All selected cells get their full FF32, no partial score.
    ends = np.cumsum(np.minimum(counts[ordered], 32), dtype=np.int64)
    size = int(np.searchsorted(ends, cap, side="right"))
    require(size > 0 and ends[size-1] <= cap, "insufficient FF32 budget")
    return size


def price(docs, first, ends, truth, cap):
    # Show clipping inside the last posting separately from the arm
    # allowed to read complete blocks only. Count repeated IDs as work.
    visits = min(cap, int(ends[-1]))
    limit = np.searchsorted(ends, visits, side="right")
    boundary = int(ends[limit-1]) if limit else 0
    kept = docs[first < visits]
    whole = docs[first < boundary]
    hits = np.isin(truth, kept).sum()
    return [visits, len(kept), visits-len(kept), hits, boundary, np.isin(truth, whole).sum()]


def qualify(work, family, data):
    documents, queries, teacher, _ = data
    rows = [layout(work, family, 16, seed) for seed in SEEDS]
    coarse = [queries @ np.ascontiguousarray(r["mean"].T) for r in rows]
    frozen = work / f"{family}-16-fp32.npz"
    meta = json.loads(frozen.with_suffix(".json").read_bytes())
    require(meta["sha256"] == sha(frozen) and
            meta["inputs"] == [r["meta"]["sha256"] for r in rows], "frozen route")
    caps = (65536, 131072, 262144)
    report = {cap: {k: [] for k in TARGETS} for cap in caps}
    with np.load(frozen, allow_pickle=False) as base:
        for i in range(0, len(queries), 16):
            for j, scores in enumerate(queries[i:i+16] @ documents.T):
                q = i+j
                truth = teacher[q]
                ordered = [choose(c[q], 8192) for c in coarse]
                for cap in caps:
                    streams = [rank(r, c[q], scores, within(r["counts"], idx, cap), truth)
                               for r, c, idx in zip(rows, coarse, ordered, strict=True)]
                    docs, first, ends = gather(rows, streams)
                    if cap == caps[-1]:
                        require(len(first) >= 5000, "missing prefix")
                        through = ends[np.searchsorted(ends, first[4999]+1)]
                        require(np.array_equal(docs[first < through], base[f"q{q}"]), "changed route")
                    spent = sum(s[2] for s in streams)
                    cells = sum(len(s[0]) for s in streams)
                    require(spent <= len(streams)*cap, "over budget")
                    for k, entries in report[cap].items():
                        entries.append([spent, cells] + price(docs, first, ends, truth, k))
    return dict(source=meta["sha256"], coarse=sum(len(r["mean"]) for r in rows),
                data={cap: {k: np.mean(v, axis=0).tolist() for k, v in group.items()}
                      for cap, group in report.items()})


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("root", type=Path)
    cli.add_argument("work", type=Path)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    with threadpool_limits(4):
        inputs = controls(args.root)
        results = {"columns": "refine cells visits unique duplicate hits whole_visits whole_hits".split()}
        for name in ("rebuilt", "spherical"):
            results[name] = qualify(args.work, name, inputs)
            print(name, results[name]["data"][65536][5000], flush=True)
        with args.output.open("x", encoding="utf-8") as file:
            json.dump(results, file, allow_nan=False, sort_keys=True, indent=2)
