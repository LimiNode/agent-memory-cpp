#!/usr/bin/env python3
"""Isolated pilot screen. Creates fresh copies; never mutates the source DB.

One first-page warmup and three pagination sequences are directional only, not
the owner's ten-warmup / 100-full-pagination qualification protocol. Use the
separate qualification supplement where the pilot merits further execution.
"""
import argparse
import json
import platform
import shutil
import subprocess
from pathlib import Path

from run_current_screen import invoke, sha256, write_new


def p95(values):
    return sorted(values)[int(.95 * (len(values) - 1))]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--baseline-exe", type=Path, required=True)
    parser.add_argument("--database", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--source-commit", required=True)
    parser.add_argument("--roots", type=int, required=True)
    parser.add_argument("--regime", choices=("plain", "edit8", "restore", "branches", "mixed"), required=True)
    parser.add_argument("--samples", type=int, default=10)
    parser.add_argument("--warm-repeats", type=int, default=100)
    parser.add_argument("--write-count", type=int, default=10)
    parser.add_argument("--skip-write", action="store_true")
    args = parser.parse_args()
    if args.samples < 2 or args.warm_repeats < 1 or not 1 <= args.write_count <= 128:
        parser.error("invalid sample/repeat/write counts")
    args.output.mkdir(parents=True, exist_ok=False)
    source_hash = sha256(args.database)
    write_new(args.output / "manifest.json", {
        "source_commit": args.source_commit, "database_sha256": source_hash,
        "projection_executable_sha256": sha256(args.exe), "baseline_executable_sha256": sha256(args.baseline_exe),
        "platform": platform.platform(), "roots": args.roots, "regime": args.regime,
        "samples": args.samples, "warm_repeats": args.warm_repeats,
        "first_page_warmups": 1, "full_pagination_sequences": 3,
        "formal_warm_pagination_protocol_satisfied": False,
        "fresh_process_warm_os_cache": True, "cold_os_cache": "NOT RUN", "experimental_companion_dbis": 1,
        "production_profile_adopted": False, "write_count": args.write_count, "skip_write": args.skip_write})
    invoke(args.baseline_exe, ["verify", args.database, args.roots, args.regime, 32, 1, 64, 0],
           args.output / "baseline-verification.json")
    candidates = {}
    for interval in (128, 1024, 0):
        directory = args.output / f"candidate-{interval}"
        directory.mkdir()
        database = directory / "fixture.mdbx"
        shutil.copyfile(args.database, database)
        prepare = invoke(args.exe, ["projection-prepare", database, interval], directory / "prepare.json")["result"]
        verified = invoke(args.exe, ["projection-verify", database, interval, args.roots, args.regime],
                          directory / "verification.json")["result"]
        if not verified.get("verified") or not verified.get("outside_timing"):
            raise RuntimeError("candidate not oracle-verified")
        candidates[interval] = {"directory": directory, "database": database,
                                "sha256": sha256(database), "prepare": prepare, "samples": {0: [], 1: []}}
    # Rotating order pairs strategies without building a DB/oracle in the timed process.
    baseline = []
    for sample in range(args.samples):
        order = (128, 1024, 0) if sample % 2 == 0 else (0, 1024, 128)
        baseline.append(invoke(args.baseline_exe,
            ["first", args.database, args.roots, 32, 0, 1, 1, 64, 0],
            args.output / f"baseline-fresh-{sample:02d}.json")["result"])
        for interval in order:
            candidate = candidates[interval]
            for strict in (sample % 2, 1 - sample % 2):
                result = invoke(args.exe, ["projection-query", candidate["database"], interval, strict, 1, 0],
                                candidate["directory"] / f"fresh-{sample:02d}-strict{strict}.json")["result"]
                candidate["samples"][strict].append(result)
    summary = {"percentile_estimator": "sorted[floor(p*(n-1))], zero-based",
               "formal_warm_pagination_protocol_satisfied": False,
               "cold_os_cache": "NOT RUN", "production_adoption": "HOLD", "candidates": {},
               "baseline_fresh_samples_ms": [x["open_ms"] + x["page"]["p95_ms"] for x in baseline]}
    baseline_warm = invoke(args.baseline_exe,
        ["query", args.database, args.roots, 32, 10, 3, 1, 64, 0], args.output / "baseline-pagination.json")["result"]
    summary["baseline_full_pagination"] = baseline_warm
    for interval, candidate in candidates.items():
        directory, database = candidate["directory"], candidate["database"]
        result = {"prepare": candidate["prepare"], "database_sha256": candidate["sha256"], "policies": {}}
        for strict in (1, 0):
            samples = candidate["samples"][strict]
            fresh = [x["open_ms"] + x["first_ms"] for x in samples]
            # First in-process sample is disclosed/excluded from warm distribution.
            warm = invoke(args.exe, ["projection-query", database, interval, strict, args.warm_repeats + 1, 0],
                          directory / f"warm-strict{strict}.json")["result"]
            warm_samples = warm["samples_ms"][1:]
            pagination = invoke(args.exe, ["projection-query", database, interval, strict, 3, 1],
                                directory / f"pagination-strict{strict}.json")["result"]
            memory = invoke(args.exe, ["projection-memory", database, interval, strict],
                            directory / f"memory-strict{strict}.json")["result"]
            result["policies"][str(strict)] = {
                "fresh_samples_ms": fresh, "fresh_p95_ms": p95(fresh), "fresh_max_ms": max(fresh),
                "warm_p95_ms": p95(warm_samples), "warm_p99_ms": sorted(warm_samples)[int(.99 * (len(warm_samples)-1))],
                "warm_max_ms": max(warm_samples), "work_per_first_page": samples[0],
                "pagination": pagination, "memory": memory,
                "same_integrity_contract": bool(strict), "read_gate_100ms": p95(fresh) <= 100}
        if sha256(database) != candidate["sha256"]:
            raise RuntimeError("read/verification changed the prepared candidate")
        if not args.skip_write:
            result["writes"] = {}
            # Identical prepared input in both arms. Never query the intentionally
            # stale projection after the no-publication baseline write arm.
            for publish in (0, 1):
                copy = directory / f"write-publish{publish}.mdbx"
                shutil.copyfile(database, copy)
                result["writes"][str(publish)] = invoke(args.exe,
                    ["projection-write", copy, interval, args.write_count, publish],
                    directory / f"write-publish{publish}.json")["result"]
        result["live_status"] = invoke(args.exe, ["projection-status", database, interval], directory / "status.json")["result"]
        summary["candidates"][str(interval)] = result
    if sha256(args.database) != source_hash:
        raise RuntimeError("experiment changed the source fixture")
    write_new(args.output / "summary.json", summary)
    print(json.dumps(summary, sort_keys=True))


if __name__ == "__main__":
    main()
