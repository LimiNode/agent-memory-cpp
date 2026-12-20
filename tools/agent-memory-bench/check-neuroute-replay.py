#!/usr/bin/env python3
"""Check the historical #228 gain and the native order/control comparison."""
import argparse
import importlib.util
import json
from pathlib import Path

import numpy as np


HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("grid", HERE / "measure-neuroute-frontier.py")
grid = importlib.util.module_from_spec(spec)
spec.loader.exec_module(grid)
require, read = grid.require, grid.read
verified, fusion = grid.live.verified, grid.fusion


def controls():
    def refused(call, text):
        try:
            call()
        except ValueError as exc:
            require(text in str(exc), "unexpected refusal")
            return
        raise AssertionError(text)

    def layout(order):
        table = dict(starts=np.array([0, 4]), counts=np.array([4, 1]),
                     order=np.array(order), occupied=np.array([2, 9]))
        return fusion.verify_layout(table, np.array([2, 2, 9, 2, 2]),
                                    [3, 0, 2], [0, 2, 3], width=2)

    layout([3, 0, 1, 4, 2])
    refused(lambda: layout([3, 0, 4, 1, 2]), "stable corpus order")
    refused(lambda: layout([0, 3, 1, 4, 2]), "FF32 prefix")
    refused(lambda: layout([3, 0, 1, 1, 2]), "posting permutation")
    refused(lambda: layout([3, 0, 1, 2, 4]), "posting assignment")
    # Earlier stream wins a tie. Deduplicate, finish the overshooting posting.
    tables = [dict(starts=[0], counts=[3], order=np.array(r)) for r in ([4, 1, 3], [3, 5, 6])]
    streams = [([0], [1.])] * 2
    ids, seen, cost = fusion.fuse(tables, streams, 4)
    require(ids.tolist() == [4, 1, 3, 5, 6] and (seen, cost) == (2, 6), "wrong merge")
    refused(lambda: fusion.fuse(tables, streams, 6), "exhausted")
    require(grid.ranked(np.ones(3), np.array([3, 1, 2]), 2).tolist() == [1, 2], "boundary tie")


def measure(original, retrained, k8):
    old, new = (read(p / "orders.json") for p in (original, retrained))
    require(old["historical_checkpoint"] and not new["historical_checkpoint"], "wrong origins")
    report = read(k8 / "k8.json")
    require(old["query_rows"] == new["query_rows"] == report["query_indices"], "query order")
    for p in original, retrained:
        ref = read(p / "verified.json")
        require(ref["live_historical_route_replayed"] and ref["rows_verified"] == 2128 and
                ref["canonical_a8192_ids_checked"] == 762082, "incomplete live verification")
        verified(p / "candidates.npz", ref["candidates"])
    with np.load(original / "candidates.npz") as a, np.load(retrained / "candidates.npz") as b:
        require(sorted(a.files) == sorted(b.files) and all(
            a[key].dtype == b[key].dtype and np.array_equal(a[key], b[key]) for key in a.files),
            "candidate stream differs")
        truth = a["teachers"]
    discount = 1. / np.log2(np.arange(2, 12))
    gain, details, cpu = [], [], []
    for seed, ref in zip(grid.SEEDS, report["seeds"], strict=True):
        first, second = (grid.live.one(r["seeds"], seed=seed) for r in (old, new))
        require(first["model"] == ref["original"] and second["model"] == ref["retrained"] and
                first["addresses"] == second["addresses"] == ref["addresses"]["reference"] and
                first["layout"]["physical_order"] == second["layout"]["physical_order"],
                "model, topology or layout differs")
        folder = retrained / str(seed)
        hashes, times = {}, []
        for width in (8, 16, 32):
            stem = "ff" + str(width)
            process = read(folder / (stem + ".process.json"))
            require(process["executable"] == old["native"] == new["native"], "wrong native executable")
            verified(folder / (stem + ".json"), process["timing"])
            for p in (original, retrained):
                verified(p / str(seed) / (stem + ".order"), process["order"])
            hashes[stem] = process["order"]
            times.append(process["cpu_s"])
        cpu.append(times)
        with np.load(verified(folder / "postings.npz", second["layout"]["files"]["postings.npz"])) as t:
            require(grid.live.k8.digest(t["order"]) == first["layout"]["physical_order"], "wrong posting")
            inverse = np.empty(1_000_000, dtype=int)
            inverse[t["order"]] = np.repeat(np.arange(len(t["counts"])), t["counts"])
            occupied = t["occupied"]
        values = []
        with np.load(verified(k8 / f"{seed}.npz", ref["output"])) as bank:
            require(np.array_equal(occupied, bank["occupied"]), "address order mismatch")
            for width in (1, 8):
                for budget in (256, 1024):
                    # Sum discounted teacher weights at selected addresses, not recall@10.
                    present = [np.isin(inverse[t], row[:budget]) for t, row in zip(
                        truth, bank[f"rows_{width}"], strict=True)]
                    values.append(float(np.mean((present @ discount)[76:] / discount.sum())))
        gain.append(values)
        details.append(dict(seed=seed, order_hashes=hashes, gain=values))
    means = np.mean(gain, axis=0)
    require(np.array_equal(np.round(means, 4), [.6364, .7996, .8346, .9247]), "historical gain drift")
    return dict(gain_at_256_1024_K1_then_K8=means.tolist(), seeds=details,
                child_cpu_seconds_FF8_16_32=np.sum(cpu, axis=0).tolist())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("original", "retrained", "k8"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    controls()
    print(json.dumps(measure(args.original, args.retrained, args.k8), indent=2, allow_nan=False))
