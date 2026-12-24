"""Post hoc split-6 BLAS contrast, separate from the archived eight-split fit."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import time

import faiss
import numpy as np
import threadpoolctl


ROOT = Path(__file__).resolve().parent
ROWS, DIMS, GROUP, WIDTH = 25000, 384, 5, 48
STAGES, CENTROIDS, SEED, OMP = 6, 256, 74565, 8
TUNING = dict(train_iters=25, train_ils_iters=8, encode_ils_iters=16,
              icm_iters=4, nperts=4, random_seed=SEED)
EXPECTED = {
    "train": "1f581860cff679989f0661fb27623c650bc130e8ed4593b0abe08e5474c00b80",
    "thresholds": "ceaa7ed312525bfa81a96b9f53aa79fb7f210387eb190a752051165dbdbd37a4",
    "base": "1dd563197d82cd4796625d2ae5ed877ca67efaafcfb215145a7113a2cc17ebd8",
    "historical": "43a6774b59dc1cefc2b7f573b32063112d32b32a47cd306352365eaab733ed7a",
    "reproduced": "66f5f7d305b2ed7f28bebc1602b5ea8610580dd7d36b8e3b273b7b41bcf105a6",
    "pyd": "31bf800d7899fd93538c02b556422017da73187fc25d56a9b174116f1aa5b3d5",
}
RESIDUAL = "1218d7915d7e3b010bc4385fb8ffb938e0462b94e624dc83b32a3bb31a1ed6f1"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def sha_array(array):
    return hashlib.sha256(np.ascontiguousarray(array, dtype="<f4")).hexdigest()


def library_state(pool):
    # Keep useful runtime metadata and omit the absolute user install path.
    return [dict(entry, filepath=Path(entry["filepath"]).name) for entry in pool]


def compare(book, reference):
    delta = np.abs(book.astype(np.float64) - reference)
    equal = book.view("<u4") == reference.view("<u4")
    return dict(reference_group_sha256=sha_array(reference), words=int(equal.size),
                equal_words=int(equal.sum()), unequal_by_stage=(~equal).sum(axis=(1, 2)).tolist(),
                max_abs=float(delta.max()))


def run(args):
    require(os.name == "nt" and np.little_endian and faiss.__version__ == "1.15.0",
            "expected the pinned little-endian Windows Faiss build")
    inputs = {k: getattr(args, k).resolve() for k in EXPECTED if k != "pyd"}
    inputs["pyd"] = Path(faiss._swigfaiss.__file__).resolve()
    require({k: sha(path) for k, path in inputs.items()} == EXPECTED, "input checksum mismatch")
    train = np.fromfile(inputs["train"], "<f4").reshape(ROWS, DIMS)
    thresholds = np.fromfile(inputs["thresholds"], "<f4").reshape(DIMS, 3)
    base = np.fromfile(inputs["base"], "<f4").reshape(DIMS, 4)
    levels = (train[:, :, None] > thresholds).sum(axis=2, dtype="u1")
    residual = np.ascontiguousarray(train - base[np.arange(DIMS), levels], dtype=np.float32)
    require(sha_array(residual) == RESIDUAL, "different full residual")
    split = np.ascontiguousarray(residual[:, GROUP * WIDTH:(GROUP + 1) * WIDTH], dtype=np.float32)
    require(split.shape == (ROWS, WIDTH) and split.strides == (WIDTH * 4, 4)
            and split.flags.c_contiguous, "non-contiguous split")
    split_sha = sha_array(split)
    book_shape = (DIMS // WIDTH, STAGES, CENTROIDS, WIDTH)
    reference = {k: np.fromfile(inputs[k], "<f4").reshape(book_shape)[GROUP]
                 for k in ("historical", "reproduced")}
    paths = ROOT / "plsq6-blas-control"
    require(paths.resolve() == paths and ROOT.drive.upper() == "D:", "scratch must stay on D:")
    paths.mkdir(exist_ok=True)
    tag = paths / ("split6-omp8-blas" + str(args.blas))
    book_path, report_path = tag.with_suffix(".book"), tag.with_suffix(".json")
    require(not book_path.exists() and not report_path.exists(), "preserve existing results")
    before = threadpoolctl.threadpool_info()
    with threadpoolctl.threadpool_limits(args.blas, user_api="blas"):
        faiss.omp_set_num_threads(OMP)
        active = threadpoolctl.threadpool_info()
        faiss_blas = [item for item in active if item["user_api"] == "blas"
                      and item["internal_api"] == "openblas"
                      and Path(item["filepath"]).parent.name.lower() == "faiss_cpu.libs"]
        require(len(faiss_blas) == 1 and faiss_blas[0]["num_threads"] == args.blas
                and faiss.omp_get_max_threads() == OMP, "failed to apply thread control")
        blas_path = Path(faiss_blas[0]["filepath"]).resolve()
        blas_sha = sha(blas_path)
        q = faiss.LocalSearchQuantizer(WIDTH, STAGES, 8)
        for key, value in TUNING.items():
            setattr(q, key, value)
        require(all(getattr(q, key) == value for key, value in TUNING.items()),
                "failed to apply LSQ tuning")
        start = time.perf_counter()
        q.train(split)
        seconds = time.perf_counter() - start
        book = np.ascontiguousarray(faiss.vector_to_array(q.codebooks).reshape(book_shape[1:]),
                                    dtype="<f4")
        require(np.array_equal(faiss.vector_to_array(q.codebook_offsets),
                               np.arange(STAGES + 1) * CENTROIDS), "unexpected codebook offsets")
        after = threadpoolctl.threadpool_info()
        require(library_state(active) == library_state(after)
                and faiss.omp_get_max_threads() == OMP, "different final thread state")
    require(np.isfinite(book).all() and sha_array(split) == split_sha and sha(blas_path) == blas_sha
            and {k: sha(path) for k, path in inputs.items()} == EXPECTED, "input or runtime drift")
    result = dict(group_zero_based=GROUP, dimensions=WIDTH, rows=ROWS, stages=STAGES, nbits=8,
                  faiss=faiss.__version__, compile_options=faiss.get_compile_options(),
                  python=platform.python_version(), numpy=np.__version__,
                  threadpoolctl=threadpoolctl.__version__, omp=OMP, blas_threads=args.blas,
                  runner_sha256=sha(Path(__file__)), inputs=EXPECTED, residual_sha256=RESIDUAL,
                  split_sha256=split_sha, faiss_openblas_sha256=blas_sha,
                  threadpool_before=library_state(before), threadpool_started=library_state(active),
                  threadpool_after_fit=library_state(after), tuning=TUNING, fit_seconds=seconds,
                  groups={k: compare(book, v) for k, v in reference.items()},
                  book_sha256=sha_array(book),
                  scope="Post hoc single LocalSearchQuantizer, not the historical 8-split wrapper. "
                  "A match or divergence is evidence of sensitivity, not causal proof for that run.")
    with book_path.open("xb") as stream:
        stream.write(book.tobytes())
    require(sha(book_path) == result["book_sha256"], "output checksum mismatch")
    with report_path.open("x", encoding="utf-8", newline="\n") as stream:
        print(json.dumps(result, sort_keys=True, indent=2, allow_nan=False), file=stream)
    print(report_path, result["groups"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("train", "thresholds", "base", "historical", "reproduced"):
        parser.add_argument("--" + arg, required=True, type=Path)
    parser.add_argument("--blas", required=True, type=int, choices=(1, 36))
    run(parser.parse_args())
