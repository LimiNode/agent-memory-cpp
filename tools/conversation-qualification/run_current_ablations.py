#!/usr/bin/env python3
"""Alternate frozen executables on one independently verified immutable fixture."""
import argparse
import json
import os
import platform
import re
import statistics
from pathlib import Path

from run_current_screen import invoke, sha256, write_new


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--candidate", action="append", required=True, help="LABEL,EXACT_COMMIT,EXECUTABLE")
    parser.add_argument("--database", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--host-note", required=True, help="compiler/flags, dependency pins and named host")
    parser.add_argument("--samples", type=int, default=10)
    parser.add_argument("--roots", type=int, default=2048)
    parser.add_argument("--regime", choices=("plain", "edit8", "edit64", "restore", "branches", "mixed"), default="edit8")
    parser.add_argument("--page", type=int, default=32)
    args = parser.parse_args()
    if os.environ.get("AGENT_MEMORY_PROFILE_CURRENT") == "1":
        parser.error("diagnostic clocks cannot be used for ablation latency")
    if args.samples < 10 or args.roots < 1 or not 1 <= args.page <= 65536:
        parser.error("at least ten samples, positive roots and bounded page required")
    candidates = []
    for specification in args.candidate:
        label, commit, executable = specification.split(",", 2)
        if not re.fullmatch(r"[a-z0-9-]+", label) or not re.fullmatch(r"[0-9a-f]{40}", commit):
            parser.error("strict label and exact source SHA required")
        if label in [x["label"] for x in candidates]:
            parser.error("duplicate candidate label")
        executable = Path(executable).resolve()
        candidates.append({"label": label, "source_commit": commit, "executable": str(executable),
                           "executable_sha256": sha256(executable)})
    args.output.mkdir(parents=True, exist_ok=False)
    database_hash = sha256(args.database)
    manifest = {"candidates": candidates, "database": str(args.database.resolve()), "database_sha256": database_hash,
                "host": platform.node(), "platform": platform.platform(), "host_note": args.host_note,
                "samples": args.samples, "roots": args.roots, "regime": args.regime, "page": args.page,
                "extended": True, "cache_mib": 64, "frontier": 0, "cold_os_cache": "NOT RUN",
                "schedule": "rotate candidate order each sample; one fresh process per candidate"}
    write_new(args.output / "manifest.json", manifest)
    for candidate in candidates:
        verification = invoke(Path(candidate["executable"]),
                              ["verify", args.database, args.roots, args.regime, args.page, 1, 64, 0],
                              args.output / f"{candidate['label']}-oracle.json")["result"]
        if not verification.get("verified") or not verification.get("outside_timing"):
            raise RuntimeError("outside-timer oracle required for each executable")
    if sha256(args.database) != database_hash:
        raise RuntimeError("verification mutated the fixture")
    samples = {candidate["label"]: [] for candidate in candidates}
    for index in range(args.samples):
        shift = index % len(candidates)
        for candidate in candidates[shift:] + candidates[:shift]:
            result = invoke(Path(candidate["executable"]),
                            ["first", args.database, args.roots, args.page, 0, 1, 1, 64, 0],
                            args.output / f"sample-{index:02d}-{candidate['label']}.json")["result"]
            if result.get("diagnostic_phase_clock_reads", 0):
                raise RuntimeError("diagnostic clocks found in latency sample")
            samples[candidate["label"]].append(result)
    if sha256(args.database) != database_hash:
        raise RuntimeError("timing mutated the fixture")
    summary = {"database_sha256": database_hash, "percentile_estimator": "sorted[floor(p*(n-1))], zero-based",
               "cold_os_cache": "NOT RUN", "candidates": {}}
    for label, results in samples.items():
        times = [result["open_ms"] + result["page"]["p95_ms"] for result in results]
        entry = {"fresh_samples_ms": times, "p95_ms": sorted(times)[int(.95 * (len(times) - 1))],
                 "median_ms": statistics.median(times), "max_ms": max(times)}
        for name in ("physical_rows", "raw_bytes", "complete_decodes", "decoded_bytes", "allocations",
                     "cumulative_requested_bytes", "cached_live_bytes", "peak_logical_live_bytes", "peak_rss_bytes"):
            values = [result[name] for result in results]
            entry[name] = {"min": min(values), "median": statistics.median(values), "max": max(values)}
        summary["candidates"][label] = entry
    write_new(args.output / "summary.json", summary)
    print(json.dumps(summary, sort_keys=True))


if __name__ == "__main__":
    main()
