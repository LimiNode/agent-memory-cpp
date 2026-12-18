"""Reprice the two new assignment families with the original #407 executable."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from r4_matched_k1 import FAMILIES
from r4_matched_sweep import SEEDS, TARGETS, controls, evaluate, layout, rank, require, sha
from r4_screen_build import load

old = load("audit-r4-historical-recovery")


def coarse(means):
    scales = np.max(np.abs(means), axis=0).astype("<f4") / np.float32(127)
    scales[scales == 0] = 1
    tiled = np.zeros(((len(means)+31)//32 * 32, 384), dtype="i1")
    tiled[:len(means)] = np.rint(means / scales).clip(-127, 127)
    return tiled.reshape(-1, 32, 384).transpose(0, 2, 1), scales


def qualify(args):
    legacy = args.raw / "legacy"
    root = legacy / "r4-k1-native-coarse-raw"
    identity = old.load(old.NOTES / "2026-09-15-r4-k1-seed-pareto.receipt.json")
    original = old.load(old.check(legacy / "r4-k1-aosoa-cascade-raw/cascade-corrected.receipt.json",
                                  identity["native_receipt_sha256"]))
    replay = old.load(args.replay / "receipt.json")["replayed_address_stage"]
    require(replay["binary"] == sha(args.binary), "wrong executable")
    for seed, source, expected in zip(SEEDS, old.load(root / "coarse-manifest.json")["seeds"],
                                      original["native_outputs"], strict=True):
        require(seed == source["seed"] == expected["seed"], "wrong seed")
        old.check(args.replay / str(seed) / "order.bin", expected["order_sha256"])
        path = old.check(root / source["file"], source["sha256"])
        tiles, scales = coarse(np.fromfile(path, "<f4").reshape(source["rows"], 384))
        require(hashlib.sha256(tiles.tobytes()).hexdigest() == expected["coarse_sha256"] and
                hashlib.sha256(scales.tobytes()).hexdigest() == expected["scale_sha256"],
                "INT8 layout does not reproduce original bytes")
    return replay


def materialize(args, row, documents, target):
    target.mkdir()
    counts = np.minimum(row["counts"], 32)
    positions = np.arange(len(documents)) - np.repeat(row["starts"], row["counts"])
    reps = row["order"][positions < 32]
    require(len(reps) == counts.sum(), "wrong FF prefix")
    (np.cumsum(counts)-counts).astype("<u4").tofile(target/"offsets")
    counts.astype("u1").tofile(target/"counts")
    with (target/"ff32").open("xb") as file:
        for i in range(0, len(reps), 8192):
            old.int8_rows(documents[reps[i:i+8192]]).tofile(file)
    tiles, scales = coarse(row["mean"])
    tiles.tofile(target/"coarse")
    scales.tofile(target/"scales")
    path = old.native_order(args.binary.resolve(), target, target/"coarse", target/"scales",
                            len(counts), args.raw/"legacy/fidelity-heavy-batch-v1/inputs/queries.f32")
    data = old.validate_orders(path, len(counts))
    print(target.name, sha(path), flush=True)
    return data, dict(layout=row["meta"]["sha256"], files={
        k: sha(target/k) for k in ("ff32", "offsets", "counts", "coarse", "scales", "order.bin")})

def compare(args, family, data):
    documents, queries, teacher, positives = data
    rows = [layout(args.work, family, 16, seed) for seed in SEEDS]
    orders, hashes = zip(*(materialize(args, row, documents, args.out/f"{family}-{seed}")
                           for seed, row in zip(SEEDS, rows, strict=True)), strict=True)
    coarse_fp = [queries @ np.ascontiguousarray(row["mean"].T) for row in rows]
    frozen = args.work/f"{family}-16-fp32.npz"
    proof = old.load(frozen.with_suffix(".json"))
    require(sha(frozen) == proof["sha256"] and proof["inputs"] == [x["layout"] for x in hashes],
            "FP32 baseline identity")
    fields = ("coarse", "refine", "visits", "unique", "clipped", "hits")
    summary = {}
    with np.load(frozen) as archive:
        reference = dict(archive)
        for i in range(0, len(queries), 16):
            for j, scores in enumerate(queries[i:i+16] @ documents.T):
                q = i+j
                truth = teacher[q]
                start = 0
                for depth in old.DEPTHS:
                    streams = []
                    for row, order in zip(rows, orders, strict=True):
                        sl = order[q, start:start+depth]
                        choices = sl["row"]
                        cost = int(np.minimum(32, row["counts"][choices]).sum())
                        streams.append((choices, sl["score"], cost, np.isin(row["inverse"][truth], choices)))
                    start += depth
                    full = [rank(row, c[q], scores, depth, truth)
                            for row, c in zip(rows, coarse_fp, strict=True)]
                    def run(selected):
                        return evaluate(rows, selected, truth, positives[q], depth, q)

                    for (m, ids), (baseline, previous) in zip(run(streams), run(full), strict=True):
                        target = m["target"]
                        ix = ((reference["q"] == q) & (reference["depth"] == depth) &
                              (reference["streams"] == 3) & (reference["target"] == target))
                        require(ix.sum() == 1 and all(reference[k][ix][0] == baseline[k] for k in fields),
                                "wrong FP32 replay")
                        if depth == 8192 and target == 5000:
                            require(np.array_equal(previous, reference[f"q{q}"]), "FP32 window drift")
                        require(m["reached"] and baseline["reached"], "insufficient candidates")
                        a, b = np.isin(truth, ids), np.isin(truth, previous)
                        entry = [m[k] for k in fields] + [int((b & ~a).sum()), int((a & ~b).sum()),
                            int(np.isin(ids[:target], previous[:target]).sum()), baseline["hits"]]
                        summary.setdefault(f"{depth}-{target}", []).append(entry)
    require(len(summary) == len(TARGETS)*len(old.DEPTHS) and
            all(len(values) == len(queries) for values in summary.values()), "missing samples")
    return dict(orders=hashes, fp=proof["sha256"],
                columns=(*fields, "lost", "gained", "prefix_common", "fp_hits"),
                totals={key: np.sum(values, axis=0).tolist() for key, values in summary.items()})


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for key in ("raw", "work", "replay", "binary", "out"):
        cli.add_argument(key, type=Path)
    opt = cli.parse_args()
    with threadpool_limits(4):
        approved = qualify(opt)
        base = controls(opt.raw)
        opt.out.mkdir()
        result = {family: compare(opt, family, base) for family in FAMILIES}
        with (opt.out/"comparison.json").open("x", encoding="utf-8") as file:
            json.dump(dict(runner=sha(Path(__file__)), replay=approved, comparison=result),
                      file, indent=2, allow_nan=False)
