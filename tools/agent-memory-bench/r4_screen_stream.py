"""Prefix-frozen ArguAna mutations. Private, synthetic lifecycle controls."""
from pathlib import Path
import argparse
import json
import struct
import time

import numpy as np
from threadpoolctl import threadpool_limits

from r4_screen_build import SEEDS, matrix, load, require, sha
from r4_screen_routes import train_ivf, unit

PREFIX = 6505
DIM = 384
FLUSH = 256
INSERT, UPDATE, DELETE = 1, 2, 3
EVENTS = 8674 + 2169//4 + 2169//8
HEADER = struct.Struct("<6I")
WIDTH = HEADER.size + DIM * 4
LOCK = json.loads(Path(__file__).with_name("r4_screen_identity.json").read_bytes())


def edits(docs):
    for i, vector in enumerate(docs):
        yield (i, INSERT, vector)
        count = i + 1 - PREFIX
        if count <= 0:
            continue
        # A prefix permutation without replacement, disjoint edit and
        # removal sets. Append-only event numbers are the physical versions.
        if count % 4 == 0:
            old = (count//4 * 157) % PREFIX
            yield old, UPDATE, unit(docs[old] * 0.6 + vector * 0.4)
        if count % 8 == 0:
            old = ((count//8 + 1000) * 157) % PREFIX
            yield old, DELETE, np.zeros(DIM, dtype="<f4")


def prefix_models(training):
    models = []
    folder = training / f"arg-{PREFIX}-w8"
    for seed in SEEDS:
        receipt = json.loads((folder / f"{seed}.json").read_bytes())
        require([folder.name, seed, receipt["model"], receipt["layout"]] in LOCK["topology"],
                "unfrozen prefix model")
        paths = [folder / f"{seed}-{key}.npz" for key in ("model", "layout")]
        for key, path in zip(("model", "layout"), paths, strict=True):
            require(receipt[key] == sha(path) and receipt["population"] == PREFIX, "wrong frozen input")
        with np.load(paths[0]) as p, np.load(paths[1]) as z:
            models.append((dict(p), z["median"], z["addresses"], receipt["model"], receipt["layout"]))
    return models


def elapsed(start):
    return round((time.perf_counter() - start) * 1e6, 3)


def distribution(values):
    require(len(values) and np.isfinite(values).all(), "missing or nonfinite samples")
    return dict(zip(("p50", "p95", "p99", "max"), np.round(np.percentile(values, [50, 95, 99, 100]), 5),
                    strict=True), count=len(values))


def prepare(source, training, out):
    docs = matrix(source, "arg")
    rows = list(edits(docs))
    require(len(rows) == EVENTS, "schedule")
    units, kinds, values = (np.array(x) for x in zip(*rows, strict=True))
    require(len(set(units[kinds != INSERT])) == EVENTS - len(docs), "repeat edit")
    vectors = values[kinds != DELETE]
    models = prefix_models(training)
    module = load("run-neuroute-width-scale-budget")
    t = time.perf_counter()
    centres, initial = train_ivf(docs[:PREFIX], SEEDS[0])
    setup = elapsed(t)
    keys = np.zeros((EVENTS, 4), dtype="<u4")
    t = time.perf_counter()
    keys[kinds != DELETE, 0] = (vectors @ centres.T).argmax(axis=1)
    ivf = elapsed(t)
    require(np.array_equal(initial, keys[:PREFIX, 0]), "IVF admission drift")
    t = time.perf_counter()
    drift = []
    for j, (params, threshold, old, _, _) in enumerate(models, 1):
        keys[kinds != DELETE, j] = module.addresses_from_logits(module.scale.infer_batched(vectors, params) - threshold)
        # A committed assignment is authoritative. Changing GEMM shape
        # can perturb logits exactly on the training median.
        drift.append(np.flatnonzero(old != keys[:PREFIX, j]).tolist())
        keys[:PREFIX, j] = old
    neural = elapsed(t)
    # Separate actual one-row incremental assignment from batched preparation.
    latency = []
    for i in np.flatnonzero(kinds[PREFIX:] != DELETE) + PREFIX:
        t = time.perf_counter()
        x = values[i:i+1]
        answer = [int((x @ centres.T).argmax())]
        for params, threshold, *_ in models:
            answer.append(int(module.addresses_from_logits(module.scale.infer_batched(x, params) - threshold)[0]))
        latency.append(elapsed(t))
        require(np.array_equal(answer, keys[i]), f"batch/point drift {i}")
    out.mkdir()
    with (out / "events").open("xb") as file:
        for i, (uid, kind, v) in enumerate(rows):
            file.write(HEADER.pack(uid, kind, *keys[i]))
            file.write(v.astype("<f4").tobytes())
    with (out / "centres").open("xb") as file:
        centres.tofile(file)
    digests = {name: sha(out / name) for name in ("events", "centres")}
    require(digests == LOCK["journal"]["frozen"], "changed schedule or routing")
    digests.update({str(seed): item[-2:] for seed, item in zip(SEEDS, models, strict=True)})
    return {"frozen": digests, "rebatch_difference": drift,
            "train_ivf_us": setup, "ivf_us": ivf, "r4_us": neural,
            "non_delete_rows": len(vectors), "point_both_us": distribution(latency)}


def receipt(path, result):
    with path.open("x", encoding="utf-8") as file:
        json.dump(result, file, indent=2, sort_keys=True, allow_nan=False)
        file.write("\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("training", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    with threadpool_limits(1):
        output = prepare(args.source, args.training, args.out)
    receipt(args.out / "prefix.json", output)
    print(output)
