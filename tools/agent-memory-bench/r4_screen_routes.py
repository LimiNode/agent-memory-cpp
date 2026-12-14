"""Assemble complete partitions, not query-dependent candidate lists."""
import argparse
import json
from pathlib import Path
import time

import numpy as np
from threadpoolctl import threadpool_limits

from r4_screen_build import DOCS, SEEDS, layout, load, matrix, require, sha
from r4_screen_inputs import read_collection


def unit(x):
    length = np.linalg.norm(x.astype(np.float64), axis=-1, keepdims=True)
    require(np.all(length > 0), "invalid centroid")
    return (x / length).astype("<f4")


def train_ivf(docs, seed, k=64):
    # Corpus-only spherical Lloyd control. Immutable cell IDs, lower ID
    # wins exact ties. Keep the prior centroid when a cell empties.
    centres = unit(docs[np.random.default_rng(seed).choice(len(docs), k, replace=False)])
    for _ in range(12):
        labels = (docs @ centres.T).argmax(axis=1)
        for i in np.unique(labels):
            centres[i] = unit(docs[labels == i].mean(axis=0, dtype=np.float64))
    labels = (docs @ centres.T).argmax(axis=1)
    return centres, labels.astype("<u4")


def partitions(z):
    for i, raw in enumerate(z["occupied"]):
        start = z["starts"][i]
        yield int(raw), z["mean"][i], z["order"][start:start+z["counts"][i]]


def write_stream(file, rows, include_mean):
    print(len(rows), file=file)
    for raw, mean, members in rows:
        print(raw, file=file)
        if include_mean:
            print(*(format(v, ".9g") for v in mean), file=file)
        print(len(members), *members, file=file)


def prepare(source, training, out, name):
    module = load("run-neuroute-width-scale-budget")
    far = load("run-neuroute-r4-document-representatives")
    physical = load("materialize-neuroute-r4-layout-benchmark")
    docs = matrix(source, name)
    _, queries, _, suppressed = read_collection(source, name)
    folder = training / f"{name}-{len(docs)}-w8"
    initial = time.perf_counter()
    with (out / f"{name}.routes").open("x", encoding="ascii", newline="\n") as file:
        print(len(docs), len(queries), file=file)
        for skip in suppressed:
            print(len(skip), *sorted(skip), file=file)
        for seed in SEEDS:
            z = folder / f"{seed}-layout.npz"
            require(sha(z) == json.loads((folder / f"{seed}.json").read_bytes())["layout"], "layout mismatch")
            with np.load(z) as data:
                rows = list(partitions(dict(data)))
            write_stream(file, rows, False)
        centres, labels = train_ivf(docs, SEEDS[0])
        rows = [(int(i), centres[i], np.flatnonzero(labels == i)) for i in np.unique(labels)]
        require(len(rows) == 64, "empty primary cell")
        write_stream(file, rows, True)
        for width in (8, 5):
            for seed in SEEDS:
                if width == 8:
                    _, assignments = train_ivf(docs, seed, 256)
                else:
                    planes = np.random.default_rng(seed).standard_normal((384, 5), dtype=np.float32)
                    assignments = module.addresses_from_logits(docs @ planes)
                built = layout(docs, assignments, width, module, far, physical)
                write_stream(file, list(partitions(built)), True)
    print(name, sha(out / f"{name}.routes"), time.perf_counter()-initial, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "training", "out"):
        parser.add_argument(key, type=Path)
    args = parser.parse_args()
    args.out.mkdir()
    with threadpool_limits(4):
        for name in DOCS:
            prepare(args.source, args.training, args.out, name)
