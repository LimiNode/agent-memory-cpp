"""Shared FF32 posting builder. Validate stable tails even for 18-bit IDs."""
import argparse
import json
from pathlib import Path
import time

import numpy as np
from threadpoolctl import threadpool_limits

from r4_reconstruct_heads import CORPUS, SEEDS
from r4_screen_build import load, require, sha


def group(docs, labels, bits, module, far, physical):
    index = module.scale.build_index(labels, bits)
    occupied, selected, sizes = far.build_actual_representatives(docs, labels, index, 32)
    far.audit_representatives(labels, occupied, selected, sizes, index["counts"])
    counts = index["counts"][occupied].astype("<u4")
    order = index["order"].copy()
    starts = index["offsets"][occupied].astype("<u4")
    # Original physical writer assumes 65536 address slots. Rebuild the
    # identical order from disjoint FF prefix and stable untouched tail.
    mask = np.arange(32)[None, :] < sizes[:, None]
    reps = selected.T[mask]
    picked = np.zeros(len(labels), dtype=bool)
    picked[reps] = True
    tail = order[~picked[order]]
    off = np.arange(len(order)) - np.repeat(starts, counts)
    prefix = off < np.repeat(sizes, counts)
    order[prefix], order[~prefix] = reps, tail
    require(np.array_equal(np.sort(order), np.arange(len(labels))) and
            np.array_equal(labels[order], np.repeat(occupied, counts)), "posting permutation")
    if bits == 16:
        offsets = np.cumsum(np.r_[0, sizes[:-1]], dtype=np.int64)
        old, _, addr = physical.address_order(labels, occupied, offsets, sizes, reps)
        require(np.array_equal(order, old) and np.array_equal(addr, starts), "historical order")
    ids = order[off < 16]
    lengths = np.minimum(counts, 16)
    first = np.cumsum(np.r_[0, lengths[:-1]], dtype=np.int64)
    mean = np.add.reduceat(docs[ids], first, axis=0) / lengths[:, None]
    return dict(occupied=occupied, starts=starts, counts=counts, order=order, mean=mean.astype("<f4"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--family", choices=["rebuilt", "spherical"], required=True)
    parser.add_argument("--bits", type=int, nargs="+", default=[16, 12, 14, 18])
    args = parser.parse_args()
    file = args.source / "evaluation-document-vectors.f32"
    require(sha(file) == CORPUS, "unknown documents")
    docs = np.memmap(file, mode="r", dtype="<f4").reshape(-1, 384)
    module = load("run-neuroute-width-scale-budget")
    far = load("run-neuroute-r4-document-representatives")
    physical = load("materialize-neuroute-r4-layout-benchmark")
    manifest = json.loads((args.work / "assignments.json").read_bytes())
    for bits in args.bits:
        for seed in SEEDS:
            stem = f"{args.family}-{bits}-{seed}"
            if args.family == "spherical":
                src = args.work / f"{stem}.npz"
                require(sha(src) == json.loads(src.with_suffix(".json").read_bytes())["sha256"],
                        "spherical input")
                with np.load(src, allow_pickle=False) as data:
                    labels = data["labels"]
            else:
                src = args.work / f"{stem}.u32le"
                expected = next(row["assigned_sha256"] for row in manifest["results"]
                                if row["model"] == stem + ".npz")
                require(sha(src) == expected, "learned input")
                labels = np.fromfile(src, "<u4")
            require(labels.shape == (len(docs),) and labels.max() < (1 << bits), "labels")
            dest = args.work / f"{stem}-ff.npz"
            receipt = dest.with_suffix(".json")
            if receipt.exists():
                row = json.loads(receipt.read_bytes())
                require(row["input"] == sha(src) and row["sha256"] == sha(dest), "FF cache")
                continue
            start = time.perf_counter()
            arrays = group(docs, labels, bits, module, far, physical)
            np.savez(dest, **arrays)
            row = dict(family=args.family, seed=seed, bits=bits, sha256=sha(dest), input=sha(src),
                       seconds=time.perf_counter() - start, n=len(arrays["counts"]),
                       skew=np.percentile(arrays["counts"], [0, 50, 95, 99, 100]).tolist())
            receipt.write_text(json.dumps(row, indent=2, sort_keys=True) + "\n", encoding="utf-8")
            print(json.dumps(row), flush=True)


if __name__ == "__main__":
    with threadpool_limits(4):
        main()
