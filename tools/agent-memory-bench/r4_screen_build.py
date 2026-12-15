"""Recompose a new layout from historical learning, FF and physical builders."""
import argparse
import importlib.util
import json
from pathlib import Path
import sys
import time

import numpy as np
from threadpoolctl import threadpool_limits

from r4_screen_inputs import sha, require

ROOT = Path(__file__).resolve().parent
SEEDS = (2026082701, 2026082702, 2026082703)
DOCS = {"cran": (1400, "a1a6b46c7f1b468de1bd3b461127fd07ba39f35a0b55da2fda23dcfbf92dd77b"),
        "arg": (8674, "eaa07212c2b6ddb4e7d928aab65f77534a8e8ba3fc06850eddc80ca667d54aeb")}
QUERIES = {"cran": (225, "19e8d2baa71a32235662a5947f9ca99df9db29b7e6116ecd493dd4db0c45e3d3"),
           "arg": (1401, "584d5eb714fd6078cec2ce3208114fcac677ee3be7a37ae0a1f7cf60bc0e3c77")}


def load(name):
    spec = importlib.util.spec_from_file_location(name, ROOT / (name + ".py"))
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


def matrix(source, name, query=False):
    path = source / f"{name}-{'query' if query else 'document'}.f32"
    count, expected = (QUERIES if query else DOCS)[name]
    require(sha(path) == expected, "unexpected matrix")
    return np.fromfile(path, dtype="<f4").reshape(count, 384)


def layout(documents, addresses, width, module, far, physical):
    index = module.scale.build_index(addresses, width)
    occupied, selected, sizes = far.build_actual_representatives(documents, addresses, index, 32)
    far.audit_representatives(addresses, occupied, selected, sizes, index["counts"])
    reps = np.concatenate([column[:k] for column, k in zip(selected.T, sizes, strict=True)])
    offsets = np.cumsum(np.r_[0, sizes[:-1]], dtype=np.int64)
    order, inverse, starts = physical.address_order(addresses, occupied, offsets, sizes, reps)
    require(np.array_equal(inverse[order], np.arange(len(order))), "layout inverse mismatch")
    counts = index["counts"][occupied].astype("<u4")
    prefix = np.minimum(counts, 16)
    ids = np.concatenate([order[i:i+k] for i, k in zip(starts, prefix, strict=True)])
    first = np.cumsum(np.r_[0, prefix[:-1]], dtype=np.int64)
    # No L2 renormalization: the mean norm is part of the K1 dot metric.
    mean = np.add.reduceat(documents[ids], first, axis=0) / prefix[:, None]
    for i, start in enumerate(starts):
        row = order[start:start+counts[i]]
        require(np.all(addresses[row] == occupied[i]), "wrong address")
        require(np.array_equal(row[:sizes[i]], selected[:sizes[i], i]), "wrong prefix")
        require(np.all(np.diff(row[sizes[i]:]) > 0), "unstable tail")
    return dict(addresses=addresses, occupied=occupied, starts=starts, counts=counts, order=order,
                mean=mean.astype("<f4"))


def train(source, destination, name, width, n=None, seeds=SEEDS, stride=16):
    module = load("run-neuroute-width-scale-budget")
    far = load("run-neuroute-r4-document-representatives")
    physical = load("materialize-neuroute-r4-layout-benchmark")
    contract = json.loads((ROOT / "neuroute-training-sanity.example.json").read_bytes())
    contract["encoder"].update(bits=width, torch_threads=4)
    treatment = next(t for t in contract["treatments"] if t["id"] == "raw_euclidean_mined_pairs")
    docs = matrix(source, name)[:n]
    require(stride in (1, 4, 16), "unknown document stride")
    anchors = np.arange(0, len(docs), stride, dtype=np.int32)
    data = {"documents": docs, "queries": docs[anchors]}
    trainer = module.trainer
    nn, sim = trainer.alignment.german.v2.nearest(docs, docs, 16, np.arange(len(docs), dtype=np.int32))
    dest = destination / f"{name}-{len(docs)}-w{width}"
    dest.mkdir()
    for seed in seeds:
        start = time.perf_counter()
        params, report = trainer.train_model(
            data, np.arange(len(anchors), dtype=np.int32), nn, sim, nn[anchors, :10], sim[anchors, :10],
            treatment, seed, contract)
        model = dest / f"{seed}-model.npz"
        np.savez(model, **params)
        logits = module.scale.infer_batched(docs, params)
        threshold = np.median(logits, axis=0).astype("<f4")
        keys = module.addresses_from_logits(logits - threshold)
        topology = dest / f"{seed}-layout.npz"
        np.savez(topology, median=threshold, **layout(docs, keys, width, module, far, physical))
        result = {"anchor_stride": stride, "source": DOCS[name][1], "population": len(docs), "width": width,
                  "seed": seed, "model": sha(model), "layout": sha(topology),
                  "occupied": len(np.unique(keys)), "training": report,
                  "total_seconds": time.perf_counter() - start}
        with (dest / f"{seed}.json").open("x", encoding="utf-8") as file:
            json.dump(result, file, indent=2, sort_keys=True)
        print(name, len(docs), seed, result["occupied"], result["total_seconds"], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    args.out.mkdir()
    with threadpool_limits(4):
        for collection in DOCS:
            train(args.source, args.out, collection, 8)
        train(args.source, args.out, "cran", 16, seeds=SEEDS[:1])
        train(args.source, args.out, "arg", 8, 6505)
