#!/usr/bin/env python3
"""Collect paired fresh-process phase diagnostics, separate from the serving gate."""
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
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--source-commit", required=True)
    parser.add_argument("--verification", type=Path, required=True,
                        help="separate oracle-verification receipt; retained with its database hash")
    parser.add_argument("--samples", type=int, default=10)
    parser.add_argument("--page", type=int, default=32)
    parser.add_argument("--cache-mib", type=int, default=64)
    parser.add_argument("--diagnostic", choices=("full", "physical", "decode"), default="full")
    args = parser.parse_args()
    if args.samples < 2 or not 0 <= args.cache_mib <= 64 or not 1 <= args.page <= 65536:
        parser.error("invalid sample count, cache or page")
    verification = json.loads(args.verification.read_text(encoding="utf-8"))
    verified = verification["result"]
    database_hash = sha256(args.database)
    binding = json.loads((args.verification.parent / "database-before-timing.json").read_text(encoding="utf-8"))
    if (not verified.get("verified") or not verified.get("outside_timing") or
            not verified.get("extended") or
            verified.get("page_size") != args.page or verified.get("cache_capacity_bytes") != args.cache_mib * 1024**2 or
            verified.get("requested_frontier") != 0 or binding["sha256"] != database_hash):
        parser.error("verification must match the immutable database and latest/page/cache settings")
    args.output.mkdir(parents=True, exist_ok=False)
    write_new(args.output / "manifest-before-timing.json", {
        "source_commit": args.source_commit, "executable_sha256": sha256(args.exe),
        "database_sha256": database_hash, "verification_sha256": sha256(args.verification),
        "verification_path": str(args.verification), "platform": platform.platform(),
        "samples": args.samples, "page": args.page, "cache_mib": args.cache_mib,
        "diagnostic": args.diagnostic,
        "cold_os_cache": "NOT RUN", "profile_is_not_serving_gate_timing": True})
    samples = {0: [], 1: []}
    for index in range(args.samples):
        # Alternate order to limit systematic order/thermal bias; each is a new process.
        for enabled in (index % 2, 1 - index % 2):
            receipt = invoke(args.exe, [args.database, args.cache_mib, enabled, args.page, 0, args.diagnostic],
                             args.output / f"sample-{index:02d}-profile-{enabled}.json")
            samples[enabled].append(receipt["result"])
    reference = samples[0][0]
    for group in samples.values():
        for result in group:
            for name in ("messages", "generation", "physical_rows", "frame_decodes", "raw_bytes"):
                if result[name] != reference[name]:
                    raise RuntimeError(f"diagnostic work-count drift: {name}")
            if result.get("diagnostic") != args.diagnostic:
                raise RuntimeError("diagnostic mode mismatch")
            if args.diagnostic != "full" and result["messages"] != 0:
                raise RuntimeError("lower-work diagnostic unexpectedly constructed output")
    def total(result):
        return result["open_ms"] + result["read_ms"]
    def p95(values):
        return sorted(values)[int(.95 * (len(values) - 1))]
    after_hash = sha256(args.database)
    if after_hash != database_hash:
        raise RuntimeError("phase probe changed the verified database")
    summary = {
        "diagnostic": args.diagnostic,
        "conformant_serving": args.diagnostic == "full",
        "percentile_estimator": "sorted[floor(p*(n-1))], zero-based; n=10 p95 is ninth order statistic",
        "unprofiled_fresh_samples_ms": [total(x) for x in samples[0]],
        "profiled_fresh_samples_ms": [total(x) for x in samples[1]],
        "unprofiled_fresh_max_ms": max(total(x) for x in samples[0]),
        "profiled_fresh_max_ms": max(total(x) for x in samples[1]),
        "profiled_digest_calls": samples[1][0].get("digest_calls"),
        "profiled_digest_bytes": samples[1][0].get("digest_bytes"),
        "unprofiled_fresh_open_plus_first_page_p95_ms": p95([total(x) for x in samples[0]]),
        "profiled_fresh_open_plus_first_page_p95_ms": p95([total(x) for x in samples[1]]),
        "unprofiled_read_median_ms": statistics.median(x["read_ms"] for x in samples[0]),
        "profiled_read_median_ms": statistics.median(x["read_ms"] for x in samples[1]),
        "phase_median_ms": {key: statistics.median(x["phase_ns"][key] / 1e6 for x in samples[1])
                            for key in samples[1][0]["phase_ns"]},
        "phase_clock_reads_per_profiled_read": samples[1][0]["phase_clock_reads"],
        "work_counts": {key: reference[key] for key in
                        ("messages", "generation", "physical_rows", "frame_decodes", "raw_bytes",
                         "cursor_set_range", "cursor_prev", "cursor_last", "discarded_seek_results")},
        "database_after_sha256": after_hash,
        "phase_durations_exclusive": True, "cold_os_cache": "NOT RUN",
        "profile_is_not_serving_gate_timing": True}
    write_new(args.output / "summary.json", summary)
    print(json.dumps(summary, sort_keys=True))


if __name__ == "__main__":
    main()
