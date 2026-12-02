#!/usr/bin/env python3
"""Paired lower-work diagnostics, never an alternative serving-gate result."""
import argparse
import json
import platform
import statistics
from pathlib import Path

from run_current_screen import invoke, sha256, write_new


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--database", type=Path, required=True)
    parser.add_argument("--verification", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--source-commit", required=True)
    parser.add_argument("--samples", type=int, default=10)
    args = parser.parse_args()
    if args.samples < 2:
        parser.error("at least two paired samples required")
    database_hash = sha256(args.database)
    verification = json.loads(args.verification.read_text(encoding="utf-8"))["result"]
    binding = json.loads((args.verification.parent / "database-before-timing.json").read_text(encoding="utf-8"))
    if (binding["sha256"] != database_hash or not verification.get("verified") or
            not verification.get("outside_timing") or verification.get("roots") != 2048 or
            verification.get("regime") != "edit8" or verification.get("page_size") != 32 or
            not verification.get("extended") or verification.get("requested_frontier") != 0):
        parser.error("requires hash-bound, verified frozen 2048/edit8/page32/latest fixture")
    args.output.mkdir(parents=True, exist_ok=False)
    write_new(args.output / "manifest.json", {
        "source_commit": args.source_commit, "executable_sha256": sha256(args.exe),
        "database_sha256": database_hash, "verification_sha256": sha256(args.verification),
        "platform": platform.platform(), "samples": args.samples, "cold_os_cache": "NOT RUN",
        "diagnostic_only": True, "conformant_serving_claim": False,
        "cache_mib": 0, "page": 32, "modes": ["full", "physical", "decode"]})
    groups = {(mode, clock): [] for mode in ("full", "physical", "decode") for clock in (0, 1)}
    for index in range(args.samples):
        modes = ("full", "physical", "decode") if index % 2 == 0 else ("decode", "physical", "full")
        for mode in modes:
            for clock in (index % 2, 1 - index % 2):
                result = invoke(args.exe, [args.database, 0, clock, 32, 0, mode],
                                args.output / f"sample-{index:02d}-{mode}-clock{clock}.json")["result"]
                if (result["diagnostic"] != mode or result["profile_enabled"] != clock or
                        result["messages"] != (32 if mode == "full" else 0) or
                        result["frame_decodes"] != (0 if mode == "physical" else 18432) or
                        result["physical_rows"] != 36866 or result["generation"] != 18433):
                    raise RuntimeError("diagnostic mode/fixture/work mismatch")
                groups[mode, clock].append(result)
    if sha256(args.database) != database_hash:
        raise RuntimeError("diagnostic changed the frozen database")
    def p95(values):
        return sorted(values)[int(.95 * (len(values) - 1))]
    summary = {"diagnostic_only": True, "cold_os_cache": "NOT RUN",
               "percentile_estimator": "sorted[floor(p*(n-1))], zero-based",
               "actual_os_mdbx_page_metrics": "NOT RUN", "modes": {}}
    for mode in ("full", "physical", "decode"):
        off, on = groups[mode, 0], groups[mode, 1]
        fresh = [x["open_ms"] + x["read_ms"] for x in off]
        summary["modes"][mode] = {
            "unprofiled_fresh_samples_ms": fresh, "fresh_p95_ms": p95(fresh), "fresh_max_ms": max(fresh),
            "unprofiled_read_median_ms": statistics.median(x["read_ms"] for x in off),
            "profiled_read_median_ms": statistics.median(x["read_ms"] for x in on),
            "phase_median_ms": {key: statistics.median(x["phase_ns"][key] / 1e6 for x in on)
                                for key in on[0]["phase_ns"]},
            "work": {key: on[0][key] for key in ("physical_rows", "raw_bytes", "frame_decodes", "digest_calls",
                     "digest_bytes", "cursor_set_range", "cursor_prev", "cursor_last", "discarded_seek_results")}}
    write_new(args.output / "summary.json", summary)
    print(json.dumps(summary, sort_keys=True))


if __name__ == "__main__":
    main()
