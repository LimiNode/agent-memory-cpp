"""Corpus-only spherical Lloyd with exhaustive assignments and a CPU oracle."""
from __future__ import annotations

import argparse
import ctypes
import json
import os
from pathlib import Path
import time

import numpy as np
from threadpoolctl import threadpool_limits

from r4_reconstruct_heads import CORPUS, SEEDS
from r4_screen_inputs import require, sha


def kernel(path):
    if not path:
        def cpu(docs, centres):
            size = max(1, 16_000_000 // len(centres))
            return np.concatenate([(docs[i:i+size] @ centres.T).argmax(1)
                                   for i in range(0, len(docs), size)]).astype("<i4")
        return cpu
    dll = ctypes.CDLL(str(path.resolve()))
    vector = np.ctypeslib.ndpointer(dtype="<f4", ndim=2, flags="C_CONTIGUOUS")
    ids = np.ctypeslib.ndpointer(dtype="<i4", ndim=1, flags="C_CONTIGUOUS")
    dll.assign.argtypes = [vector, ctypes.c_int, vector, ctypes.c_int, ids]
    dll.assign.restype = ctypes.c_int

    def assign(docs, centres):
        result = np.full(len(docs), -1, dtype="<i4")
        require(docs.shape[1] == centres.shape[1] == 384, "assignment dimension")
        rc = dll.assign(docs, len(docs), centres, len(centres), result)
        require(not rc and result.min() >= 0 and result.max() < len(centres),
                f"exhaustive assignment failed: {rc}")
        return result

    return assign


def self_test(assign):
    rng = np.random.default_rng(42)
    x = rng.integers(-2, 3, (2083, 384)).astype("<f4")
    y = rng.integers(-2, 3, (521, 384)).astype("<f4")
    y[513] = y[1]
    x[0] = y[1]
    x[1] = 0
    expected = (x @ y.T).argmax(1)
    require(expected[0] == 1 and expected[1] == 0 and
            np.array_equal(assign(x, y), expected), "assignment tie or tail error")


def unit(x):
    norm = np.linalg.norm(x.astype(np.float64), axis=1, keepdims=True)
    require(np.all(norm > 0) and np.isfinite(norm).all(), "invalid centroid")
    return (x / norm).astype("<f4")


def update(docs, labels, centres, limit=16384):
    # Batch complete clusters only, preserving stable sample order, FP64
    # reduction, division and normalization. Keep empty centres unchanged.
    order = np.argsort(labels, kind="stable")
    active, pos = np.unique(labels[order], return_index=True)
    offsets = np.append(pos, len(order))
    lo = 0
    while lo < len(active):
        hi = max(lo + 1, np.searchsorted(offsets, offsets[lo] + limit, side="right") - 1)
        ix = order[offsets[lo]:offsets[hi]]
        starts = pos[lo:hi] - offsets[lo]
        sizes = np.diff(offsets[lo:hi+1])[:, None]
        if len(ix) <= limit:
            sums = np.add.reduceat(docs[ix], starts, axis=0, dtype=np.float64)
        else:
            # One oversize cluster: tile columns instead of cutting its sum.
            sums = np.empty((1, docs.shape[1]), dtype=np.float64)
            for j in range(0, docs.shape[1], 4):
                sums[:, j:j+4] = np.add.reduceat(docs[ix, j:j+4], starts, axis=0, dtype=np.float64)
        centres[active[lo:hi]] = unit(sums / sizes)
        lo = hi


def check_update():
    rng = np.random.default_rng(42)
    x = rng.normal(size=(32771, 384)).astype("<f4")
    init = x[:706].copy()
    labels = rng.integers(0, 705, len(x))
    labels[::3] = 2
    labels[-1] = 705
    labels[labels == 704] = 1
    order = np.argsort(labels, kind="stable")
    active, starts = np.unique(labels[order], return_index=True)
    sums = np.add.reduceat(x[order], starts, axis=0, dtype=np.float64)
    expected = init.copy()
    expected[active] = unit(sums / np.diff(np.append(starts, len(order)))[:, None])
    update(x, labels, init, 256)
    require(np.array_equal(expected, init), "tiled spherical update drift")


def train(docs, k, seed, assign):
    rng = np.random.default_rng(seed)
    initial = rng.choice(len(docs), k, replace=False)
    centres = np.empty((k, docs.shape[1]), dtype="<f4")
    for start in range(0, k, 16384):
        centres[start:start+16384] = unit(docs[initial[start:start+16384]])
    for _ in range(12):
        labels = assign(docs, centres)
        update(docs, labels, centres)
    return centres, assign(docs, centres)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--cuda", type=Path)
    parser.add_argument("--test-only", action="store_true")
    args = parser.parse_args()
    if args.cuda:
        runtime = Path(os.environ["CUDA_PATH"]) / "bin" / "x64"
        library_search = os.add_dll_directory(str(runtime))
    assign = kernel(args.cuda)
    self_test(assign)
    check_update()
    print("validated assignment, 2083 x 521 + ties", flush=True)
    if args.test_only:
        return
    path = args.source / "evaluation-document-vectors.f32"
    require(sha(path) == CORPUS, "unknown document matrix")
    docs = np.memmap(path, dtype="<f4", mode="r").reshape(-1, 384)
    args.work.mkdir(exist_ok=True, parents=True)
    for width in (16, 12, 14, 18):
        for seed in SEEDS:
            label_file = args.work / f"rebuilt-{width}-{seed}.u32le"
            k = len(np.unique(np.fromfile(label_file, "<u4")))
            dest = args.work / f"spherical-{width}-{seed}.npz"
            receipt = dest.with_suffix(".json")
            if receipt.exists():
                row = json.loads(receipt.read_bytes())
                require(row["sha256"] == sha(dest) and row["k"] == k and
                        row["matched"] == sha(label_file), "cached spherical layout mismatch")
                continue
            start = time.perf_counter()
            centres, labels = train(docs, k, seed, assign)
            counts = np.bincount(labels, minlength=k)
            np.savez(dest, centres=centres, labels=labels.astype("<u4"))
            row = dict(seed=seed, width=width, k=k, occupied=int((counts != 0).sum()),
                       median=int(np.median(counts)), p99=int(np.percentile(counts, 99)),
                       maximum=int(counts.max()), seconds=time.perf_counter() - start,
                       docs=CORPUS, matched=sha(label_file), sha256=sha(dest),
                       compute="cublas-pedantic-f32" if args.cuda else "numpy-f32",
                       binary=sha(args.cuda) if args.cuda else None)
            receipt.write_text(json.dumps(row, indent=2, sort_keys=True) + "\n", encoding="utf-8")
            print(json.dumps(row), flush=True)


if __name__ == "__main__":
    with threadpool_limits(4):
        main()
