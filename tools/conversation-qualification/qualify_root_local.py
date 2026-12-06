#!/usr/bin/env python3
"""Screen root-local Current against the exact frozen edit8 input.

All arms use copies on the output volume, never the source database. The
uncached fold's warm full pagination defaults to a short pilot; pass
--uncached-warm-sequences 100 for the complete comparison. The acceptance
comparator for full pagination is the existing conformant cached baseline.
"""
import argparse
import json
import math
import platform
import re
import shutil
import statistics
from pathlib import Path

from run_current_screen import invoke, sha256, write_new


ROOTS = 2048
PAGE = 32
REGIME = "edit8"
FIXTURE_SHA256 = "c35223ea03040163f551497f8f570c4b8aac21e0018b737aa658dd08edc10807"
ROOT_LOCAL = 2
FRESH = 10
WARMUPS = 10
WARM = 100
CACHE_MIB = 64
ARMS = {
    "fold-uncached": ("fold", 0, 0),
    "fold-cached": ("fold", 0, CACHE_MIB),
    "root-uncached": ("root", 0, 0),
    "root-cached": ("root", 0, CACHE_MIB),
    "root-strict": ("root", 1, 0),
}
WORKLOADS = ("create", "different-roots", "long-chain")
WRITE_SAMPLE_KEYS = (
    "admission_samples_ms",
    "correction_samples_ms",
    "post_admission_read_samples_ms",
    "post_correction_read_samples_ms",
)


def valid_samples(samples, count):
    if not isinstance(samples, list) or len(samples) != count or any(
        type(sample) not in (int, float) or not math.isfinite(sample) or sample < 0
        for sample in samples
    ):
        raise RuntimeError(f"expected {count} finite nonnegative timing samples")
    return samples


def distribution(samples):
    ordered = sorted(valid_samples(samples, len(samples)))
    if not ordered:
        raise RuntimeError("empty sample distribution")
    return {
        "samples_ms": samples,
        "count": len(samples),
        "median_ms": statistics.median(samples),
        "p95_ms": ordered[math.floor(.95 * (len(ordered) - 1))],
        "p99_ms": ordered[math.floor(.99 * (len(ordered) - 1))],
        "max_ms": ordered[-1],
    }


def run(exe, arguments, receipt):
    return invoke(exe, arguments, receipt)["result"]


def read_arm(args, arm, base_db, root_db, receipt, warmups, repeats, paginate):
    kind, strict, cache = ARMS[arm]
    if kind == "fold":
        result = run(args.baseline_exe, [
            "query" if paginate else "first", base_db, ROOTS, PAGE, warmups, repeats,
            1, cache, 0,
        ], receipt)
        if (result["warmups"] != warmups or result["repeats"] != repeats
                or result["roots"] != ROOTS or result["page_size"] != PAGE or result["frontier"] != 0
                or result["page_limit"] != (0 if paginate else 1)
                or result["cache_capacity_bytes"] != cache * 1024 * 1024
                or result["sequence"]["count"] != repeats
                or result["page"]["count"] != repeats * (ROOTS // PAGE if paginate else 1)):
            raise RuntimeError(f"baseline mode, cache, or coverage mismatch: {receipt}")
        history = result.get("sequence_samples_ms")
        if history is not None:
            samples = distribution(valid_samples(history, repeats))
        elif repeats == 1:
            samples = distribution(valid_samples([result["sequence"]["p95_ms"]], 1))
        else:
            # The frozen historical executable emits only aggregate statistics.
            samples = {**result["sequence"], "samples_ms": None, "max_ms": None,
                       "limitation": "per-sequence samples/maximum unavailable from this baseline executable"}
    else:
        result = run(args.exe, [
            "projection-query", root_db, ROOT_LOCAL, strict, warmups + repeats,
            int(paginate), cache,
        ], receipt)
        if (result["interval"] != ROOT_LOCAL or result["strict"] != strict
                or result["paginate"] != int(paginate)
                or result["messages"] != (warmups + repeats) * (ROOTS if paginate else PAGE)):
            raise RuntimeError(f"projection mode or coverage mismatch: {receipt}")
        history = valid_samples(result["samples_ms"], warmups + repeats)
        samples = distribution(history[warmups:])
    expected_cache = cache * 1024 * 1024
    observed_cache = result.get("cache_capacity_bytes")
    cache_hits = result.get("cache_hit_pages")
    if observed_cache is not None and observed_cache != expected_cache:
        raise RuntimeError(f"cache capacity mismatch: {receipt}")
    if cache_hits is not None and (type(cache_hits) is not int or cache_hits < 0 or (not cache and cache_hits)):
        raise RuntimeError(f"cache hit count mismatch: {receipt}")
    samples["requested_cache_capacity_bytes"] = expected_cache
    samples["observed_cache_capacity_bytes"] = observed_cache
    samples["observed_cache_hits"] = cache_hits
    return valid_samples([result["open_ms"]], 1)[0], samples


def read_screen(args, base_db, root_db):
    fresh = {arm: {"first_page": [], "complete_pagination": []} for arm in ARMS}
    for sample in range(FRESH):
        order = list(ARMS) if sample % 2 == 0 else list(reversed(ARMS))
        for arm in order:
            modes = (False, True) if sample % 2 == 0 else (True, False)
            for paginate in modes:
                # Strict full pagination needlessly repeats the failed physical
                # verification scan; measure strict fresh/warm first page only.
                if arm == "root-strict" and paginate:
                    continue
                mode = "complete_pagination" if paginate else "first_page"
                open_ms, read = read_arm(args, arm, base_db, root_db,
                    args.output / f"fresh-{sample:02d}-{arm}-{mode}.json", 0, 1, paginate)
                fresh[arm][mode].append(open_ms + read["samples_ms"][0])

    read_results = {}
    for arm, timings in fresh.items():
        _, warm_first = read_arm(args, arm, base_db, root_db,
                                 args.output / f"warm-{arm}-first-page.json", WARMUPS, WARM, False)
        if arm == "root-strict":
            warm_full = "NOT RUN: strict first-page screen only"
        else:
            repeats = args.uncached_warm_sequences if arm == "fold-uncached" else WARM
            warmups = WARMUPS if repeats == WARM else 1
            _, warm_full = read_arm(args, arm, base_db, root_db,
                args.output / f"warm-{arm}-complete-pagination.json", warmups, repeats, True)
            warm_full["formal_100_sequence_protocol"] = repeats == WARM
            warm_full["warmups"] = warmups
        read_results[arm] = {
            "fresh_open_plus_first_page": distribution(timings["first_page"]),
            "fresh_open_plus_complete_pagination": distribution(timings["complete_pagination"])
            if timings["complete_pagination"] else "NOT RUN: strict first-page screen only",
            "warm_first_page": warm_first,
            "warm_complete_pagination": warm_full,
            "integrity": {
                "fold-uncached": "conformant full fold without reuse",
                "fold-cached": "conformant full fold with existing bounded cache",
                "root-uncached": "projection-based alternative, no cache",
                "root-cached": "projection-based alternative with bounded reuse",
                "root-strict": "strict canonical scan",
            }[arm],
        }
    return read_results


def signature(fingerprint):
    return tuple(fingerprint[key] for key in ("canonical_rows", "canonical_raw_bytes", "fingerprint_sha256"))


def ratio(numerator, denominator):
    return numerator / denominator if denominator > 0 else None


def write_screen(args, root_db, prepared_hash):
    workloads = {}
    for workload in WORKLOADS:
        receipts = {0: [], 1: []}
        fingerprints = []
        for batch in range(args.write_batches):
            batch_fingerprints = {}
            for publish in ((0, 1) if batch % 2 == 0 else (1, 0)):
                stem = f"write-{workload}-{batch:02d}-publish{publish}"
                # Both writer arms begin with exactly the same database bytes.
                copy = args.output / f"{stem}.mdbx"
                shutil.copyfile(root_db, copy)
                if sha256(copy) != prepared_hash:
                    raise RuntimeError("paired writer copy doesn't match prepared input")
                result = run(args.exe, [
                    "projection-write", copy, ROOT_LOCAL, args.write_count, publish, workload, CACHE_MIB,
                ], args.output / f"{stem}.json")
                if (result["interval"] != ROOT_LOCAL or result["publish"] != publish
                        or result.get("workload", workload) != workload
                        or result.get("cache_capacity_bytes", CACHE_MIB * 1024 * 1024) != CACHE_MIB * 1024 * 1024):
                    raise RuntimeError(f"write mode mismatch: {stem}")
                for key in WRITE_SAMPLE_KEYS:
                    valid_samples(result[key], args.write_count)
                receipts[publish].append(result)
                batch_fingerprints[publish] = run(args.fingerprint_exe, [copy],
                                                 args.output / f"{stem}-fingerprint.json")
            if signature(batch_fingerprints[0]) != signature(batch_fingerprints[1]):
                raise RuntimeError("paired canonical key/value fingerprints differ")
            fingerprints.append(batch_fingerprints)
        results = {}
        for publish, batches in receipts.items():
            results[publish] = {
                key[:-len("_samples_ms")]:
                distribution([sample for batch in batches for sample in batch[key]])
                for key in WRITE_SAMPLE_KEYS
            }
            for operation in ("admission", "correction"):
                key = f"{operation}_process_write_bytes"
                counters = [batch.get(key) for batch in batches]
                results[publish][key] = (
                    sum(counters) if all(type(counter) is int and counter >= 0 for counter in counters) else None
                )
        comparison = {}
        for operation in ("admission", "correction"):
            p95_ratio = ratio(results[1][operation]["p95_ms"], results[0][operation]["p95_ms"])
            key = f"{operation}_process_write_bytes"
            baseline, candidate = results[0][key], results[1][key]
            byte_ratio = ratio(candidate, baseline) if baseline is not None and candidate is not None else None
            comparison[operation] = {
                "candidate_over_baseline_p95": p95_ratio,
                "within_25_percent_p95_regression": None if p95_ratio is None else p95_ratio <= 1.25,
                "candidate_over_baseline_written_bytes": byte_ratio,
                "within_3x_written_bytes": None if byte_ratio is None else byte_ratio <= 3,
            }
        workloads[workload] = {
            "baseline": results[0], "root_local": results[1], "comparison": comparison,
            "canonical_bytes_identical": True, "canonical_fingerprints": fingerprints,
            "raw_per_operation_work": "See write-*.json for publisher/root/chain work counters.",
        }
    return workloads


def gates(read, writes, total_live_ratio):
    checks = {}
    if read:
        cached = read["fold-cached"]["warm_complete_pagination"]
        uncached = read["fold-uncached"]["warm_complete_pagination"]
        for arm in ("root-cached", "root-uncached", "root-strict"):
            timings = read[arm]
            warm = timings["warm_first_page"]
            full = timings["warm_complete_pagination"]
            checks[arm] = {
                "fresh_first_page_p95_le_100_ms": timings["fresh_open_plus_first_page"]["p95_ms"] <= 100,
                "warm_first_page_p95_le_20_ms": warm["p95_ms"] <= 20,
                "warm_first_page_p99_le_50_ms": warm["p99_ms"] <= 50,
            }
            if arm == "root-cached":
                hits = warm["observed_cache_hits"]
                checks[arm]["warm_first_page_cache_hits_observed"] = None if hits is None else hits > 0
            if isinstance(full, dict):
                vs_cached = ratio(cached["p95_ms"], full["p95_ms"])
                checks[arm].update({
                    "warm_full_speedup_vs_cached_fold": vs_cached,
                    "warm_full_speedup_vs_uncached_fold": ratio(uncached["p95_ms"], full["p95_ms"]),
                    "uncached_warm_comparison_is_pilot": not uncached["formal_100_sequence_protocol"],
                    "warm_full_speedup_at_least_2x_vs_cached_fold": None if vs_cached is None else vs_cached >= 2,
                })
    return {
        "read": checks, "total_live_bytes_le_2x": None if total_live_ratio is None else total_live_ratio <= 2,
        "synchronous_write": {workload: results["comparison"] for workload, results in writes.items()},
        "production_acceptance": "HOLD: projection-based integrity is not adopted; see remaining qualification.",
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("exe", "baseline-exe", "fingerprint-exe", "database", "output"):
        parser.add_argument("--" + option, type=Path, required=True)
    for option in ("source-commit", "baseline-commit"):
        parser.add_argument("--" + option, required=True)
    parser.add_argument("--uncached-warm-sequences", type=int, default=3, choices=(3, 100))
    parser.add_argument("--write-batches", type=int, default=3, choices=range(3, 11), metavar="3..10")
    parser.add_argument("--write-count", type=int, default=10, choices=range(10, 65), metavar="10..64")
    stage = parser.add_mutually_exclusive_group()
    stage.add_argument("--reads-only", action="store_true", help="explicitly leave paired writes NOT RUN")
    stage.add_argument("--writes-only", action="store_true", help="explicitly leave read-only screen NOT RUN")
    args = parser.parse_args()
    if any(not re.fullmatch(r"[a-fA-F0-9]{40}", commit) for commit in (args.source_commit, args.baseline_commit)):
        parser.error("exact 40-hex source/baseline commits required")
    for field in ("exe", "baseline_exe", "fingerprint_exe", "database"):
        setattr(args, field, getattr(args, field).resolve(strict=True))
    if sha256(args.database) != FIXTURE_SHA256:
        parser.error("expected exact frozen 2048/edit8 database SHA-256")
    args.output = args.output.resolve()
    args.output.mkdir(parents=True, exist_ok=False)
    base_db = args.output / "fold.mdbx"
    prepared = args.output / "prepared"
    root_db = prepared / "root-local.mdbx"
    shutil.copyfile(args.database, base_db)
    if sha256(base_db) != FIXTURE_SHA256:
        raise RuntimeError("qualification copy differs from frozen input")
    manifest = {
        "source_commit": args.source_commit, "baseline_commit": args.baseline_commit,
        "projection_executable_sha256": sha256(args.exe), "baseline_executable_sha256": sha256(args.baseline_exe),
        "fingerprint_executable_sha256": sha256(args.fingerprint_exe), "fixture_sha256": FIXTURE_SHA256,
        "platform": platform.platform(), "host": platform.node(), "roots": ROOTS, "page_size": PAGE,
        "regime": REGIME, "fresh_process_samples": FRESH, "warmups": WARMUPS, "warm_sequences": WARM,
        "uncached_baseline_warm_sequences": args.uncached_warm_sequences, "write_batches": args.write_batches,
        "write_count_per_operation_and_batch": args.write_count, "reads_only": args.reads_only,
        "writes_only": args.writes_only,
        "cache_mib": CACHE_MIB, "timed_database_copies": [str(base_db), str(root_db)],
        "controlled_cold_os_cache": "NOT RUN", "fresh_process_warm_os_cache": True,
        "estimator": "sorted[floor(p*(n-1))], zero-based",
        "counter_note": "Projection query raw work may include warmups; distributions exclude them.",
        "production_adoption": False,
    }
    write_new(args.output / "manifest.json", manifest)
    prep = run(args.exe, ["projection-prepare", base_db, ROOT_LOCAL, prepared], args.output / "prepare.json")
    verify_base = run(args.baseline_exe, ["verify", base_db, ROOTS, REGIME, PAGE, 1, CACHE_MIB, 0],
                      args.output / "verify-fold.json")
    verify_root = run(args.exe, ["projection-verify", root_db, ROOT_LOCAL, ROOTS, REGIME],
                      args.output / "verify-root-local.json")
    if not all(report.get("verified") and report.get("outside_timing") for report in (verify_base, verify_root)):
        raise RuntimeError("the unchanged oracle must verify all timed inputs before timing")
    before = run(args.fingerprint_exe, [base_db], args.output / "canonical-fold.json")
    after = run(args.fingerprint_exe, [root_db], args.output / "canonical-root-local.json")
    if before != after:
        raise RuntimeError("preparation changed canonical bytes or live pages")
    prepared_hash = sha256(root_db)
    reads = {} if args.writes_only else read_screen(args, base_db, root_db)
    if reads:
        write_new(args.output / "read-summary.json", reads)
    writes = {} if args.reads_only else write_screen(args, root_db, prepared_hash)
    if sha256(root_db) != prepared_hash or any(sha256(path) != FIXTURE_SHA256 for path in (base_db, args.database)):
        raise RuntimeError("read/write screen altered an immutable input")
    canonical_live = before["canonical_live_page_bytes"]
    derived_live = prep["derived_live_page_bytes"]
    total_live_ratio = ratio(canonical_live + derived_live, canonical_live)
    summary = {
        "manifest": manifest, "read": reads if reads else "NOT RUN (--writes-only)",
        "write": writes if writes else "NOT RUN (--reads-only)",
        "prepared_db_sha256": prepared_hash, "preparation": prep, "canonical_live_page_bytes": canonical_live,
        "derived_live_page_bytes": derived_live, "total_live_ratio": total_live_ratio,
        "all_input_files_unchanged": True, "screen_gates": gates(reads, writes, total_live_ratio),
        "scope": "2048/edit8/page32 screen only; scheduled checkpoint boundary not applicable to root-local.",
    }
    write_new(args.output / "summary.json", summary)
    print(json.dumps(summary["screen_gates"], indent=2, sort_keys=True))


if __name__ == "__main__":
    main()
