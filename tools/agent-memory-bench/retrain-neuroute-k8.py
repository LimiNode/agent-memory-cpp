#!/usr/bin/env python3
"""Replay the width-16 branch of #203. No original checkpoint is assumed."""

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import platform

import numpy as np


HERE = Path(__file__).resolve().parent
WIDTH = HERE / "neuroute-width-scale-budget.example.json"
TRAINING = HERE / "neuroute-training-sanity.example.json"
SPLIT = HERE / "neuroute-dynamic-false-positive-v3.example.json"
TRAIN_IDS = "cc9d542f43da93751e3054d8c14162aef605ebe9dcdb536cc16726e1bf1b76c5"
CONFIG_IDS = "9b8cfca99a0174abf9f4da0ec656090e49cce421522be1fcbf5985008353f65e"
E5_MANIFEST = {
    "de-25k": "34720383b0da7013a5bbb0c8d72cffa38d6f9d5a891b37ead5e4e4b768a4b351",
    "de-1m": "b89bd21966532fd3e220dd9fb2ee279ecf1ec36e9ca8f6bc3e32d0e6652d705a",
}


def load(name):
    spec = importlib.util.spec_from_file_location(name, HERE / (name + ".py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


width = load("run-neuroute-width-scale-budget")
trainer = width.trainer
scale = width.scale
require = width.require


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


def digest(values):
    return hashlib.sha256(np.ascontiguousarray(values).tobytes()).hexdigest()


def partitions(ids):
    split = trainer.alignment.german.partitions(ids.tolist(), read(SPLIT))
    train, config, internal = (split[key] for key in (
        "training_query_ids", "configuration_selection_query_ids", "internal_evaluation_query_ids"))
    require(scale.hash_ids(train) == TRAIN_IDS and scale.hash_ids(config) == CONFIG_IDS,
            "training/configuration ID sequence differs from #217")
    require(len(set(train + config + internal)) == len(ids) == 305, "overlapping partitions")
    positions = {value: i for i, value in enumerate(ids)}
    return {key: [positions[q] for q in values] for key, values in split.items()}


def dataset(root, name):
    contract = next(c for c in read(WIDTH)["scales"] if c["id"] == name)
    e5 = root / name / "e5"
    require(width.sha256(e5 / "manifest.json") == E5_MANIFEST[name], "foreign E5 manifest")
    data = scale.load_scale(contract, e5, root / name / "comparison/input")
    outputs = read(e5 / "manifest.json")["outputs"]
    for role in ("query_ids", "document_ids", "qrels"):
        evidence = outputs["evaluation_" + role]
        require(width.sha256(e5 / evidence["path"]) == evidence["sha256"],
                f"evaluation {role} mismatch")
    for role in ("query_vectors", "document_vectors"):
        require(data[role + "_sha256"] == outputs["evaluation_" + role]["sha256"],
                f"{role} source mismatch")
    return data


def scale_control(root, positions, contract, recipe, models, reference):
    """Refit with the transfer embeddings instead of the original training bytes."""
    data = dataset(root, "de-25k")
    require(partitions(data["query_ids"]) == positions, "different query split")
    require(len(models) == 1, "negative control needs one seed")
    seed = models[0]["seed"]
    contract["encoder"]["bits"] = 16
    treatment = next(t for t in contract["treatments"] if t["id"] == recipe["training"]["treatment"])
    nearest = trainer.alignment.german.v2.nearest
    docs = data["documents"]
    arrays, trace = trainer.train_model(
        data, np.asarray(positions["training_query_ids"], dtype=np.int32),
        *nearest(docs, docs, 16, np.arange(len(docs), dtype=np.int32)),
        *nearest(data["queries"], docs, 10), treatment, seed, contract)
    params = {name: digest(value) for name, value in arrays.items()}
    require(params != models[0]["parameters"], "negative fit unexpectedly identical")
    report = {"scope": "wrong-input sensitivity only", "seed": seed,
              "parameters": params, "training": trace}
    for size in ("de-25k", "de-1m"):
        frame = data if size == "de-25k" else dataset(root, size)
        def addresses(weights):
            logits = scale.infer_batched(frame["documents"], weights)
            return width.addresses_from_logits(logits - np.median(logits, axis=0))
        left = addresses(reference)
        right = addresses(arrays)
        report[size] = {"reference": digest(left), "alternative": digest(right),
                        "different": int(np.count_nonzero(left != right))}
    return report


def train(args):
    recipe = read(WIDTH)
    contract = read(TRAINING)
    expected = recipe["activation"]
    split_file = args.v3 / "v3-result/result.json"
    for path, key in [(TRAINING, "training_contract_sha256"),
                      (args.training_result, "training_result_sha256"),
                      (split_file, "german_split_result_sha256")]:
        require(width.sha256(path) == expected[key], f"wrong {key}")
    require(len(set(args.seeds)) == len(args.seeds), "duplicate seed")
    require(not args.control_scale or args.check_existing, "use --check-existing for control")
    if args.check_existing:
        require(args.out.is_dir(), "missing directory for existing models")
    else:
        args.out.mkdir(parents=True, exist_ok=False)
    recipe["training"].update(widths=[16], seeds=args.seeds)
    # The V3 E5 bytes and the scale-transfer E5 bytes for the same document
    # IDs differ. Let the original loader enforce its manifest before fitting.
    fit = argparse.Namespace(de_training_e5_root=args.v3 / "e5",
                             de_training_input_root=args.v3 / "input",
                             de_training_result_root=split_file.parent,
                             contract=WIDTH, training_contract=TRAINING,
                             training_result=args.training_result, model_root=args.out,
                             allow_training=not args.check_existing)
    split = read(split_file)["split"]
    ids = scale.read_ids(fit.de_training_e5_root / "evaluation-query-ids.jsonl")
    positions = partitions(ids)
    require(all(ids[positions[key]].tolist() == values for key, values in split.items()),
            "training split mismatch")
    entries = width.train_models(recipe, contract, split, fit)
    report = {"schema": 1, "scope": "width_16", "existing_models": args.check_existing,
              "python": platform.python_version(), "numpy": np.__version__,
              "source": width.sha256(Path(__file__)), "sources": width.source_hashes(),
              "split": positions, "recipe": recipe["training"], "training": contract,
              "v3": read(SPLIT)["dataset"], "models": entries}
    for model in entries:
        arrays, metadata = trainer.read_model(args.out / model["file"])
        model["training"] = metadata["training"]
        model["parameters"] = {name: digest(v) for name, v in arrays.items()}
    if args.check_existing:
        if args.control_scale:
            report["control"] = scale_control(args.control_scale, positions, read(TRAINING),
                                               recipe, entries, arrays)
        print(width.canonical(report).decode("utf-8"))
    else:
        (args.out / "retrained.json").write_bytes(width.canonical(report))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--v3", type=Path, required=True, help="frozen German v3 de-25k folder")
    parser.add_argument("--training-result", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--check-existing", action="store_true",
                        help="read-only check of the specified models and inputs, no fitting")
    allowed = read(WIDTH)["training"]["seeds"]
    parser.add_argument("--control-scale", type=Path,
                        help="negative refit with transfer E5 bytes; no model is saved")
    parser.add_argument("--seeds", nargs="+", type=int, choices=allowed, default=allowed)
    parsed = parser.parse_args()
    if parsed.control_scale and (not parsed.check_existing or len(parsed.seeds) != 1):
        parser.error("--control-scale needs --check-existing and a single --seeds value")
    train(parsed)
