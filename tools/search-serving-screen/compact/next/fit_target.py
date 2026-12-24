"""Change one factor at a time: frozen DE books, FiQA books or new base.

Training uses documents only. No reads of judges, topic vectors or results.
"""
import argparse
import json
from pathlib import Path
import time

import faiss
import numpy as np
from threadpoolctl import threadpool_limits

from layout_lab import record
from prepare_nf import require, sha
from r4_screen_build import load
from r4_screen_layers import dump

METHODS = {"lsq32": (1, 32, 20260925), "plsq4": (8, 4, 74565), "plsq6": (8, 6, 74565)}
BOOK = {
    "base": "1dd563197d82cd4796625d2ae5ed877ca67efaafcfb215145a7113a2cc17ebd8",
    "thresholds": "ceaa7ed312525bfa81a96b9f53aa79fb7f210387eb190a752051165dbdbd37a4",
    "pq.book": "0636e8631ce818b6da94e095e2eea2caafc47fea8a4e47bb2dc7080df410d528",
    "lsq32.book": "d814f8b82794f4e467e8825801daa198529773b8992433ddc829248dff515cc5",
    "plsq4.book": "e7b1505a3aaf953beeacaf19363adcba2673c5969cf567aa06e517112e7c202f",
    "plsq6.book": "43a6774b59dc1cefc2b7f573b32063112d32b32a47cd306352365eaab733ed7a",
}


def source(path):
    for k, expected in BOOK.items():
        require(sha(path/k) == expected, "source book " + k)


def documents(root):
    path = root/"docs.f32"
    require(sha(path) == json.loads((root/"inputs.json").read_bytes())["files"][path.name] ==
            "236661f2112fef9c1b18a2aad8a9dd206f9f87f8ba670af51ede13e1c21f9773", "docs")
    return np.fromfile(path, "<f4").reshape(57638, 384)


def split():
    return np.random.default_rng(20261221).choice(57638, 25000, replace=False).astype("<u4")


def thq(x, t, c):
    levels = (x[:, :, None] > t).sum(axis=2, dtype="u1")
    packed = (levels.reshape(-1, 96, 4) @ np.array([1, 4, 16, 64], "u1"))
    return packed, c[np.arange(384), levels]


def fit_lsq(residual, name):
    parts, stages, seed = METHODS[name]
    if parts == 1:
        model = faiss.LocalSearchQuantizer(384, stages, 8)
        inner = [model]
    else:
        model = faiss.ProductLocalSearchQuantizer(384, parts, stages, 8)
        inner = [faiss.downcast_AdditiveQuantizer(model.subquantizer(i)) for i in range(parts)]
    for q in inner:
        q.train_iters, q.train_ils_iters, q.encode_ils_iters = 25, 8, 16
        q.icm_iters, q.nperts, q.random_seed = 4, 4, seed
    model.train(np.ascontiguousarray(residual, dtype=np.float32))
    books = [faiss.vector_to_array(q.codebooks) for q in inner]
    return np.stack(books).reshape(parts, stages, 256, 384//parts)


def train(args):
    source(args.books)
    train_ids = split()
    x = documents(args.input)[train_ids]
    audit = load("audit-thq-tq1-pq-residual-gate")
    tq = load("run-thq-turboquant-reference")
    t = np.fromfile(args.books/"thresholds", "<f4").reshape(384, 3)
    c = np.fromfile(args.books/"base", "<f4").reshape(384, 4)
    if args.base == "joint":
        t = np.quantile(x, [.25, .50, .75], axis=0).T.astype("<f4")
        require(np.all(np.diff(t) > 0), "collapsed target thresholds")
    if args.base != "fixed":
        c = audit.fit_centroids(x, t)
    residual = x - thq(x, t, c)[1]
    args.out.mkdir()
    dump(args.out/"train.u4", train_ids)
    dump(args.out/"thresholds", t)
    dump(args.out/"base", c)
    times = {}
    for name in ("pq", "plsq4", "plsq6", "lsq32"):
        start = time.perf_counter()
        if name == "pq":
            delta = residual - tq.quantize_residual(residual, 1)
            table = audit.fit_pq(delta, 8, 20260924, 25, 3)
        else:
            table = fit_lsq(residual, name)
        require(np.isfinite(table).all(), "invalid target table")
        dump(args.out/(name+".book"), table.astype("<f4"))
        times[name] = time.perf_counter()-start
        print(args.base, name, times[name], flush=True)
    record(args.out/"fit.json",
           dict(mode=args.base, corpus=sha(args.input/"docs.f32"), rows=len(x), seed=20261221,
                train=sha(args.out/"train.u4"), methods=METHODS, seconds=times,
                script=sha(Path(__file__)), faiss=faiss.__version__, omp=faiss.omp_get_max_threads(),
                hashes={p.name:sha(p) for p in args.out.iterdir() if p.is_file()}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("books", "input", "out"):
        parser.add_argument("--"+key, type=Path, required=True)
    parser.add_argument("base", choices=("fixed", "centers", "joint"))
    with threadpool_limits(1, user_api="blas"):
        faiss.omp_set_num_threads(8)
        train(parser.parse_args())
