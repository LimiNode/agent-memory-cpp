#!/usr/bin/env python3
"""Separate Windows resident-memory evidence; never reuse these runs as latency evidence."""

import argparse
import json
import platform
from pathlib import Path

from run_current_screen import invoke, sha256, write_new


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--database", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--source-commit", required=True)
    parser.add_argument("--roots", type=int, required=True)
    parser.add_argument("--page", type=int, default=32)
    parser.add_argument("--cache-mib", type=int, default=64)
    parser.add_argument("--warm-sequences", type=int, default=3)
    parser.add_argument("--processes", type=int, default=10)
    args = parser.parse_args()
    if args.processes < 1:
        parser.error("processes must be positive")
    args.output.mkdir(parents=True, exist_ok=False)
    database_before = sha256(args.database)
    source_dir = Path(__file__).parent
    manifest = {
        "settings": {key: str(value) if isinstance(value, Path) else value for key, value in vars(args).items()},
        "source_commit": args.source_commit, "platform": platform.platform(),
        "executable_sha256": sha256(args.exe), "database_sha256": database_before,
        "screen_source_sha256": sha256(source_dir.parent / "agent-memory-bench/conversation_durable_current_screen.cpp"),
        "probe_source_sha256": sha256(source_dir / "windows_working_set_probe.hpp"),
        "cold_cache": "NOT RUN", "latency_evidence": False,
        "threshold_bytes": 64 * 1024 * 1024,
        "method": "Resident page-list samples exclude only actual exact-file mapped resident pages and the pre-query non-database baseline",
        "limitation": "Sampled observed peaks cannot prove absence of a shorter unsampled peak",
    }
    write_new(args.output / "manifest-before-measurement.json", manifest)
    results = []
    for index in range(args.processes):
        receipt = invoke(args.exe, ["memory", args.database, args.roots, args.page,
                                   args.warm_sequences, args.cache_mib], args.output / f"memory-{index:02d}.json")
        results.append(receipt["result"])
    summary = {"fresh_process_samples": len(results), "source_commit": args.source_commit,
               "cold_cache": "NOT RUN", "latency_evidence": False,
               "database_sha256_unchanged": sha256(args.database) == database_before,
               "all_cold_folds_observed_within_64_mib": all(item["cold_fold"]["observed_incremental_within_64_mib"] for item in results),
               "all_warm_caches_observed_within_64_mib": all(item["warm_cache"]["observed_incremental_within_64_mib"] for item in results),
               "max_cold_incremental_non_database_bytes": max(item["cold_fold"]["observed_incremental_non_database_bytes"] for item in results),
               "max_warm_incremental_non_database_bytes": max(item["warm_cache"]["observed_incremental_non_database_bytes"] for item in results),
               "max_sample_gap_nanoseconds": max(item[phase]["max_sample_gap_nanoseconds"] for item in results for phase in ("cold_fold", "warm_cache")),
               "sampling_is_not_unsampled_peak_proof": True}
    write_new(args.output / "summary.json", summary)
    print(json.dumps(summary, sort_keys=True))


if __name__ == "__main__":
    main()
