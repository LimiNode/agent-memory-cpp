#!/usr/bin/env python3
"""Verify and time B0/B1 on private copies of the retained #713 fixtures."""

import argparse
import hashlib
import json
import math
from pathlib import Path
import platform
import shutil
import statistics
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
ARMS = ("B0", "B1")
QUERIES = ("rare", "common", "mixed", "repeated", "absent", "ties")
RESERVE = 14 * 1024**3


def must(ok, message):
    if not ok:
        raise ValueError(message)


def git(*args):
    return subprocess.check_output(["git", "-C", str(ROOT), *args], text=True).strip()


def identity(path):
    checksum = hashlib.sha256()
    with path.open("rb") as stream:
        for data in iter(lambda: stream.read(1024 * 1024), b""):
            checksum.update(data)
    return {"bytes": path.stat().st_size, "sha256": checksum.hexdigest()}


def witness(binary, out, stem, *args):
    completed = subprocess.run([binary, *map(str, args)], capture_output=True, timeout=120)
    (out / f"{stem}.tsv").write_bytes(completed.stdout)
    (out / f"{stem}.stderr").write_bytes(completed.stderr)
    must(completed.returncode == 0, f"{stem} failed: {completed.stderr.decode(errors='replace')}")
    return [line.split("\t") for line in completed.stdout.decode().splitlines()]


def summarize(size, reps, verified, timings):
    columns = ("units", "payload_bytes", "decoded_rows", "decoded_tokens", "b0_postings",
               "b1_postings", "examined_postings", "candidates")
    work = {}
    for kind, query, *stats in verified:
        must(kind == "verify" and query in QUERIES and query not in work
             and len(stats) == len(columns), "unexpected verification row")
        work[query] = dict(zip(columns, map(int, stats)))
        must(work[query]["units"] == size, "verification returned wrong corpus")
    must(tuple(work) == QUERIES, "incomplete verification")
    data = {(arm, query): {} for arm in ARMS for query in QUERIES}
    slots = set()
    for kind, arm, query, *values in timings:
        must(kind == "time" and (arm, query) in data and len(values) == 5, "invalid timing row")
        rep, order, ns, examined, candidates = map(int, values)
        must(0 <= rep < reps and order in (0, 1) and ns > 0 and rep not in data[arm, query]
             and (query, rep, order) not in slots
             and examined == work[query]["examined_postings"]
             and candidates == work[query]["candidates"], "invalid timing observation")
        slots.add((query, rep, order))
        data[arm, query][rep] = (ns, order)
    for (arm, query), samples in data.items():
        must(len(samples) == reps and sum(order == 0 for _, order in samples.values()) == reps // 2,
             "timing samples are missing or order is unbalanced")
        values = sorted(ns for ns, _ in samples.values())
        work[query][arm] = {"p50_ns": statistics.median(values),
                            "p95_ns": values[math.ceil(0.95 * reps) - 1]}
    return work


def cell(binary, out, historical, size, reps):
    archive = historical / f"size-{size}"
    fixture = archive / f"corpus-{size}" / "flat.mdbx"
    original = identity(fixture)
    must(shutil.disk_usage(out).free >= RESERVE + original["bytes"], "14 GiB reserve would be at risk")
    with tempfile.TemporaryDirectory(prefix=f"scope-{size}-", dir=out) as directory:
        copy = Path(directory) / "flat.mdbx"
        shutil.copyfile(fixture, copy)
        must(identity(copy) == original, "fixture copy does not match retained bytes")
        verified = witness(binary, out, f"{size}-verify", "verify", copy, size, reps)
        timings = witness(binary, out, f"{size}-timing", "time", copy, size, reps)
        result = summarize(size, reps, verified, timings)
        footprint = {}
        for arm in ARMS:
            kind, observed, before, peak = witness(binary, out, f"{size}-{arm}-footprint",
                                                   arm, copy, size, reps)[0]
            must(kind == "process" and observed == arm and 0 < int(before) <= int(peak),
                 "invalid process footprint")
            footprint[arm] = {"after_open_peak_bytes": int(before), "final_peak_bytes": int(peak)}
        must(identity(copy) == original and identity(fixture) == original,
             "original fixture or private value file changed during the read-only run")
    return {"fixture": original, "historical_receipt": identity(archive / "receipt.json"),
            "windows": result, "process_footprint": footprint}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--historical", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--build-input", type=Path, action="append", default=[])
    parser.add_argument("--repetitions", type=int, default=32)
    parser.add_argument("--include-2048", action="store_true")
    args = parser.parse_args()
    clean = lambda: not git("status", "--porcelain", "--untracked-files=all", "--ignore-submodules=none")
    must(clean() and args.repetitions in range(2, 65, 2), "clean source and even repetitions up to 64 required")
    commit = git("rev-parse", "HEAD")
    binary = args.binary.resolve(strict=True)
    driver = identity(HERE / "selective.cpp")
    observed = subprocess.check_output([binary, "--source"], text=True).strip().split("\t")
    must(observed == [commit, driver["sha256"]], "binary does not name this source commit and driver")
    out = args.output.resolve()
    out.mkdir(exist_ok=False)
    inputs = [binary, HERE / "selective.cpp", HERE / "run.py", *args.build_input]
    frozen = [identity(p) for p in inputs]
    sizes = (128, 512, 2048) if args.include_2048 else (128, 512)
    cells = {size: cell(binary, out, args.historical, size, args.repetitions) for size in sizes}
    must(clean() and git("rev-parse", "HEAD") == commit and [identity(p) for p in inputs] == frozen,
         "inputs changed during measurement")
    for path in inputs[:3]:
        shutil.copyfile(path, out / path.name)
    receipt = {"protocol": "flat_v2_selected_v1", "source_commit": commit,
               "inputs": dict(zip(map(str, inputs), frozen)), "platform": platform.platform(),
               "gitlinks": {d: git("rev-parse", f"HEAD:external/{d}")
                            for d in ("libmdbx", "mdbx-containers")},
               "repetitions_per_query_and_arm": args.repetitions, "allocations": "not measured",
               "cells": cells, "artifacts": {p.name: identity(p) for p in out.iterdir()}}
    (out / "receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(f"Verified {len(sizes) * len(QUERIES)} paired query cases; "
          f"{len(sizes) * 2 * len(QUERIES) * args.repetitions} timing samples at {out}")


if __name__ == "__main__":
    main()
