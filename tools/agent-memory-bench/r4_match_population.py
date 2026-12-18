"""Audit physical membership, means and the published assignment of every document."""
import argparse
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from r4_matched_sweep import SEEDS, controls, layout
from r4_reconstruct_heads import CORPUS
from r4_screen_inputs import require, sha


def population(work, family, bits, seed, docs, learned):
    stem = f"{family}-{bits}-{seed}"
    row = layout(work, family, bits, seed)
    if family == "rebuilt":
        source = work / (stem+".u32le")
        require(sha(source) == learned["assigned_sha256"], "learned identity")
        labels = np.fromfile(source, "<u4")
    else:
        source = work / (stem+".npz")
        info = json.loads(source.with_suffix(".json").read_bytes())
        require(info["seed"] == seed and info["width"] == bits and info["docs"] == CORPUS and
                info["k"] == learned["occupied"] and info["matched"] == learned["assigned_sha256"] and
                sha(source) == info["sha256"], "spherical identity")
        with np.load(source) as arrays:
            labels = arrays["labels"]
    require(row["meta"]["input"] == sha(source) and
            np.array_equal(row["occupied"][row["inverse"]], labels), "assignment substitution")
    ids, counts, starts = row["order"], row["counts"], row["starts"]
    positions = np.arange(len(ids)) - np.repeat(starts, counts)
    mask = positions >= 32
    require(np.all((positions[1:] <= 32) | (ids[1:] > ids[:-1])), "unstable tails")
    sizes = np.minimum(counts, 16)
    prefix = ids[positions < 16]
    begin = np.cumsum(sizes, dtype="i8")-sizes
    for lo in range(0, len(begin), 4096):
        sl = slice(lo, lo+4096)
        end = begin[sl][-1] + sizes[sl][-1]
        chunk = docs[prefix[begin[lo]:end]]
        means = np.add.reduceat(chunk, begin[sl]-begin[lo], axis=0) / sizes[sl, None]
        require(np.array_equal(means.astype("<f4"), row["mean"][sl]), "K1 mean drift")
    return dict(layout=row["meta"]["sha256"], input=row["meta"]["input"], occupied=len(counts),
                documents=len(ids), tails=int(mask.sum()), skew=np.percentile(counts, [0, 50, 95, 99, 100]).tolist())


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("raw", type=Path)
    cli.add_argument("work", type=Path)
    cli.add_argument("out", type=Path)
    cli.add_argument("--widths", type=int, nargs="+", default=[12, 14, 16, 18])
    args = cli.parse_args()
    with threadpool_limits(4):
        matrix = controls(args.raw)[0]
        results = json.loads((args.work/"assignments.json").read_bytes())["results"]
        data = {}
        for width in args.widths:
            for seed in SEEDS:
                match = next(r for r in results if r["model"] == f"rebuilt-{width}-{seed}.npz")
                for name in ("rebuilt", "spherical"):
                    tag = f"{name}-{width}-{seed}"
                    data[tag] = population(args.work, name, width, seed, matrix, match)
                    print(tag, data[tag]["occupied"], flush=True)
        with args.out.open("x", encoding="utf-8") as file:
            json.dump(data, file, indent=2)
