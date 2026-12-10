#!/usr/bin/env python3
"""Run source-bound single-flight controls and a bounded mixed workload."""

import argparse
import csv
import hashlib
import itertools
import json
import os
from pathlib import Path
import platform
import shutil
import statistics
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]
DESIGN = (("S0", "S1"), (1, 4, 8, 16), (0, 1, 10), (0, 150))
WAVES = 8
UNITS = 128
RESERVE = 12 * 1024**3
MAX_ARTIFACT_BYTES = 700 * 1024**2


def must(ok, message):
    if not ok:
        raise ValueError(message)


def git(*args, cwd=ROOT):
    return subprocess.check_output(["git", "-C", str(cwd), *args], text=True).strip()


def stable_hash(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for data in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(data)
    return {"bytes": path.stat().st_size, "sha256": digest.hexdigest()}


def run(binary, *args):
    result = subprocess.run(
        [binary, *map(str, args)], check=False, capture_output=True, timeout=45
    )
    if result.returncode:
        raise RuntimeError(f"{args[0]} exited {result.returncode}: "
                           f"{result.stderr.decode(errors='replace')}")
    return result.stdout, result.stderr


def controls(binary, directory):
    stdout, stderr = run(binary, "--self-test", directory)
    observed = [line.split("\t") for line in stdout.decode().splitlines()]
    expected = [
        ["PASS", arm, str(readers), "cold-coalescing"]
        for readers in DESIGN[1] for arm in DESIGN[0]
    ] + [
        ["PASS", "S1", "8", "leader-failure-propagation"],
        ["PASS", "S1", "1", "busy-epoch-stale-and-recovery"],
        ["PASS", "S1", "1", "decode-error-not-stale"],
    ]
    must(observed == expected, "control identities or cardinality differ")
    return stdout, stderr


def parse(stdout, arm, readers, rate):
    observations, commits, summaries = [], [], []
    for fields in csv.reader(stdout.decode().splitlines(), delimiter="\t"):
        label = fields[0]
        if label == "request":
            must(len(fields) == 10, "bad request row")
            wave, reader = map(int, fields[1:3])
            route, outcome = fields[3:5]
            snapshot, sequence, wall, wait, fill = map(int, fields[5:])
            must(snapshot > 0 and wall > 0 and 0 <= wait <= wall and 0 <= fill <= wall,
                 "bad request data")
            must(route in {"fill", "join", "hit", "busy"} and outcome in {"ok", "stale", "busy"}
                 and (route == "busy") == (outcome == "busy")
                 and (sequence != 0) == (outcome == "ok")
                 and (fill == 0) == (route != "fill")
                 and (wait == 0 or route == "join"),
                 "inconsistent outcome or route data")
            observations.append((wave, reader, route, outcome, wall, wait, fill, sequence))
        elif label == "write":
            must(len(fields) == 4, "bad write row")
            revision, started, completed = map(int, fields[1:])
            must(revision == len(commits) + 2 and 0 <= started < completed,
                 "write sequence or time drifted")
            commits.append(completed)
        elif label == "summary":
            must(len(fields) == 7, "bad summary row")
            summaries.append(list(map(int, fields[1:])))
        else:
            raise ValueError(f"unknown row: {label}")
    must([row[:2] for row in observations] == list(itertools.product(range(WAVES), range(readers)))
         and len(summaries) == 1, "request matrix or summary is incomplete")
    published, duplicates, peak_inflight, peak_live, rss, wall = summaries[0]
    count = lambda index, value: sum(row[index] == value for row in observations)
    must((len(commits) > 0) == (rate > 0), "nominal writer regime did not execute")
    must(rate != 0 or count(3, "ok") == len(observations), "zero-writer request rejected")
    must(arm != "S0" or count(2, "join") + count(2, "busy") == 0, "S0 coalesced or declined a fill")
    must(arm != "S1" or (peak_inflight == 1 and duplicates == 0), "S1 duplicated a fill")
    must(published <= count(2, "fill") and duplicates <= published
         and 0 < peak_inflight <= readers and 0 <= peak_live <= count(2, "fill")
         and rss > 0 and wall > 0, "invalid publication or memory counters")
    must(all(row[7] <= UNITS + 1 + len(commits) for row in observations),
         "accepted sequence exceeds commits")
    return {
        "readers": readers, "nominal_writes_per_s": rate,
        "committed_writes": len(commits),
        "successful": count(3, "ok"), "stale": count(3, "stale"), "busy": count(3, "busy"),
        "hits": count(2, "hit"), "fills": count(2, "fill"), "joins": count(2, "join"),
        "published": published, "duplicates": duplicates, "peak_active_fills": peak_inflight,
        "peak_live_entries": peak_live, "process_peak_rss_bytes": rss,
        "reader_window_ns": wall,
        "request_median_ns_all_outcomes": statistics.median(row[4] for row in observations),
        "sum_reconstruction_ns": sum(row[6] for row in observations),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", required=True, type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    binary = args.binary.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="bm25-controls-", dir=binary.parent) as temp:
        check, check_err = controls(binary, Path(temp) / "fixture")
    if args.self_test:
        print(check.decode(), end="")
        return

    must(args.output is not None, "measurement requires --output")
    source = git("rev-parse", "HEAD")
    must(git("status", "--porcelain", "--untracked-files=all", "--ignore-submodules=none") == "",
         "need a clean measured worktree")
    stdout, _ = run(binary, "--source")
    config = next((p / "CMakeCache.txt" for p in list(binary.parents)[:3]
                   if (p / "CMakeCache.txt").is_file()), None)
    must(config is not None, "CMakeCache.txt missing")
    generated = config.parent / "shared_rank.hpp"
    runner_source = Path(__file__).with_name("singleflight.cpp")
    compiled = [source, stable_hash(runner_source)["sha256"], stable_hash(generated)["sha256"]]
    must(stdout.decode().strip().split("\t") == compiled,
         "reconfigure/rebuild at the exact measured commit, runner bytes and scorer bytes")
    inputs = [binary, config, generated]
    identities = [stable_hash(path) for path in inputs]
    dependency_pins = {}
    for dependency in ("libmdbx", "mdbx-containers"):
        directory = ROOT / "external" / dependency
        pinned = git("rev-parse", f"HEAD:external/{dependency}")
        must(git("rev-parse", "HEAD", cwd=directory) == pinned
             and git("status", "--porcelain", "--untracked-files=all", cwd=directory) == "",
             f"dirty or incorrectly pinned {dependency}")
        dependency_pins[dependency] = pinned

    out = args.output.resolve()
    must(shutil.disk_usage(out.parent).free >= RESERVE + MAX_ARTIFACT_BYTES, "disk reserve too small")
    out.mkdir(exist_ok=False)
    stdout, stderr = run(binary, "prepare", out / "fixture", UNITS)
    (out / "prepare.stdout").write_bytes(stdout)
    (out / "prepare.stderr").write_bytes(stderr)
    (out / "controls.tsv").write_bytes(check)
    (out / "controls.stderr").write_bytes(check_err)
    calls = []
    cells = {}
    for index, (delay, rate, readers) in enumerate(itertools.product(DESIGN[3], DESIGN[2], DESIGN[1])):
        for arm in DESIGN[0][::(-1 if index % 2 else 1)]:
            must(shutil.disk_usage(out).free >= RESERVE + 128 * 1024**2,
                 "disk reserve too small for trial")
            label = f"{arm}-{readers}r-{rate}w-{delay}ms"
            with tempfile.TemporaryDirectory(prefix="trial-", dir=out) as temp:
                db = Path(temp) / "fixture.mdbx"
                shutil.copyfile(out / "fixture" / "fixture.mdbx", db)
                command = ["trial", db, UNITS, arm, readers, rate, delay]
                calls.append([str(value) for value in command])
                stdout, stderr = run(binary, *command)
            (out / f"{label}.tsv").write_bytes(stdout)
            (out / f"{label}.stderr").write_bytes(stderr)
            cells[label] = parse(stdout, arm, readers, rate)
    must(git("rev-parse", "HEAD") == source
         and git("status", "--porcelain", "--untracked-files=all", "--ignore-submodules=none") == ""
         and [stable_hash(path) for path in inputs] == identities,
         "measurement inputs changed during execution")
    for path in inputs:
        shutil.copyfile(path, out / path.name)
    artifacts = {path.relative_to(out).as_posix(): stable_hash(path)
                 for path in sorted(out.rglob("*")) if path.is_file()}
    must(sum(file["bytes"] for file in artifacts.values()) <= MAX_ARTIFACT_BYTES,
         "retained artifact budget exceeded")
    receipt = {
        "protocol": "persistent_bm25_singleflight_v2", "source_commit": source,
        "runner_source": stable_hash(runner_source),
        "dependency_gitlinks": dependency_pins, "fixture_units": UNITS,
        "waves": WAVES, "wave_period_ms": 200, "controls": len(check.decode().splitlines()),
        "platform": platform.platform(), "logical_cpus": os.cpu_count(),
        "runtime": { "binary": binary.name, "cmake_cache": config.name,
                     "generated_scorer": generated.name },
        "trial_commands": calls, "cells": cells, "artifacts": artifacts,
    }
    (out / "receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(f"{len(cells)} process-isolated cells; receipt: {out / 'receipt.json'}")


if __name__ == "__main__":
    main()
