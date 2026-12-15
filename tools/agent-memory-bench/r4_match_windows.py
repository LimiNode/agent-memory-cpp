"""Freeze document IDs before comparing any final scorers."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from r4_matched_k1 import frozen
from r4_matched_sweep import controls
from r4_screen_build import matrix
from r4_screen_inputs import read_collection, require, sha
from r4_screen_verify import read_rows
from r4_screen_verify_codecs import thq_cost

DEPTHS = (64, 128, 256, 512)
HISTORICAL = "df1d5504e3ffc2c0acd4af2e5bf573049e9464d4e1d4bff10fa96e4ac1c8dd1d"


def de_windows(args):
    legacy = args.raw / "legacy/r4-fused-candidate-materialization-raw/candidate-fused-flat.bin"
    require(sha(legacy) == HISTORICAL, "DE route drift")
    ids = np.memmap(legacy, "<u4", mode="r").reshape(152, 5000, 37)[:, :, 0]
    layouts = {}
    for family in ("rebuilt", "spherical"):
        path = args.work / f"{family}-16-fp32.npz"
        proof = json.loads(path.with_suffix(".json").read_bytes())
        require(sha(path) == proof["sha256"] and proof["family"] == family
                and proof["label"] == "fp32" and proof["bits"] == 16, "routing drift")
        with np.load(path) as rows:
            layouts[family] = [rows[f"q{i}"] for i in range(len(ids))]
    for i, current in enumerate(ids):
        yield {"legacy": current, **{k: v[i] for k, v in layouts.items()}}, {}


def other_windows(args, name, n, skipped):
    path = args.previous / f"native-{name}-3" / "rows.txt"
    for i, _, routes, short, _ in read_rows(path, n, skipped):
        ids = np.array([j for j in range(n) if j not in skipped[i]])
        yield {"flat": ids, "r4": routes["r4"][0], "ivf": routes["ivf"][0]}, short


def order(ids, scores):
    require(ids.ndim == 1 and scores.shape == ids.shape and np.isfinite(scores).all(), "scores")
    return ids[np.lexsort((ids, -scores))]


def case(args, name):
    if name == "de":
        docs, queries, teacher, _ = controls(args.raw)
        yield from select(args, docs, queries, de_windows(args), teacher)
    else:
        docs, queries = matrix(args.source, name), matrix(args.source, name, True)
        skipped = read_collection(args.source, name)[-1]
        yield from select(args, docs, queries, other_windows(args, name, len(docs), skipped), None)


def select(args, docs, queries, windows, teacher):
    thresholds = np.fromfile(frozen(args.raw, "thresholds"), "<f4").reshape(384, 3)
    for i, (q, (routes, short)) in enumerate(zip(queries, windows, strict=True)):
        if teacher is None:
            all_ids = routes["flat"]
            truth = order(all_ids, docs[all_ids].astype("f8") @ q)[:10]
        else:
            truth = teacher[i]
        for tag, candidates in routes.items():
            ids = np.asarray(candidates)
            require(len(ids) >= DEPTHS[-1] and np.issubdtype(ids.dtype, np.integer)
                    and len(np.unique(ids)) == len(ids) and 0 <= ids.min()
                    and ids.max() < len(docs), f"{i} {tag}: invalid or short route")
            vectors = docs[ids]
            levels = (vectors[:, :, None] > thresholds).sum(2, dtype="u1")
            ranked = order(ids, thq_cost(levels, q, thresholds))[:DEPTHS[-1]]
            if short:
                for k in DEPTHS[:-1]:
                    require(short[tag, k][0] == ranked[:k].tolist(), f"{i} {tag} {k} prefilter")
            route_top = order(ids, vectors.astype("f8") @ q)[:10]
            yield i, tag, len(ids), truth, route_top, ranked


def run(args, name):
    records = list(case(args, name))
    arrays = {}
    for tag in sorted({r[1] for r in records}):
        rows = [r for r in records if r[1] == tag]
        require([r[0] for r in rows] == list(range(len(rows))), "query order")
        for field, column in enumerate(("size", "teacher", "route", "ids"), 2):
            arrays[tag+"_"+column] = np.asarray([r[field] for r in rows], dtype="<u4")
    extent = hashlib.sha256()
    for key in sorted(arrays):
        extent.update(key.encode("ascii")+b"\0"+arrays[key].tobytes())
    path = args.out / (name+".npz")
    np.savez(path, **arrays)
    record = dict(rows=len(records), semantic=extent.hexdigest(), sha256=sha(path),
                  runner=sha(Path(__file__)))
    with path.with_suffix(".json").open("x", encoding="utf-8") as file:
        json.dump(record, file, indent=2)
    print(name, record, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("raw", "source", "previous", "work", "out"):
        parser.add_argument(key, type=Path)
    options = parser.parse_args()
    options.out.mkdir()
    with threadpool_limits(4):
        for corpus in ("de", "cran", "arg"):
            run(options, corpus)
