#!/usr/bin/env python3
"""Run the 65,537-admission canonical durable fixture in fresh processes.

The fixture directory must not exist. This is functional qualification, not
a timing benchmark, public durable profile, or storage-device crash test.
"""
import argparse
import json
import platform
import re
import shutil
import subprocess
import time
from datetime import datetime, timezone
from pathlib import Path

from run_current_screen import sha256, write_new


COUNT = 65537
GENERATION = COUNT + 1
MAP_BYTES = 256 * 1024 * 1024
MIN_FREE_BYTES = 3 * MAP_BYTES
FIXTURE = "canonical-durable-65537-v1"


def run(exe, database, mode, target, timeout):
    argv = [str(exe), mode, str(database)]
    start = time.monotonic()
    print(f"Starting fresh canonical scale process: {mode}", flush=True)
    try:
        child = subprocess.run(argv, capture_output=True, text=True, timeout=timeout, check=False)
    except subprocess.TimeoutExpired as error:
        write_new(target / f"{mode}.json", {
            "argv": argv, "timeout_seconds": timeout,
            "stdout": (error.stdout or b"").decode("utf-8", errors="replace"),
            "stderr": (error.stderr or b"").decode("utf-8", errors="replace"),
        })
        raise
    receipt = {"argv": argv, "returncode": child.returncode,
               "stdout": child.stdout, "stderr": child.stderr,
               "elapsed_seconds": time.monotonic() - start}
    if child.returncode == 0:
        try:
            receipt["result"] = json.loads(child.stdout)
        except ValueError:
            pass
    write_new(target / f"{mode}.json", receipt)
    result = receipt.get("result")
    if not isinstance(result, dict) or result.get("mode") != mode or result.get("passed") is not True:
        raise RuntimeError(f"Failed {mode}; see {target / (mode + '.json')}")
    if re.search(r"AddressSanitizer|LeakSanitizer|UndefinedBehaviorSanitizer|runtime error:", child.stderr):
        raise RuntimeError(f"Sanitizer diagnostic in {mode}; see its receipt")
    return result


def check_seed_refusal(exe, database, diagnostic, target, timeout):
    argv = [str(exe), "seed", str(database)]
    child = subprocess.run(argv, capture_output=True, text=True, timeout=timeout, check=False)
    write_new(target, {"argv": argv, "returncode": child.returncode,
                       "stdout": child.stdout, "stderr": child.stderr})
    if child.returncode != 1 or child.stdout or diagnostic not in child.stderr:
        raise RuntimeError(f"Unexpected seed refusal result; see {target}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    for arg in ("source-commit", "libmdbx-commit", "mdbx-containers-commit"):
        parser.add_argument("--" + arg, required=True)
    parser.add_argument("--timeout-seconds", type=int, default=3600,
                        help="fail without deleting retained fixture/evidence when a child times out")
    args = parser.parse_args()
    if any(not re.fullmatch(r"[a-fA-F0-9]{40}", value) for value in
           (args.source_commit, args.libmdbx_commit, args.mdbx_containers_commit)):
        parser.error("exact 40-hex source and dependency commits are required")
    if args.timeout_seconds <= 0:
        parser.error("timeout must be positive")
    exe = args.exe.resolve(strict=True)
    target = args.output.resolve()
    free = shutil.disk_usage(target.parent).free
    if free < MIN_FREE_BYTES:
        parser.error(f"requires at least {MIN_FREE_BYTES} free bytes, observed {free}")
    target.mkdir(exist_ok=False)
    database = target / "canonical-65537.mdbx"
    with (target / "canonical-scale-fixture.marker").open("xb") as marker:
        marker.write((FIXTURE + "\n").encode("ascii"))
    manifest = {
        "kind": FIXTURE,
        "retention_class": "local functional qualification; retain database and raw receipts",
        "created_utc": datetime.now(timezone.utc).isoformat(),
        "source_commit": args.source_commit,
        "libmdbx_commit": args.libmdbx_commit,
        "mdbx_containers_commit": args.mdbx_containers_commit,
        "exe_sha256": sha256(exe),
        "command": str(exe),
        "runner_sha256": sha256(Path(__file__)),
        "platform": platform.platform(),
        "fixture": "canonical-65537.mdbx",
        "admissions": COUNT,
        "map_upper_bytes": MAP_BYTES,
        "output_volume_free_bytes_before": free,
        "required_free_bytes": MIN_FREE_BYTES,
        "public_profile_or_performance_claim": False,
    }
    write_new(target / "manifest.json", manifest)
    unmarked = target / "unmarked"
    unmarked.mkdir()
    unmarked_db = unmarked / database.name
    check_seed_refusal(exe, unmarked_db, "missing fixture ownership marker",
                       target / "refuse-unmarked.json", args.timeout_seconds)
    if any(unmarked.iterdir()):
        raise RuntimeError("Unmarked fixture target was changed")
    results = {}
    results["seed"] = run(exe, database, "seed", target, args.timeout_seconds)
    seeded_sha256 = sha256(database)
    write_new(target / "database-before-reopen.json", {"sha256": seeded_sha256, "bytes": database.stat().st_size})
    for mode in ("first", "middle", "last", "verify"):
        results[mode] = run(exe, database, mode, target, args.timeout_seconds)
    before_seed_refusal = sha256(database)
    check_seed_refusal(exe, database, "seed requires a fresh fixture path",
                       target / "refuse-overwrite.json", args.timeout_seconds)
    if sha256(database) != before_seed_refusal:
        raise RuntimeError("Refusing to overwrite an existing fixture changed it")
    checks = (
        results["seed"].get("admissions") == COUNT,
        all(result.get("generation") == GENERATION for result in results.values()),
        results["verify"].get("next_entry") == COUNT + 1,
        results["verify"].get("revisions_checked") == results["verify"].get("mappings_checked") == COUNT,
        results["verify"].get("ledger_rows_checked") == GENERATION,
        results["verify"].get("logical_rows_unchanged") is True,
        results["verify"].get("default_current") == "BudgetExhausted",
        all((results[mode].get("first_entry"), results[mode].get("last_entry")) == span
            for mode, span in {"first": (1, 32), "middle": (32769, 32800), "last": (65506, 65537)}.items()),
    )
    if not all(checks):
        raise RuntimeError("Qualification result counters differ from the declared fixture")
    final_sha256 = sha256(database)
    if sha256(exe) != manifest["exe_sha256"]:
        raise RuntimeError("Probe binary changed during qualification")
    write_new(target / "summary.json", {
        "manifest_sha256": sha256(target / "manifest.json"),
        "database_sha256_after_seed": seeded_sha256, "database_sha256_after_reopen": final_sha256,
        "database_bytes_after_reopen": database.stat().st_size,
        "file_bytes_unchanged_across_reopen": final_sha256 == seeded_sha256,
        "fixture_ownership_and_no_overwrite_controls": "PASS",
        "output_volume_free_bytes_after": shutil.disk_usage(target).free,
        "results": results, "passed": True,
    })
    print(f"Canonical scale qualification passed: {target}", flush=True)


if __name__ == "__main__":
    main()
