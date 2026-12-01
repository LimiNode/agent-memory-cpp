#!/usr/bin/env python3
"""Run the frozen screen in separate processes; retain inputs before timing.

Cold process with warm OS cache is NOT a controlled cold-cache measurement.
The optional cache is derived, instance-local state and is not persisted.
"""
import argparse
import hashlib
import json
import os
import platform
import subprocess
import time
from pathlib import Path


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def write_new(path, value):
    with path.open("x", encoding="utf-8") as output:
        json.dump(value, output, indent=2, sort_keys=True)
        output.write("\n")


def invoke(executable, arguments, output):
    started = time.perf_counter()
    result = subprocess.run([str(executable), *map(str, arguments)], capture_output=True,
                            text=True, check=False, timeout=7200)
    elapsed = (time.perf_counter() - started) * 1000
    receipt = {"argv": [str(executable), *map(str, arguments)], "returncode": result.returncode,
               "stdout": result.stdout, "stderr": result.stderr, "process_wall_ms": elapsed}
    if result.returncode == 0:
        receipt["result"] = json.loads(result.stdout)
    write_new(output, receipt)
    if result.returncode:
        raise RuntimeError(f"screen refused/failed; preserve {output}: {result.stderr}")
    if receipt["result"].get("refused", 0):
        raise RuntimeError(f"refused reads are not successful performance samples; preserve {output}")
    return receipt


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--database", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--source-commit", required=True)
    parser.add_argument("--roots", type=int, required=True)
    parser.add_argument("--page", type=int, default=32)
    parser.add_argument("--regime", choices=("plain", "edit8", "edit64", "restore", "branches", "mixed"), required=True,
                        help="Explicit authored fixture lineage; never infer plain for an existing database")
    parser.add_argument("--create", action="store_true")
    parser.add_argument("--extended", action="store_true")
    parser.add_argument("--cache-mib", type=int, default=0)
    parser.add_argument("--frontier", type=int, default=0)
    parser.add_argument("--warmups", type=int, default=10)
    parser.add_argument("--repeats", type=int, default=100)
    parser.add_argument("--fresh-processes", type=int, default=10)
    args = parser.parse_args()
    if os.environ.get("AGENT_MEMORY_PROFILE_CURRENT") == "1":
        parser.error("phase profiling is diagnostic-only; use the standalone screen, not the serving-gate runner")
    if args.roots <= 0 or args.page <= 0 or args.repeats <= 0 or args.fresh_processes <= 0 or args.warmups < 0:
        parser.error("roots, page, repeats and fresh-processes must be positive; warmups must be nonnegative")
    args.output.mkdir(parents=True, exist_ok=False)
    contract = {"fixture_generator": "conversation-current-screen-v1", "roots": args.roots,
                "regime": args.regime, "seed": "authored-deterministic-no-prng",
                "generator_sha256": sha256(Path(__file__).parent.parent /
                    "agent-memory-bench/conversation_durable_current_screen.cpp")}
    contract_bytes = json.dumps(contract, sort_keys=True, separators=(",", ":")).encode()
    manifest = {"fixture": contract, "fixture_manifest_sha256": hashlib.sha256(contract_bytes).hexdigest(),
                "executable_sha256": sha256(args.exe), "source_commit": args.source_commit,
                "platform": platform.platform(), "cold_cache": "NOT RUN", "settings": vars(args)}
    manifest["settings"] = {key: str(value) if isinstance(value, Path) else value
                            for key, value in manifest["settings"].items()}
    # Exclusive creation makes a stale/reused evidence directory a hard error.
    write_new(args.output / "manifest-before-timing.json", manifest)
    if args.create:
        invoke(args.exe, ["build", args.database, args.roots, args.regime, args.cache_mib], args.output / "fixture.json")
    database_hash = sha256(args.database)
    write_new(args.output / "database-before-timing.json", {"sha256": database_hash,
              "bytes": args.database.stat().st_size})
    # Separate process: the unchanged oracle validates the requested page size,
    # latest and 25/50/75% prefixes, then exits. Timed fresh processes inherit no
    # durable instance/cache, oracle allocations or process working-set peaks.
    verification = invoke(args.exe, ["verify", args.database, args.roots, args.regime, args.page,
                          int(args.extended), args.cache_mib, args.frontier], args.output / "oracle-verification.json")
    if not verification["result"].get("verified") or not verification["result"].get("outside_timing"):
        raise RuntimeError("outside-timer oracle verification did not succeed")
    if sha256(args.database) != database_hash:
        raise RuntimeError("verification changed the database fixture")
    suffix = [args.database, args.roots, args.page, args.warmups, args.repeats,
              int(args.extended), args.cache_mib, args.frontier]
    query = invoke(args.exe, ["query", *suffix], args.output / "warm-process.json")
    print(f"warm process complete: refused={query['result']['refused']}", flush=True)
    fresh = []
    for index in range(args.fresh_processes):
        receipt = invoke(args.exe, ["first", args.database, args.roots, args.page, 0, 1,
                                   int(args.extended), args.cache_mib, args.frontier],
                         args.output / f"fresh-{index:02d}.json")
        fresh.append(receipt)
    times = sorted(item["result"]["open_ms"] + item["result"]["page"]["p95_ms"] for item in fresh)
    refused = query["result"]["refused"] + sum(item["result"]["refused"] for item in fresh)
    database_after_hash = sha256(args.database)
    if database_after_hash != database_hash:
        raise RuntimeError("timing changed the verified database fixture; timings are not eligible evidence")
    summary = {"eligible_successful_reads": refused == 0 and verification["result"]["verified"], "refused_sequences": refused,
               "oracle_verification": verification["result"], "oracle_verification_sha256": sha256(args.output / "oracle-verification.json"),
               "verified_database_sha256": database_hash,
               "query": query["result"], "fresh_process_samples": len(fresh),
               "percentile_estimator": "sorted[floor(p*(n-1))], zero-based; n=10 p95 is ninth order statistic",
               "fresh_open_plus_first_page_samples_ms": [item["result"]["open_ms"] +
                   item["result"]["page"]["p95_ms"] for item in fresh],
               "fresh_open_plus_first_page_max_ms": max(times) if times else None,
               "fresh_open_plus_first_page_p95_ms": times[int(.95 * (len(times) - 1))] if times else None,
               "cold_cache": "NOT RUN", "database_after_sha256": database_after_hash}
    write_new(args.output / "summary.json", summary)
    print(json.dumps(summary, sort_keys=True))


if __name__ == "__main__":
    main()
