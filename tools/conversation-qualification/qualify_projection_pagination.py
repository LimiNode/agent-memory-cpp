#!/usr/bin/env python3
"""Ten warmups / 100 full paginations against the accepted bounded-cache baseline.

This supplement does not adopt projection integrity or qualify unrun regimes.
The earlier short three-sequence screen remains directional evidence only.
"""
import argparse
import json
from pathlib import Path

from run_current_screen import invoke, sha256, write_new


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--baseline-exe", type=Path, required=True)
    parser.add_argument("--screen", type=Path, required=True)
    parser.add_argument("--database", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--source-commit", required=True)
    args = parser.parse_args()
    manifest = json.loads((args.screen / "manifest.json").read_text(encoding="utf-8"))
    completed = json.loads((args.screen / "summary.json").read_text(encoding="utf-8"))
    if (manifest["database_sha256"] != sha256(args.database) or manifest["roots"] != 2048 or
            manifest["regime"] != "edit8" or manifest["projection_executable_sha256"] != sha256(args.exe)):
        parser.error("requires the completed, identical 2048/edit8 screen")
    args.output.mkdir(parents=True, exist_ok=False)
    summary = {"warmups": 10, "timed_sequences": 100, "page": 32, "source_commit": args.source_commit,
               "runtime_source_commit": manifest["source_commit"],
               "percentile_estimator": "sorted[floor(p*(n-1))], zero-based", "projection_policy_adopted": False,
               "candidates": {}, "cold_os_cache": "NOT RUN"}
    baseline = invoke(args.baseline_exe, ["query", args.database, 2048, 32, 10, 100, 1, 64, 0],
                      args.output / "baseline.json")["result"]
    summary["baseline_sequence"] = baseline["sequence"]
    # Full strict reads and retention-heavy C128 already fail hard gates. Do
    # not reinterpret their three pilot sequences as the 100-sequence protocol.
    # Qualify the compact per-root alternative, whose paging work is actually bounded.
    for interval in (0,):
        database = args.screen / f"candidate-{interval}" / "fixture.mdbx"
        expected_hash = completed["candidates"][str(interval)]["database_sha256"]
        verification = json.loads((database.parent / "verification.json").read_text(encoding="utf-8"))["result"]
        if sha256(database) != expected_hash or not verification["verified"] or not verification["outside_timing"]:
            raise RuntimeError("candidate is not bound to prior oracle verification")
        result = invoke(args.exe, ["projection-query", database, interval, 0, 110, 1],
                        args.output / f"candidate-{interval}.json")["result"]
        samples = result["samples_ms"][10:]
        ordered = sorted(samples)
        p95 = ordered[int(.95 * (len(ordered) - 1))]
        summary["candidates"][str(interval)] = {
            "samples_ms": samples, "p95_ms": p95, "p99_ms": ordered[int(.99 * (len(ordered) - 1))],
            "max_ms": max(samples), "speedup_vs_cached_fold": baseline["sequence"]["p95_ms"] / p95,
            "same_integrity_contract": False, "database_sha256": expected_hash}
        if sha256(database) != expected_hash:
            raise RuntimeError("pagination changed candidate database")
    write_new(args.output / "summary.json", summary)
    print(json.dumps(summary, sort_keys=True))


if __name__ == "__main__":
    main()
