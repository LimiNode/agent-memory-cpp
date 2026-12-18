"""Transductive document calibration only. This program never loads a query or a qrel."""
import argparse
import json
from pathlib import Path
import time

import faiss
import numpy as np
from threadpoolctl import threadpool_limits

from r4_reconstruct_heads import CORPUS
from r4_screen_build import DOCS, matrix
from r4_screen_inputs import require, sha
from r4_screen_layers import INPUTS, dump
from r4_screen_verify_codecs import tq_inverse

SEED = 20260921
SHAPES = {"plsq4": (8, 4), "plsq6": (8, 6), "lsq32": (1, 32), "lsq48": (1, 48)}


def samples(args, name):
    if name == "de":
        path = args.raw / "legacy-tmp/native-ann-confirmation-v1/de-1m/e5/evaluation-document-vectors.f32"
        require(sha(path) == CORPUS, "unfrozen DE vectors")
        docs = np.memmap(path, "<f4", mode="r", shape=(1000000, 384))
    else:
        docs = matrix(args.source, name)
    rows = np.random.default_rng(SEED).permutation(len(docs))[:min(4096, len(docs)*4//5)]
    out = args.out / name
    out.mkdir()
    dump(out / "training.ids", rows.astype("<u4"))
    values = docs[rows]
    models = {}
    for key in ("base", "thresholds"):
        file, pin = INPUTS[key]
        require(sha(args.raw / file) == pin, "base identity")
        models[key] = np.fromfile(args.raw / file, "<f4").reshape(384, -1)
    levels = (values[:, :, None] > models["thresholds"]).sum(axis=2)
    return values - models["base"][np.arange(384), levels]


def fit_pq(residual):
    rotation = tq_inverse(np.eye(384))
    signs = np.where(residual @ rotation.T > 0, 0.7978846, -0.7978846)
    scales = np.sqrt(np.mean(residual.astype("f8")**2, axis=1)).astype("<f4")
    target = np.ascontiguousarray(residual - (signs @ rotation)*scales[:, None], dtype="f4")
    books = []
    for i, sub in enumerate(np.split(target, 8, axis=1)):
        kmeans = faiss.Kmeans(48, 256, niter=25, nredo=1, seed=SEED+i, min_points_per_centroid=1)
        kmeans.train(np.ascontiguousarray(sub))
        books.append(kmeans.centroids)
    return np.stack(books)


def fit_additive(residual, parts, stages):
    books = []
    for i, sub in enumerate(np.split(residual, parts, axis=1)):
        dims = sub.shape[1]
        q = faiss.LocalSearchQuantizer(dims, stages, 8)
        q.random_seed = SEED + i
        q.train_iters, q.train_ils_iters, q.encode_ils_iters = 25, 8, 16
        q.icm_iters, q.nperts = 4, min(stages, 4)
        q.train(np.ascontiguousarray(sub))
        require(q.is_trained, "training did not finish")
        books.append(faiss.vector_to_array(q.codebooks).copy().reshape(stages, 256, dims))
    return np.stack(books)


def fit(args, name):
    residual = samples(args, name)
    dst = args.out / name
    report = dict(corpus=CORPUS if name == "de" else DOCS[name][1],
                  seed=SEED, rows=len(residual), train_ids=sha(dst / "training.ids"),
                  faiss=faiss.__version__, threads=faiss.omp_get_max_threads(),
                  runner=sha(Path(__file__)), books={})
    for key in ["pq", *SHAPES]:
        start = time.perf_counter()
        values = fit_pq(residual) if key == "pq" else fit_additive(residual, *SHAPES[key])
        elapsed = time.perf_counter() - start
        stages = 1 if key == "pq" else SHAPES[key][1]
        require(values.dtype == np.dtype("<f4") and values.size == stages * 256 * 384
                and np.isfinite(values).all(), "invalid books")
        target = dst / f"{key}.f32"
        dump(target, values)
        report["books"][key] = dict(time_s=elapsed, bytes=values.nbytes, sha=sha(target))
        print(name, key, report["books"][key], flush=True)
    with (dst / "training.json").open("x", encoding="utf-8") as file:
        json.dump(report, file, indent=2)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("raw", "source", "out"):
        parser.add_argument(field, type=Path)
    options = parser.parse_args()
    options.out.mkdir()
    with threadpool_limits(4):
        faiss.omp_set_num_threads(4)
        for corpus in ("cran", "arg", "de"):
            fit(options, corpus)
