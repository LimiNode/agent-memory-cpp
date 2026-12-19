#!/usr/bin/env python3
"""Check bounded-output admission profiles. Do not select a dispatch threshold."""

import argparse
import hashlib
import itertools
import json
from pathlib import Path
import runpy
import statistics

HERE = Path(__file__).resolve().parent
VALIDATOR = runpy.run_path(str(HERE / "validate-production-reranker-admission.py"))
GRID = {(w, n, k) for w in (2, 32) for n in (10, 100, 500, 2000) for k in (1, 10, n)}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def verify(case):
    count, returned = case["candidate_count"], case["returned"]
    require(sorted(map(tuple, case["execution_orders"])) == sorted(
        list(itertools.permutations(range(3))) * 2), "unbalanced order")
    variants = case["variants"]
    require(len(variants) == 3 and {v["algorithm"] for v in variants} == VALIDATOR["EXPECTED_VARIANTS"],
            "variant coverage")
    for v in variants:
        name = v["algorithm"]
        require(VALIDATOR["_finite_samples"](v["timing"]) and
                v["timing"]["mean_ms"] == case["mean_ms_by_variant"][name], "different timings")
        require(len(v["allocated_bytes"]) == 12 and all(type(n) is int and n >= 0
                for n in v["allocated_bytes"]), "bad allocation series")
        for flag in ("full_retrieve_path", "index_construction_included", "correctness_parity",
                     "materialization_checked", "fail_closed_controls_checked"):
            require(v[flag] is True, flag)
        stages = [("stage_profile", returned, returned), ("foreign", 1, 0)]

        if returned > 1:
            stages.append(("late_duplicate", returned, returned - 1))
        for key, validated, copied in stages:
            errors = VALIDATOR["validate_profile"](v[key], count, name,
                                                   validated=validated, copied=copied)
            require(not errors, f"{key}: {errors}")


def summarize(path, expected):
    receipt = json.loads(path.read_bytes())
    require(receipt["manifest"] == VALIDATOR["source_manifest_digest"](HERE.parents[1])
            and receipt["clean"] is True and receipt["head"] == receipt["expected"] == expected
            and VALIDATOR["_is_sha"](expected, 40), "different build sources")
    records = receipt["cases"]
    require(len(records) == len(GRID) and {
        (r["metadata_width"], r["candidate_count"], r["returned"]) for r in records
    } == GRID, "wrong window grid")
    rows = []
    for case in records:
        verify(case)
        row = {field: case[field] for field in ("metadata_width", "candidate_count", "returned")}
        controls = next(v for v in case["variants"] if v["algorithm"] == "linear_scan")
        for v in case["variants"]:
            stage = v["stage_profile"]["stages"]
            elapsed = v["timing"]["samples_ms"]
            metrics = {"median_ms": statistics.median(elapsed),
                       "wins_vs_linear": sum(left < right for left, right in zip(
                           elapsed, controls["timing"]["samples_ms"], strict=True)),
                       "allocated_bytes": statistics.mean(v["allocated_bytes"]),
                       "build_ms": stage["lookup_construction"]["timing"]["mean_ms"],
                       "check_ms": stage["validation_and_lookup"]["timing"]["mean_ms"],
                       "foreign_ms": v["foreign"]["full_retrieve_timing"]["mean_ms"]}
            if "late_duplicate" in v:
                metrics["late_duplicate_ms"] = v["late_duplicate"]["full_retrieve_timing"]["mean_ms"]
            row[v["algorithm"]] = metrics
        rows.append(row)
    return {"head": expected, "source_manifest": receipt["manifest"], "rows": rows,
            "input_sha256": hashlib.sha256(path.read_bytes()).hexdigest()}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("--expected-head", required=True)
    parsed = parser.parse_args()
    print(json.dumps(summarize(parsed.input, parsed.expected_head), allow_nan=False))
