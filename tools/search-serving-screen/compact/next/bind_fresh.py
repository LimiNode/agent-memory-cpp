"""Bind fresh queries to checked, immutable columns; never take a caller-supplied digest."""
import argparse
import json
from pathlib import Path
import subprocess

from binding import check, LOCKS
from fit_target import documents, source, thq
from layout_lab import record
from prepare_nf import require, sha
from r4_screen_layers import dump
import numpy as np


def german(root, fresh):
    cfg = json.loads((root/"de.json").read_bytes())
    proof = check(cfg, "de", LOCKS)
    queries = fresh/"german"/"queries.f32"
    require(sha(queries) == "f75730494122701144db76c4863efc659ec0765303f2530ad9502427a3c333a1",
            "different held-out queries")
    cfg.update(q=256, queries=queries.as_posix())
    record(fresh/"german-provenance.json", dict(frozen=proof, queries=sha(queries)))
    return cfg


def fiqa(root, fresh, encoder):
    books = root/"layers"
    source(books)
    x = documents(fresh/"fiqa")
    require(sha(fresh/"fiqa/queries.f32") ==
            "09b4420833dfcb4c6d52cb6a1b83a90bb5433be22b9712f2f320ef16356870b0", "FiQA queries")
    t = np.fromfile(books/"thresholds", "<f4").reshape(384, 3)
    c = np.fromfile(books/"base", "<f4").reshape(384, 4)
    conf = dict(n=len(x), q=648, books=books.as_posix(),
                fp=(fresh/"fiqa/docs.f32").as_posix(), queries=(fresh/"fiqa/queries.f32").as_posix())
    for key in ("adc", "pq", "int8"):
        conf[key] = (fresh/("fiqa."+key)).as_posix()
    dump(Path(conf["adc"]), thq(x,t,c)[0])
    subprocess.run([encoder, books, conf["fp"], conf["adc"], str(len(x)),
                    conf["pq"], conf["int8"]], check=True)
    record(fresh/"fiqa-provenance.json",
           dict(encoder=sha(encoder), files={k:sha(Path(conf[k])) for k in ("adc","fp","int8","queries","pq")}))
    return conf


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("dataset", choices=("fiqa","german"))
    for name in ("root", "fresh", "encoder"):
        p.add_argument(name, type=Path)
    args = p.parse_args()
    root, fresh = args.root.resolve(), args.fresh.resolve()
    data = german(root, fresh) if args.dataset == "german" else fiqa(root, fresh, args.encoder.resolve())
    record(fresh/(args.dataset+".json"), data)
