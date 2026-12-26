#!/usr/bin/env python3
"""Replay the bounded benchmark and bind raw outputs to the measured source."""

import argparse
import csv
import hashlib
import io
import json
import math
import os
from pathlib import Path
import platform
import shutil
import statistics
import subprocess
import tempfile
import time


ROOT = Path(__file__).resolve().parents[2]
ARMS = ("B0", "B2", "B3-full")
QUERIES = ("rare", "frequent", "multi", "repeated", "absent", "ties")
HEADER = (
    "arm phase query sample wall_ns postings cache value_bytes fetch_copy_ns "
    "decode_ns decode_validation_ns reconstruct_ns posting_prefix_ns bm25_ns selection_ns"
).split()


def must(condition, message):
    if not condition:
        raise ValueError(message)


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def git(*args):
    return subprocess.check_output(["git", "-C", str(ROOT), *args], text=True).strip()


def parse_tsv(text):
    rows = csv.DictReader(io.StringIO(text), delimiter="\t")
    must(rows.fieldnames == HEADER, "unexpected runner TSV header")
    result = []
    for row in rows:
        must(None not in row and None not in row.values(), "malformed timing row")
        for key in set(HEADER) - {"arm", "phase", "query", "cache"}:
            row[key] = int(row[key])
            must(row[key] >= 0, f"invalid negative {key}")
        result.append(row)
    return result


class Experiment:
    def __init__(self, binary, output, timeout):
        self.binary = binary
        self.output = output
        self.timeout = timeout
        self.commands = []

    def run(self, label, *args):
        stdout = self.output / f"{label}.tsv"
        stderr = self.output / f"{label}.stderr"
        command = [str(self.binary), *map(str, args)]
        self.commands.append(command)
        with stdout.open("xb") as out, stderr.open("xb") as err:
            result = subprocess.run(command, stdout=out, stderr=err, timeout=self.timeout)
        if result.returncode:
            raise RuntimeError(f"{label} exited {result.returncode}: {stderr.read_text(errors='replace')}")
        return parse_tsv(stdout.read_text(encoding="utf-8"))

    def external(self, root, size):
        command = [str(self.binary), "external-reader", str(root), str(size)]
        self.commands.append(command)
        with subprocess.Popen(command, text=True, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE) as reader:
            try:
                marker = root / "external-reader-ready"
                deadline = time.monotonic() + 10
                while not marker.is_file():
                    if reader.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError("external reader did not become ready")
                    time.sleep(0.01)
                self.run("external-writer", "external-writer", root, size)
                stdout, stderr = reader.communicate("committed\n", timeout=10)
                (self.output / "external-reader.tsv").write_text(
                    "\t".join(HEADER) + "\n" + stdout, encoding="utf-8")
                (self.output / "external-reader.stderr").write_text(stderr, encoding="utf-8")
                must(reader.returncode == 0, f"external reader failed: {stderr}")
                rows = parse_tsv("\t".join(HEADER) + "\n" + stdout)
                must(len(rows) == 1 and rows[0]["cache"] == "miss"
                     and rows[0]["phase"] == "external-invalidate",
                     "missing external writer invalidation result")
                return rows[0]
            finally:
                if reader.poll() is None:
                    reader.kill()

    def controls(self):
        size = 16
        root = self.output / "controls-mdbx"
        self.run("controls-prepare", "prepare", root, size)
        self.run("controls-warm", "warm", root, size, 1)
        rows = self.run("controls", "controls", root, size)
        observed = {r["phase"]: r["cache"] for r in rows if r["arm"] == "B2"}
        must(observed == {
            "miss": "miss", "hit": "hit", "evict": "miss", "rollback": "hit",
            "unrelated-invalidate": "miss", "refill-after-changed-snapshot": "miss",
            "replace-invalidate": "miss", "erase-invalidate": "miss",
            "restore-after-malformed": "miss", "restore-after-duplicate-controls": "miss"
        }, "cache controls have missing or unexpected outcomes")
        for control in ("exact-duplicate-idempotent", "conflicting-duplicate-rejected"):
            must(any(r["arm"] == "B1-control" and r["phase"] == control for r in rows),
                 f"missing duplicate replay control {control}")
            observed[control] = "pass"
        external_root = self.output / "external-mdbx"
        self.run("external-prepare", "prepare", external_root, size)
        observed["external-invalidate"] = self.external(external_root, size)["cache"]
        return observed

    def measure(self, size, samples):
        print(f"Preparing {size} units through current flat-v2 and seg-v2 writers", flush=True)
        root = self.output / f"corpus-{size}"
        rows = self.run(f"{size}-prepare", "prepare", root, size)
        for q in range(len(QUERIES)):
            for a in range(len(ARMS)):
                arm = ARMS[(a + q) % len(ARMS)]
                rows += self.run(f"{size}-fresh-{q}-{arm}", "fresh", root, size, arm, q)
        rows += self.run(f"{size}-warm", "warm", root, size, samples)
        summary = {}
        for arm in ARMS:
            summary[arm] = {}
            for phase in ("fresh", "repeated", "mixed"):
                for query in QUERIES:
                    group = [r for r in rows if (r["arm"], r["phase"], r["query"])
                             == (arm, phase, query)]
                    expected = 1 if phase == "fresh" else samples
                    must(sorted(r["sample"] for r in group) == list(range(expected)),
                         f"{size}/{arm}/{phase}/{query}: missing or duplicate samples")
                    stats = distribution(r["wall_ns"] for r in group)
                    stats["examined_postings"] = sorted(set(r["postings"] for r in group))
                    summary[arm].setdefault(phase, {})[query] = stats
            summary[arm]["fresh_process_peak_rss_bytes"] = [
                r["wall_ns"] for r in rows if r["arm"] == arm and r["phase"] == "process"]
            must(len(summary[arm]["fresh_process_peak_rss_bytes"]) == len(QUERIES),
                 "missing per-query process peak RSS")
            for phase in ("fresh", "repeated", "mixed"):
                for query in QUERIES:
                    reference_group = [r["postings"] for r in rows
                        if r["arm"] == "B0" and r["phase"] == phase and r["query"] == query]
                    must(summary[arm][phase][query]["examined_postings"] == sorted(set(reference_group)),
                         "backend changed the matched posting work contract")
            if arm == "B2":
                continue  # Same DB and writes as B0, not a second store.
            summary[arm]["lifecycle_wall_ns"] = {r["phase"]: r["wall_ns"] for r in rows
                if r["arm"] == arm and r["phase"] in ("insert", "replace", "erase")}
            summary[arm]["mdbx_observation"] = {r["query"]: r["wall_ns"] for r in rows
                if r["arm"] == arm and r["phase"] == "mdbx"}
        summary["B0-profile"] = {r["query"]: r for r in rows if r["arm"] == "B0-profile"}
        must(set(summary["B0-profile"]) == set(QUERIES), "missing B0 stage diagnostic")
        must(all(r["value_bytes"] > 0 and r["reconstruct_ns"] > 0
                 and r["decode_ns"] >= r["decode_validation_ns"]
                 for r in summary["B0-profile"].values()), "invalid B0 phase instrumentation")
        return summary


def distribution(times):
    data = sorted(times)
    return {
        "samples": len(data),
        "p50_ns": statistics.median(data),
        "p95_nearest_rank_ns": data[math.ceil(0.95 * len(data)) - 1],
        "p99_nearest_rank_ns": data[math.ceil(0.99 * len(data)) - 1],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--sizes", nargs="+", type=int, default=[128, 512, 2048])
    parser.add_argument("--samples", type=int, default=9)
    parser.add_argument("--timeout-seconds", type=int, default=240)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    binary = args.binary.resolve(strict=True)
    if args.self_test:
        with tempfile.TemporaryDirectory(prefix="bm25-controls-", dir=binary.parent) as work:
            count = len(Experiment(binary, Path(work), 40).controls())
        print(f"Independent oracle, budget, committed corruption, concurrent eviction and cache {count} lifecycle observations: PASS")
        return 0

    must(args.output is not None, "measurement requires --output")
    must(len(set(args.sizes)) == len(args.sizes) and
         all(16 <= size <= 8192 for size in args.sizes), "invalid or duplicate corpus sizes")
    must(1 <= args.samples <= 500 and args.timeout_seconds > 0, "invalid samples or timeout")
    source = git("rev-parse", "HEAD")
    expected_source = subprocess.check_output([binary, "--source"], text=True).strip()
    must(expected_source == source, "reconfigure and rebuild the runner on the measured commit")
    must(not git("status", "--porcelain", "--untracked-files=all", "--",
                 "tools/persistent-bm25-reconstruction", "src", "cmake", "CMakeLists.txt",
                 "external/libmdbx", "external/mdbx-containers"),
         "benchmark inputs have uncommitted changes")
    pins = {}
    for dep in ("libmdbx", "mdbx-containers"):
        pins[dep] = git("rev-parse", f"HEAD:external/{dep}")
        actual = git("-C", str(ROOT / "external" / dep), "rev-parse", "HEAD")
        must(actual == pins[dep], f"{dep} checkout differs from gitlink")
    output = args.output.resolve()
    cache = next((p / "CMakeCache.txt" for p in list(binary.parents)[:3]
                  if (p / "CMakeCache.txt").is_file()), None)
    must(cache is not None, "missing CMake cache for measured executable")
    cache_hash = sha256(cache)
    binary_hash = sha256(binary)
    compiler = next(line.split("=", 1)[1] for line in cache.read_text(encoding="utf-8").splitlines()
                    if line.startswith("CMAKE_CXX_COMPILER:FILEPATH="))
    compiler_identification = (
        subprocess.check_output([compiler, "--version"], text=True).splitlines()[0]
        if Path(compiler).stem.lower() != "cl" else "MSVC; see frozen CMake cache"
    )
    output.mkdir(exist_ok=False)
    experiment = Experiment(binary, output, args.timeout_seconds)
    controls = experiment.controls()
    results = {str(size): experiment.measure(size, args.samples) for size in args.sizes}
    must(sha256(binary) == binary_hash and sha256(cache) == cache_hash,
         "build artifacts changed during measurement")
    retained = output / ("measured-" + binary.name)
    shutil.copyfile(binary, retained)
    shutil.copyfile(cache, output / "CMakeCache.txt")
    artifacts = {str(path.relative_to(output)): {"sha256": sha256(path), "bytes": path.stat().st_size}
                 for path in sorted(output.glob("*")) if path.is_file()}
    receipt = {
        "protocol": "persistent_bm25_reconstruction_v1",
        "measured_commit": source,
        "dependency_gitlinks": pins,
        "binary_path": str(binary),
        "retained_binary": retained.name,
        "binary_sha256": binary_hash,
        "cmake_cache_sha256": cache_hash,
        "compiler": compiler_identification,
        "fixture": "deterministic fixture in measured reconstruct.cpp; no external data",
        "samples_per_repeated_or_mixed_query": args.samples,
        "sizes": args.sizes,
        "hardware": {
            "platform": platform.platform(),
            "processor": platform.processor(),
            "logical_cpus": os.cpu_count(),
        },
        "controls": controls,
        "results": results,
        "commands": experiment.commands,
        "raw_artifacts": artifacts,
    }
    (output / "receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(output / "receipt.json")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
