#!/usr/bin/env python3
"""Run the bounded C++17 frontier experiment and keep raw evidence outside Git."""

import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import csv
import hashlib
import io
from itertools import product
import json
import math
import os
from pathlib import Path
import platform
import shutil
import subprocess


ROOT = Path(__file__).resolve().parents[2]
TOOL = Path(__file__).resolve().parent
TIMEOUT = 30


def git(*args):
    return subprocess.check_output(["git", "-C", str(ROOT), *args], text=True, timeout=TIMEOUT).strip()


def submodule_pins():
    pins = {}
    for path in ("external/libmdbx", "external/mdbx-containers"):
        expected = git("ls-tree", "HEAD", path).split()[2]
        actual = git("-C", path, "rev-parse", "HEAD")
        if actual != expected:
            raise RuntimeError(f"unmatched dependency pin: {path}")
        pins[path] = actual
    return pins


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2, sort_keys=True) + "\n", encoding="utf-8")


class Runner:
    def __init__(self, exe):
        self.exe = str(exe)
        self.commands = []

    def command(self, *args):
        command = [self.exe, *(str(arg) for arg in args)]
        self.commands.append(command)
        return command

    def run(self, *args):
        return subprocess.check_output(self.command(*args), text=True, timeout=TIMEOUT)

    @contextmanager
    def actor(self, *args):
        with subprocess.Popen(self.command(*args), text=True, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as child:
            worker = ThreadPoolExecutor(max_workers=1)
            try:
                # Bound handshake time even when startup fails before READY.
                if worker.submit(child.stdout.readline).result(timeout=TIMEOUT).strip() != "READY":
                    raise RuntimeError(f"actor did not start: {args}")
                yield child
            finally:
                if child.poll() is None:
                    child.kill()
                child.wait(timeout=TIMEOUT)
                worker.shutdown(wait=True)

    @staticmethod
    def send_go(child):
        child.stdin.write("GO\n")
        child.stdin.flush()

    @staticmethod
    def finish(child):
        stdout, _ = child.communicate(timeout=TIMEOUT)
        if child.returncode != 0:
            raise RuntimeError(f"actor exit {child.returncode}: {child.args}")
        return stdout


def control_checks(runner, output, fixtures):
    controls = runner.run("controls", fixtures / "controls")
    (output / "controls.csv").write_text(controls, encoding="utf-8")
    cross = fixtures / "cross-control"
    runner.run("init", cross)
    with runner.actor("cross-control", cross) as reader:
        runner.run("mutate", cross, "leader")
        runner.send_go(reader)
        external = runner.finish(reader)
    (output / "cross-control.csv").write_text(external, encoding="utf-8")
    records = [
        row for report in (controls, external) for row in csv.DictReader(io.StringIO(report))
    ]
    return [row["case"] for row in records]


def percentile(values, proportion):
    return sorted(values)[math.ceil(len(values) * proportion) - 1]


def percentiles(rows, field):
    values = [int(row[field]) for row in rows]
    return {f"p{p}": percentile(values, p / 100) for p in (50, 95, 99)}


def summarize(raw, writer, readers, rate, scope, delay, writer_mode, duration_ms):
    lines = raw.splitlines()
    _, elapsed, _, rss, _, local_commits = lines[0].split(",")
    records = list(csv.DictReader(lines[1:]))
    if not records:
        raise RuntimeError("no query samples")
    writer_elapsed = elapsed
    commits = local_commits
    if writer:
        _, commits, _, writer_elapsed = writer.strip().split(",")
    counts = Counter(row["outcome"] for row in records)
    known = {"ok", "conservative", "query_changed", "budget", "error", "false_accept", "unexplained"}
    if counts.keys() - known:
        raise RuntimeError("unknown query outcome")
    for row in records:
        same_id = row["t0_id"] == row["t1_id"]
        query_delta = int(row["query_delta"])
        unrelated_delta = int(row["unrelated_delta"])
        if same_id != (query_delta == 0 and unrelated_delta == 0):
            raise RuntimeError("observed snapshot/counter mismatch")
        if row["outcome"] in {"ok", "conservative", "query_changed"}:
            expected = "query_changed" if query_delta else "conservative" if unrelated_delta else "ok"
            if row["outcome"] != expected:
                raise RuntimeError("request classification mismatch")
    success = [row for row in records if row["outcome"] == "ok"]
    return {
        "readers": readers,
        "target_writes_per_s": rate,
        "scope": scope,
        "extra_hydration_ms": delay,
        "writer": writer_mode,
        "configured_duration_ms": duration_ms,
        "query_samples": len(records),
        "counts": {name: counts[name] for name in sorted(known)},
        "successful_qps": counts["ok"] * 1e9 / int(elapsed),
        "conservative_rejection_fraction": counts["conservative"] / len(records),
        "observed_writer_commits": int(commits),
        "writer_elapsed_ns": int(writer_elapsed),
        "actual_elapsed_ns": int(elapsed),
        "peak_reader_process_rss_bytes": int(rss),
        "latency_ns_all": percentiles(records, "total_ns"),
        "latency_ns_success": percentiles(success, "total_ns") if success else None,
        "t0_transaction_envelope_ns": percentiles(records, "capture_ns"),
        "t1_transaction_envelope_ns": percentiles(records, "validate_ns"),
        "witness_compare_ns": percentiles(records, "witness_compare_ns"),
    }


def cell(runner, output, fixtures, readers, rate, scope, hydration, mode, duration_ms):
    name = f"r{readers}-w{rate}-{scope}-h{hydration}-{mode}"
    fixture = fixtures / name
    runner.run("init", fixture)
    args = ("workload", fixture, readers, rate, scope, duration_ms, hydration, mode)
    writer_raw = None
    if mode == "external":
        with runner.actor("writer", fixture, rate, scope, duration_ms + 500) as writer:
            with runner.actor(*args) as reader:
                runner.send_go(writer)
                runner.send_go(reader)
                raw = runner.finish(reader)
                writer_raw = runner.finish(writer)
        (output / f"{name}-writer.csv").write_text(writer_raw, encoding="utf-8")
    else:
        raw = runner.run(*args)
    raw_path = output / f"{name}.csv"
    raw_path.write_text(raw, encoding="utf-8")
    row = summarize(raw, writer_raw, readers, rate, scope, hydration, mode, duration_ms)
    row["raw_timing"] = {"name": raw_path.name, "sha256": digest(raw_path)}
    if any(row["counts"][key] for key in ("error", "false_accept", "unexplained")):
        raise RuntimeError(f"workload invalid: {name}")
    if rate and not row["observed_writer_commits"]:
        raise RuntimeError(f"writer never committed: {name}")
    print(f"{name}: {row['query_samples']} attempts, {row['observed_writer_commits']} commits", flush=True)
    return row


def cells(mode):
    if mode == "controls":
        return
    if mode == "pilot":
        yield 1, 0, "same", 0, "same-process"
        for scope, writer in product(("same", "independent"), ("same-process", "external")):
            yield 4, 100, scope, 4, writer
        return
    for readers, delay in product((1, 4, 8), (0, 4)):
        yield readers, 0, "same", delay, "same-process"
        for rate, scope, writer in product((1, 10, 100), ("same", "independent"), ("same-process", "external")):
            yield readers, rate, scope, delay, writer


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--mode", choices=("controls", "pilot", "matrix"), default="controls")
    parser.add_argument("--duration-ms", type=int, default=2200, choices=range(1100, 5001), metavar="1100..5000")
    parser.add_argument("--compiler", required=True, help="Compiler and build configuration label")
    parser.add_argument("--diagnostic-dirty-source", action="store_true", help="Allow a non-evidence smoke run")
    args = parser.parse_args()
    dirty = git("status", "--short", "--untracked-files=all", "--", str(TOOL), "external/libmdbx",
                "external/mdbx-containers", "cmake/AgentMemoryDependencies.cmake")
    if dirty and not args.diagnostic_dirty_source:
        parser.error("runner and pinned dependencies must be committed for evidence")
    if dirty and args.mode != "controls":
        parser.error("dirty-source diagnosis is restricted to controls")
    exe = args.exe.resolve(strict=True)
    runner = Runner(exe)
    native_version, runner_hash, native_hash = runner.run("version").splitlines()
    if runner_hash != digest(TOOL / "frontier.cpp") or native_hash != digest(ROOT / "external/libmdbx/mdbx.c"):
        raise RuntimeError("executable binding does not match the current pinned sources")
    pins = submodule_pins()
    output = args.output.resolve()
    output.mkdir()
    fixtures = output / "fixtures"
    fixtures.mkdir()
    archived_exe = output / exe.name
    shutil.copyfile(exe, archived_exe)
    if digest(exe) != digest(archived_exe):
        raise RuntimeError("archived executable differs from the executed binary")
    receipt = {
        "status": "NOT_EXECUTED",
        "source_commit": git("rev-parse", "HEAD"),
        "source_clean_for_runner": not dirty,
        "sources": {name: digest(TOOL / name) for name in ("frontier.cpp", "run_frontier.py", "CMakeLists.txt")},
        "pinned_dependencies": pins,
        "native_mdbx_version": native_version,
        "native_amalgamated_source_sha256": native_hash,
        "executable": {"name": archived_exe.name, "sha256": digest(exe)},
        "compiler": args.compiler,
        "platform": platform.platform(),
        "machine": platform.machine(),
        "logical_cpu_count": os.cpu_count(),
        "processor_identifier": os.getenv("PROCESSOR_IDENTIFIER", "unavailable"),
        "mode": args.mode,
        "process_regime": "fresh reader per cell, OS cache not controlled",
        "budget": "100 ms post-observation diagnostic cutoff, not cancellation support",
        "clock": "std::chrono::steady_clock",
        "rss_scope": "process peak includes buffered sample vectors",
        "quantile_method": "nearest rank; sample-distribution statistics, not a population p99 guarantee",
        "workload": [],
    }
    receipt_path = output / "receipt.json"
    try:
        receipt["deterministic_controls"] = control_checks(runner, output, fixtures)
        for case in cells(args.mode):
            receipt["workload"].append(cell(runner, output, fixtures, *case, args.duration_ms))
        receipt["artifacts"] = {
            entry.name: digest(entry) for entry in sorted(output.glob("*.csv"))
        }
        if digest(exe) != receipt["executable"]["sha256"]:
            raise RuntimeError("executable changed during experiment")
        receipt["status"] = "DIAGNOSTIC_ONLY" if dirty else "EXECUTED"
    finally:
        receipt["commands"] = runner.commands
        write_json(receipt_path, receipt)
    print(receipt_path)


if __name__ == "__main__":
    main()
