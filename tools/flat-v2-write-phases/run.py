#!/usr/bin/env python3
"""Verify and replay the matched, source-bound writer attribution pilot."""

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


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
SIZES = (128, 512)
VOCABS = ("fixed", "growing")
ARMS = ("baseline", "profile")
REPETITIONS = 12
RESERVE = 14 * 1024**3
MAX_BYTES = 500 * 1024**2
OPS = ("replace", "identical_upsert", "insert", "erase", "missing_erase",
       "post_put_rollback", "stale_expected")
STAGES = ("writer_open", "fetch_copy", "decode", "old_validate", "input_validate",
          "replay", "apply", "export_dictionary", "new_validate", "serialize", "put", "commit")
COMMITTED = {"replace", "insert", "erase"}


def must(ok, message):
    if not ok:
        raise ValueError(message)


def identity(path):
    sha = hashlib.sha256()
    with path.open("rb") as stream:
        for data in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(data)
    return {"bytes": path.stat().st_size, "sha256": sha.hexdigest()}


def git(*args, cwd=ROOT):
    return subprocess.check_output(["git", "-C", str(cwd), *args], text=True).strip()


def run(binary, *args):
    result = subprocess.run([binary, *map(str, args)], capture_output=True, timeout=60)
    if result.returncode:
        raise RuntimeError(f"{args[0]} exited {result.returncode}: "
                           f"{result.stderr.decode(errors='replace')}")
    return result.stdout, result.stderr


def parse(stdout, units, arm, repetitions):
    data = {}
    geometry = None
    seq = units + 1
    before_bytes, prior_digest = None, None
    for fields in csv.reader(stdout.decode().splitlines(), delimiter="\t"):
        if fields[0] == "pages":
            must(geometry is None and len(fields) == 10, "bad geometry row")
            geometry = dict(zip(("file_before_bytes", "file_after_bytes", "branch_pages", "leaf_pages",
                                 "overflow_pages", "page_bytes", "cow_delta", "wops_delta", "peak_rss_bytes"),
                                map(int, fields[1:])))
            continue
        must(fields[0] == "operation" and len(fields) == 11 + 2 * len(STAGES),
             "bad operation row")
        rep, operation = int(fields[1]), fields[2]
        wall, read, committed, encoded, live, dictionary, generation = map(int, fields[3:10])
        durable = fields[10]
        ns = list(map(int, fields[11:11 + len(STAGES)]))
        calls = list(map(int, fields[11 + len(STAGES):]))
        seq += operation in COMMITTED
        must(wall > 0 and read > 0 and generation == seq
             and (before_bytes is None or before_bytes == read)
             and (committed > 0) == (operation in COMMITTED)
             and len(durable) == 64 and int(durable, 16) >= 0
             and (prior_digest is None or (durable != prior_digest) == (operation in COMMITTED)),
             "wrong live/serialized state or unexpected publication")
        before_bytes = committed or read
        prior_digest = durable
        must(all(x >= 0 for x in ns) and sum(ns) <= wall
             and all(x in (0, 1) for x in calls)
             and all(y == 0 or x for x, y in zip(calls, ns)), "invalid phase accounting")
        if arm == "profile":
            measured = {"writer_open", "fetch_copy", "decode", "old_validate", "replay", "apply"}
            if operation not in {"erase", "missing_erase"}:
                measured.add("input_validate")
            if operation in COMMITTED or operation == "post_put_rollback":
                measured |= {"export_dictionary", "new_validate", "serialize", "put"}
            if operation in COMMITTED:
                measured.add("commit")
            must(set(name for name, count in zip(STAGES, calls) if count) == measured,
                 "phase shape changed")
            must((encoded > 0) == (operation in COMMITTED or operation == "post_put_rollback")
                 and (not committed or encoded == committed)
                 and live == units + (operation == "erase")
                 and dictionary > 0, "wrong profiled byte or population observations")
        else:
            must(not any(calls) and not any(ns) and encoded == live == dictionary == 0,
                 "control arm reported instrumentation")
        must((rep, operation) not in data, "duplicate operation")
        data[rep, operation] = {"match": [read, committed, generation, durable],
                                "phase_ns": dict(zip(STAGES, ns)), "wall_ns": wall,
                                "logical_encoded": encoded, "dictionary": dictionary}
    must(list(data) == list(itertools.product(range(repetitions), OPS)) and geometry
         and all(value >= 0 for value in geometry.values()) and geometry["page_bytes"] > 0
         and geometry["peak_rss_bytes"] > 0,
         "incomplete recorded operation matrix")
    return data, geometry


def save_run(binary, out, name, *args):
    stdout, stderr = run(binary, *args)
    (out / f"{name}.tsv").write_bytes(stdout)
    (out / f"{name}.stderr").write_bytes(stderr)
    return stdout


def held_control(binary, out, fixture, units, vocab):
    with tempfile.TemporaryDirectory(prefix="held-", dir=out) as scratch:
        db = Path(scratch) / "flat.mdbx"
        shutil.copyfile(fixture / "flat.mdbx", db)
        raw = save_run(binary, out, "held-control", "held-writer", db, units, vocab)
    name, nanoseconds = raw.decode().strip().split("\t")
    must(name == "held_writer" and int(nanoseconds) >= 20_000_000, "missing lock wait control")
    return int(nanoseconds)


def matched(binary, out, units, vocab, repetitions):
    tag = f"{units}-{vocab}"
    fixture = out / f"{tag}-initial"
    save_run(binary, out, f"{tag}-prepare", "prepare", fixture, units, vocab)
    pages = {}
    results = {}
    reopens = []
    arms = ARMS if (units == SIZES[0]) == (vocab == VOCABS[0]) else ARMS[::-1]
    for arm in arms:
        with tempfile.TemporaryDirectory(prefix=f"{arm}-", dir=out) as scratch:
            db = Path(scratch) / "flat.mdbx"
            shutil.copyfile(fixture / "flat.mdbx", db)
            raw = save_run(binary, out, f"{tag}-{arm}", "trial", db, units, vocab, repetitions, arm)
            results[arm], pages[arm] = parse(raw, units, arm, repetitions)
            checks = save_run(binary, out, f"{tag}-{arm}-reopen", "reopen", db, units, vocab, repetitions)
            last = results[arm][repetitions - 1, OPS[-1]]["match"]
            must(checks.decode().strip().split("\t") == ["reopen", str(last[-2]), last[-1]],
                 "fresh-process reopen does not match final payload")
            reopens.append(checks)
    must(reopens[0] == reopens[1] and
         all(results["baseline"][key]["match"] == row["match"] for key, row in results["profile"].items()),
         "profiled writer changed durable semantics")
    summary = {}
    for op in OPS:
        phase = [results["profile"][rep, op] for rep in range(repetitions)]
        summary[op] = {
            "profile_stage_medians_ns": {key: statistics.median(row["phase_ns"][key] for row in phase)
                                         for key in STAGES},
            "wall_medians_ns": {arm: statistics.median(results[arm][rep, op]["wall_ns"]
                                                       for rep in range(repetitions)) for arm in ARMS},
            "before_logical_bytes_median": statistics.median(row["match"][0] for row in phase),
            "committed_logical_bytes_median": statistics.median(row["match"][1] for row in phase),
            "encoded_logical_bytes_median": statistics.median(row["logical_encoded"] for row in phase),
            "old_dictionary_size_median": statistics.median(row["dictionary"] for row in phase),
        }
    return {"operation_summary": summary, "page_observations": pages}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", required=True, type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    binary = args.binary.resolve(strict=True)
    if args.self_test:
        with tempfile.TemporaryDirectory(prefix="write-phase-controls-", dir=binary.parent) as temp:
            work = Path(temp)
            matched(binary, work, 16, "growing", 2)
            held_control(binary, work, work / "16-growing-initial", 16, "growing")
        print("PASS: traced phase shape, byte-exact parity, stale/no-op/fault, held writer and fresh-process reopen")
        return

    must(args.output is not None, "measurement requires --output")
    clean = lambda: not git("status", "--porcelain", "--untracked-files=all", "--ignore-submodules=none")
    must(clean(), "measurement requires a clean source checkout")
    source = git("rev-parse", "HEAD")
    build = next((p for p in list(binary.parents)[:3] if (p / "CMakeCache.txt").is_file()), None)
    must(build is not None, "missing CMake cache for measured binary")
    compiled = [build / "profiled_flat.cpp", build / "profiled_flat.hpp",
                HERE / "phases.cpp", HERE / "profile.hpp"]
    inputs = [binary, build / "CMakeCache.txt", *compiled, HERE / "generate.py", HERE / "run.py"]
    frozen = [identity(path) for path in inputs]
    observed, _ = run(binary, "--source")
    must(observed.decode().strip().split("\t") == [source, *(identity(p)["sha256"] for p in compiled)],
         "reconfigure/rebuild against clean measured source and exact instrumented bytes")
    pins = {}
    for dep in ("libmdbx", "mdbx-containers"):
        pinned = git("rev-parse", f"HEAD:external/{dep}")
        checkout = ROOT / "external" / dep
        must(git("rev-parse", "HEAD", cwd=checkout) == pinned
             and not git("status", "--porcelain", "--untracked-files=all", cwd=checkout),
             f"dependency {dep} is dirty or not pinned")
        pins[dep] = pinned
    out = args.output.resolve()
    must(shutil.disk_usage(out.parent).free >= RESERVE + MAX_BYTES, "14 GiB reserve would be at risk")
    out.mkdir(exist_ok=False)
    cells = {}
    for units, vocab in itertools.product(SIZES, VOCABS):
        must(shutil.disk_usage(out).free >= RESERVE + MAX_BYTES, "14 GiB reserve would be at risk")
        cells[f"{units}-{vocab}"] = matched(binary, out, units, vocab, REPETITIONS)
    held_ns = held_control(binary, out, out / "128-fixed-initial", 128, "fixed")
    must(clean() and git("rev-parse", "HEAD") == source
         and [identity(path) for path in inputs] == frozen, "measurement inputs changed during execution")
    for path in inputs:
        shutil.copyfile(path, out / path.name)
    artifacts = {path.relative_to(out).as_posix(): identity(path)
                 for path in sorted(out.rglob("*")) if path.is_file()}
    must(sum(p["bytes"] for p in artifacts.values()) <= MAX_BYTES, "retained data budget exceeded")
    summary = {
        "protocol": "flat_v2_write_phases_v1", "source_commit": source,
        "dependency_gitlinks": pins, "platform": platform.platform(), "logical_cpus": os.cpu_count(),
        "measurement_order": "counterbalanced across corpora", "repetitions_per_cell": REPETITIONS,
        "held_writer_control": {"requested_hold_ms": 30, "writer_open_ns": held_ns},
        "cells": cells, "artifacts": artifacts,
    }
    (out / "receipt.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(f"{len(cells)} corpus cells; {len(cells) * len(ARMS) * REPETITIONS * len(OPS)} operations; {out}")


if __name__ == "__main__":
    main()
