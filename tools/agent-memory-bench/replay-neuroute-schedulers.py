#!/usr/bin/env python3
"""Replay #217/#221/#223 with their own archived checkpoints and evaluators."""

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path

import numpy as np


HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("live", HERE / "replay-neuroute-r4-live.py")
live = importlib.util.module_from_spec(spec)
spec.loader.exec_module(live)
nonlinear = live.load("run-neuroute-nonlinear-scheduler")
task, listwise = nonlinear.task, nonlinear.listwise
verified, read, require = live.verified, live.read, live.require


def recipe(stem):
    return HERE / f"neuroute-{stem}.example.json"


def archive(root, module, stem, child, role):
    # The next experiment pinned both the results and the evidence in Git.
    ref = read(recipe(child))["activation"]
    result_sha = ref[role + "_result_sha256"]
    result = read(verified(root / "result.json", result_sha))
    evidence = read(verified(root / "evidence.json", ref[role + "_evidence_sha256"]))
    require(evidence["passed"] and evidence["result_sha256"] == result_sha, "unverified archive")
    contract = module.planner.load_contract(verified(recipe(stem), result["contract_sha256"]))
    require(result["activation"] == contract["activation"], "activation drift")
    for filename, digest in result["source_files_sha256"].items():
        verified(HERE / filename, digest)
    folder = "models" if module is nonlinear else "heads"
    learned = {}
    for entry in result[folder]:
        path = verified(root / folder / entry["file"], entry["sha256"])
        if module is nonlinear:
            _, meta = nonlinear.read_model(path)
        else:
            arrays, meta = task.read_head(path)
            key = (entry["seed"], entry["treatment"])
            if module is task:
                key = (entry["width"], *key)
            learned[key] = arrays
        require(meta == entry["metadata"], f"checkpoint metadata changed: {path.name}")
    return contract, result, learned


def calibrate(module, contract, result):
    groups = {}
    for row in result["calibration"]:
        key = (row["seed"], row["treatment"])
        if module is task:
            key = (row["width"], *key)
        groups.setdefault(key, []).append(row)
    choices = {k: task.select_calibration(rows, contract) for k, rows in groups.items()}
    if module is task:
        require([choices[k] for k in sorted(choices)] == result["selected"], "choice mismatch")
    return choices


def verify(pr, module, contract, result, datasets):
    require(len(datasets) == len(result["datasets"]) == 3, "missing scale")
    for actual, expected in zip(datasets, result["datasets"]):
        if actual != expected:
            for a, b in zip(actual["rows"], expected["rows"]):
                if a != b:
                    print(pr, actual["id"], a["seed"], a["treatment"],
                          [k for k in a if a[k] != b[k]])
                    for q, ref in zip(a["queries"], b["queries"]):
                        if q != ref:
                            print({k: (q[k], ref[k]) for k in q if q[k] != ref[k]})
                            break
                    break
            raise ValueError(f"#{pr}: {actual['id']} differs")
    decision = module.decision(datasets, contract)
    require(decision == result["decision"], "decision changed")
    payload = module.canonical(datasets)
    return {"checkpoints": len(result.get("models", result.get("heads"))),
            "datasets_sha256": hashlib.sha256(payload).hexdigest(),
            "rows": sum(len(d["rows"]) for d in datasets),
            "query_rows": sum(len(r["queries"]) for d in datasets for r in d["rows"]),
            "production_selection_licensed": decision["production_selection_licensed"]}


def run(args):
    manifest = live.frozen_width(args.width)
    base = read(args.width / "result.json")
    split = read(verified(args.split, base["activation"]["german_split_result_sha256"]))["split"]
    width = read(live.k8.WIDTH)
    args.width_materialization_root = args.width / "materialized"
    for scale in width["scales"]:
        root = args.scales / scale["id"]
        e5 = root / "e5"
        outputs = read(verified(e5 / "manifest.json", scale["e5_manifest_sha256"]))["outputs"]
        for name in ("evaluation_document_ids", "evaluation_query_ids", "evaluation_qrels"):
            verified(e5 / outputs[name]["path"], outputs[name]["sha256"])
        name = scale["id"].replace("-", "_")
        setattr(args, name + "_e5_root", e5)
        setattr(args, name + "_input_root", root / "comparison/input")
    first = "task-aware-probe-scheduler"
    second = "listwise-probe-scheduler"
    c1, r1, heads = archive(args.task, task, first, second, "task_scheduler")
    c2, r2, lists = archive(args.listwise, listwise, second, "scheduler-decomposition", "listwise")
    c3, r3, _ = archive(args.nonlinear, nonlinear, "nonlinear-scheduler",
                        "sequential-oracle-diagnostic", "nonlinear")
    entries = task.model_entries(base, c1)
    models = task.load_models(entries, args.width / "models")
    wide = [e for e in entries if e["width"] == 16]
    summary = {"numpy": np.__version__}
    for pr, module, contract, result, matrix, learned in (
            (217, task, c1, r1, entries, heads), (221, listwise, c2, r2, wide, lists)):
        choices = calibrate(module, contract, result)
        actual = module.evaluate_all(contract, width, matrix, models, manifest, split,
                                     choices, learned, args)
        summary[str(pr)] = verify(pr, module, contract, result, actual)
        print(pr, summary[str(pr)], flush=True)
    args.model_root = args.nonlinear / "models"
    selection = r3["selection"]
    selection["baseline"] = {int(k): v for k, v in selection["baseline"].items()}
    actual = nonlinear.evaluate(c3, width, c2, wide, models, manifest, split, selection, args)
    summary["223"] = verify(223, nonlinear, c3, r3, actual)
    print(223, summary["223"])
    with args.out.open("x", encoding="utf-8") as file:
        json.dump(summary, file, indent=2)
        file.write("\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("scales", "width", "split", "task", "listwise", "nonlinear", "out"):
        parser.add_argument("--" + field, type=Path, required=True)
    run(parser.parse_args())
