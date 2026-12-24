"""Post-replay seed control, separate from the predeclared FiQA fits."""
import argparse
import json
from pathlib import Path
import time

import faiss
import numpy as np
from threadpoolctl import threadpool_limits

from fit_target import METHODS, documents, fit_lsq, source, split, thq
from layout_lab import record
from prepare_nf import require, sha
from r4_screen_layers import dump


def run(args):
    source(args.books)
    check = json.loads((args.root / "seed-v4.json").read_bytes())
    require(check["same"] == check["n"] == 18362 and check["effective"] == 20260957 and
            check["cli"] == 20260925, "missing archived seed replay")
    target = args.root / args.base
    ids = split()
    require(np.array_equal(ids, np.fromfile(target / "train.u4", "<u4")), "different train")
    train = documents(args.root / "fiqa")[ids]
    thresholds = np.fromfile(target / "thresholds", "<f4").reshape(384, 3)
    centers = np.fromfile(target / "base", "<f4").reshape(384, 4)
    residual = train - thq(train, thresholds, centers)[1]
    out = args.root / (args.base + "-v4")
    out.mkdir()
    # This is an isolated process; retain the nominal-seed fit and its receipt.
    METHODS["lsq32"] = (1, 32, check["effective"])
    start = time.perf_counter()
    book = fit_lsq(residual, "lsq32")
    require(np.isfinite(book).all(), "invalid LSQ32 table")
    dump(out / "lsq32.book", book.astype("<f4"))
    receipt = dict(mode=args.base, corpus=sha(args.root / "fiqa/docs.f32"),
                   base=sha(target / "base"), thresholds=sha(target / "thresholds"),
                   train=sha(target / "train.u4"), rows=len(train), method=METHODS["lsq32"],
                   seconds=time.perf_counter()-start, book=sha(out / "lsq32.book"),
                   faiss=faiss.__version__, omp=faiss.omp_get_max_threads())
    record(out / "fit.json", receipt)
    print(receipt)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("books", type=Path)
    p.add_argument("root", type=Path)
    p.add_argument("base", choices=("fixed", "joint"))
    with threadpool_limits(1, user_api="blas"):
        faiss.omp_set_num_threads(8)
        run(p.parse_args())
