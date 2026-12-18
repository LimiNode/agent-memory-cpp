#!/usr/bin/env python3
"""Replay the width recipe on explicitly different DE-25k materialization bytes."""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import sys

import numpy as np

HERE = Path(__file__).resolve().parent
TRAIN = "6b08bb7ccdcf03ded8cc7f25326e7e9b56d140f42217ae217248b58baba2859b"
WIDTH = "e9f9f2f449d0087d1b8cd1245a5442b6a6823f18cdede2318ca68d5e9add5a10"
BASE = "34720383b0da7013a5bbb0c8d72cffa38d6f9d5a891b37ead5e4e4b768a4b351"
CORPUS = "d4f67ebe91faa159eaaeb7884281ad0d0057c27cdb67c4007f260c6442636007"
SEEDS = (2026082701, 2026082702, 2026082703)
sys.dont_write_bytecode = True


def checked(value, name):
    if not value:
        raise ValueError(f"{name} mismatch")


def recipe():
    spec = importlib.util.spec_from_file_location(
        "width_recipe", HERE / "run-neuroute-width-scale-budget.py")
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


def load_training(r, args):
    data = r.trainer.alignment.german.quality.load_root(args.small)
    checked(data["manifest_sha256"] == BASE, "reconstruction input")
    for key in ("documents", "queries"):
        data[key] = np.array(data[key], dtype=np.float32, copy=True)
    split_cfg = json.loads((HERE / "neuroute-dynamic-false-positive-v3.example.json")
                           .read_text(encoding="utf-8"))
    split = r.trainer.alignment.german.partitions(data["query_ids"], split_cfg)
    indices = {v: i for i, v in enumerate(data["query_ids"])}
    train = np.array([indices[q] for q in split["training_query_ids"]], dtype=np.int32)
    held = set(range(305)) - set(train)
    ids = [json.loads(line)["id"] for line in
           (args.large / "evaluation-query-ids.jsonl").read_text(encoding="utf-8").splitlines()]
    checked(ids == data["query_ids"], "query lineage")
    for seed in SEEDS:
        path = args.reference / f"semantic-anchor-replay-seed-{seed}.manifest.json"
        positions = json.loads(path.read_text(encoding="utf-8"))["query_indices"]
        checked(len(positions) == len(held) and set(positions) == held, "held positions")
    return data, train


def assignment(r, vectors, arrays, out, seed, width, ref):
    raw = r.scale.infer_batched(vectors, arrays)
    median = np.median(raw, axis=0).astype(np.float32)
    ids = r.addresses_from_logits(raw - median)
    checked(ids.shape == (1_000_000,) and int(ids.max()) < 2**width, "address")
    occupied, dense, counts = np.unique(ids, return_inverse=True, return_counts=True)
    path = out.with_suffix(".u32le")
    ids.astype("<u4").tofile(path)
    median.astype("<f4").tofile(out.with_suffix(".thresholds.f32"))
    row = dict(model=out.name, width=width, seed=seed, assigned_sha256=r.sha256(path),
               threshold_sha256=r.sha256(out.with_suffix(".thresholds.f32")),
               occupied=len(occupied), p99=int(np.percentile(counts, 99)), max=int(max(counts)))
    if width == 16:
        with np.load(ref / f"semantic-anchor-replay-seed-{seed}.npz", allow_pickle=False) as archive:
            starts = archive["centroid_offsets"]
            representatives = archive["centroid_documents"]
        sizes = np.diff(starts)
        checked(int(starts[-1]) == len(representatives) and np.all(sizes > 0),
                "reference boundaries")
        mapped = dense.reshape(-1)[representatives]
        owners = np.repeat(np.arange(len(sizes)), sizes.astype(np.int64))
        intact = np.logical_and.reduceat(
            mapped == mapped[starts[:-1].astype(np.int64)][owners],
            starts[:-1].astype(np.int64))
        row.update(reference_occupied=len(sizes), reference_rows=len(mapped),
                   same_ordinal=int((mapped == owners).sum()),
                   intact_multi=int(np.count_nonzero(intact & (sizes > 1))),
                   multi=int(np.count_nonzero(sizes > 1)))
    print(json.dumps(row), flush=True)
    return row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("small", "large", "reference", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--alternate", type=Path)
    parser.add_argument("--inspect-only", action="store_true")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    r = recipe()
    data, train = load_training(r, args)
    path = args.large / "evaluation-document-vectors.f32"
    checked(r.sha256(path) == CORPUS, "DE-1M FP32")
    vectors = np.memmap(path, dtype="<f4", mode="r").reshape(-1, 384)
    trainer = r.trainer
    train_path = HERE / "neuroute-training-sanity.example.json"
    width_path = HERE / "neuroute-width-scale-budget.example.json"
    checked(r.sha256(train_path) == TRAIN and r.sha256(width_path) == WIDTH, "recipe")
    config = json.loads(train_path.read_text(encoding="utf-8"))
    treatment = next(t for t in config["treatments"] if t["id"] == "raw_euclidean_mined_pairs")
    results = []
    if args.alternate:
        for family in ("matched_25k", "expanded_100k"):
            for seed in SEEDS:
                model = args.alternate / f"model-{family}-16bit-{seed}.npz"
                arrays, _ = trainer.read_model(model)
                row = assignment(r, vectors, arrays, args.output / model.stem, seed, 16, args.reference)
                results.append(dict(row, model_sha256=r.sha256(model)))
    if not args.inspect_only:
        import torch
        docs = data["documents"]
        nearest = trainer.alignment.german.v2.nearest
        neighbors = None
        for width in (16, 14, 12, 18):
            config["encoder"]["bits"] = width
            for seed in SEEDS:
                dst = args.output / f"rebuilt-{width}-{seed}.npz"
                identity = dict(family="reconstructed-width-v1", corpus=BASE, width=width,
                                seed=seed, training=TRAIN, width_contract=WIDTH,
                                source=r.source_hashes(), torch=str(torch.__version__),
                                numpy=np.__version__, positions=train.tolist())
                if dst.exists():
                    arrays, metadata = trainer.read_model(dst)
                    checked(metadata["identity"] == identity, "cached model identity")
                else:
                    if neighbors is None:
                        neighbors = (*nearest(docs, docs, 16, np.arange(len(docs), dtype=np.int32)),
                                     *nearest(data["queries"], docs, 10))
                    print("train", width, seed, flush=True)
                    arrays, stats = trainer.train_model(data, train, *neighbors, treatment, seed, config)
                    trainer.save_model(dst, arrays, {"identity": identity, "stats": stats})
                row = assignment(r, vectors, arrays, dst, seed, width, args.reference)
                results.append(dict(row, model_sha256=r.sha256(dst)))
    receipt = {"schema": "reconstructed-width-v1", "de25k": BASE, "de1m": CORPUS,
               "training_positions": train.tolist(), "results": results}
    (args.output / "assignments.json").write_text(json.dumps(receipt, sort_keys=True, indent=2)
                                                 + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
