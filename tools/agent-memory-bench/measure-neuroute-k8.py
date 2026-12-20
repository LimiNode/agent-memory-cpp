#!/usr/bin/env python3
"""Verify nested K8 exemplars separately from FF8; emit live route orders."""

import argparse
import importlib.util
from pathlib import Path
import time

import numpy as np


HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("live", HERE / "replay-neuroute-r4-live.py")
live = importlib.util.module_from_spec(spec)
spec.loader.exec_module(live)
k8, read, require = live.k8, live.read, live.require
multi = live.load("run-neuroute-address-multi-prototype")


def same_checkpoint(original, replay):
    left, first = k8.trainer.read_model(original)
    right, second = k8.trainer.read_model(replay)
    seconds = [m["training"].pop("training_seconds") for m in (first, second)]
    require(first == second and left.keys() == right.keys(), "training recipe differs")
    for key, values in left.items():
        require(right[key].dtype == values.dtype and right[key].shape == values.shape and
                right[key].tobytes() == values.tobytes(), f"checkpoint parameter differs: {key}")
    return {"fit_seconds": seconds, "seed": first["seed"], "training": first["training"],
            "original": live.sha(original), "retrained": live.sha(replay),
            "parameters": {k: k8.digest(v) for k, v in left.items()}}


def orders(scores, occupied, limit):
    # The candidate prefix includes the complete boundary tie set before ID order.
    result = np.empty((len(scores), limit), dtype="<u4")
    for i, row in enumerate(scores):
        threshold = np.partition(row, len(row) - limit)[-limit]
        pool = np.flatnonzero(row >= threshold)
        result[i] = pool[np.lexsort((occupied[pool], -row[pool]))[:limit]]
    return result


def run(args):
    manifest = live.frozen_width(args.width)
    (data, held), _ = live.source(args)
    queries = data["queries"][held]
    args.out.mkdir(parents=True, exist_ok=False)
    report = {"scope": "nested mean + farthest exemplars, not FF32 prefixes",
              "runner": live.sha(Path(__file__)), "query_indices": held,
              "teacher_fit": False, "seeds": []}
    for seed in live.SEEDS:
        model = k8.width.model_path(args.width / "models", 16, seed)
        trained = k8.width.model_path(args.trained, 16, seed)
        proof = same_checkpoint(model, trained)
        record, address, _ = live.infer(args, manifest, data, "de-1m", seed)
        require(not record["different"] and record["threshold_matches"], "address replay differs")
        index = k8.scale.build_index(address, 16)
        start = time.perf_counter()
        occupied, prototypes, counts, members = multi.build_nested_prototypes(
            data["documents"], address, index, 8)
        offsets = np.r_[0, np.cumsum(counts, dtype=np.int64)]
        packed = prototypes.transpose(1, 0, 2)[np.arange(8) < counts[:, None]]
        anchor = args.artifacts / "legacy-tmp" / f"semantic-anchor-replay-seed-{seed}.npz"
        with np.load(anchor, allow_pickle=False) as archive:
            require(np.array_equal(archive["centroid_vectors"], prototypes[0]), "K8 centroid mismatch")
            require(np.array_equal(archive["prototype_vectors"], packed), "K8 exemplar mismatch")
            require(np.array_equal(archive["queries"], queries), "K8 query order mismatch")
        proof.update({"rebuild_s": time.perf_counter() - start, "active": len(packed),
                      "addresses": record, "prototype_sha256": k8.digest(packed),
                      "member_sha256": k8.digest(members), "arms": {}})
        del packed
        values = {"members": members, "occupied": occupied, "offsets": offsets}
        start = time.perf_counter()
        for k, scores, work in multi.score_prefixes(queries, prototypes, counts, [1, 8]):
            compute = time.perf_counter() - start
            first = time.perf_counter()
            top = orders(scores, occupied, 8192)
            elapsed = time.perf_counter() - first
            values[f"rows_{k}"] = top
            values[f"scores_{k}"] = np.take_along_axis(scores, top, axis=1)
            proof["arms"][k] = {"dot_products_per_query": work // len(queries),
                                "prefix_increment_batch_seconds": compute,
                                "selection_batch_seconds": elapsed}
            start = time.perf_counter()
        path = args.out / f"{seed}.npz"
        np.savez(path, **values)
        proof["output"] = live.sha(path)
        report["seeds"].append(proof)
        (args.out / "k8.json").write_bytes(k8.width.canonical(report))
        print(seed, proof["active"], proof["prototype_sha256"], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("width", "artifacts", "trained", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    run(parser.parse_args())
