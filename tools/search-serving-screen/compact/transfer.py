"""Transfer the exact DE flat books, not same-sized alternative models."""
import argparse
from pathlib import Path

import faiss
import numpy as np
from threadpoolctl import threadpool_limits

from materialize_de import save
from r4_matched_de import verified
from r4_screen_layers import lsq, require, rslm1, sha
from prepare_screen import NF, NF_Q, build_ivf, dump, write_table

PIN = {"sci": ("5e8e1f8876d78e9d674b004280eb329d5214e6767c5a5e40f895f6b7e8bb3ac1",
               "a832eeb79d2e5741788bdaf353e143e4b6dab5cc594629550b4e43f14e6257cd"),
       "nf": (NF, NF_Q)}


def transfer(name, source, books, out):
    out.mkdir()
    ds, qs = PIN[name]
    docs = verified(source/"docs.f32", ds)
    queries = verified(source/"queries.f32", qs)
    x = np.fromfile(docs, "<f4").reshape(-1, 384)
    q = np.fromfile(queries, "<f4").reshape(-1, 384)
    t = np.fromfile(books/"thresholds", "<f4").reshape(384, 3)
    c = np.fromfile(books/"base", "<f4").reshape(384, 4)
    levels = (x[:, :, None] > t[None, :, :]).sum(axis=2)
    raw = np.sum(levels.reshape(len(x), 96, 4)*np.array([1, 4, 16, 64]), axis=2).astype("u1")
    thq = dump(out, name+".thq", raw)
    base = c[np.arange(384), levels]
    dump(out, name+".rslm1", rslm1(x, base))
    for codec, splits, stages in [("lsq32", 1, 32), ("plsq4", 8, 4), ("plsq6", 8, 6)]:
        table = np.fromfile(books/(codec+".book"), "<f4").reshape(splits, stages, 256, 384//splits)
        dump(out, name+"."+codec, lsq(x, base, table))
        print(codec, "done", flush=True)
    table = build_ivf(x, 256)
    ivf = write_table(out, "ivf", table)
    ivf.update(mean=dump(out, "ivf.mean", table["mean"]))
    return dict(n=len(x), q=len(q), docs=docs.as_posix(), queries=queries.as_posix(), thq=thq,
                source=[ds, qs, sha(Path(thq))], ivf=ivf, faiss=faiss.__version__,
                producer=sha(Path(__file__)), models={k.name: sha(k) for k in books.glob("*.book")})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("name", choices=PIN)
    for key in ("source", "books", "out"):
        parser.add_argument(key, type=Path)
    cfg = parser.parse_args()
    with threadpool_limits(4):
        faiss.omp_set_num_threads(4)
        save(cfg.out, cfg.name, transfer(cfg.name, cfg.source, cfg.books, cfg.out))
