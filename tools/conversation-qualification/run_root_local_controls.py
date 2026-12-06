#!/usr/bin/env python3
"""Run root-local and legacy preparation controls in a new evidence directory."""
import argparse
import os
import re
import shutil
import subprocess
from pathlib import Path

from run_current_screen import invoke, sha256, write_new


def expected_exit_stderr(stderr):
    # Native MDBX Debug emits open/readahead diagnostics even for a healthy
    # fixture. Do not discard them or accept sanitizer output for an expected
    # _Exit: a caller could have configured a sanitizer to keep running.
    return all(re.fullmatch(
        r"(?:meta_troika_dump|dxb_setup|dxb_set_readahead):[0-9]+ [^\r\n]+", line
    ) for line in stderr.splitlines())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--source-commit", required=True)
    args = parser.parse_args()
    if not re.fullmatch(r"[a-fA-F0-9]{40}", args.source_commit):
        parser.error("exact commit required")
    exe = args.exe.resolve(strict=True)
    target = args.output.resolve()
    target.mkdir(parents=True, exist_ok=False)
    write_new(target / "manifest.json", {
        "commit": args.source_commit, "executable_sha256": sha256(exe),
        "sanitizer_environment": {key: os.environ.get(key) for key in ("ASAN_OPTIONS", "UBSAN_OPTIONS")},
    })

    def run(command, database, mode, *arguments, suffix=None):
        receipt = target / f"{command}-{suffix if suffix is not None else mode}.json"
        result = invoke(exe, [command, database, mode, *arguments], receipt)["result"]
        if not result.get("passed"):
            raise RuntimeError(f"control did not pass: {command} {mode}")
        return result

    seed = target / "semantic.mdbx"
    semantics = run("projection-controls", seed, 2)
    corruption = run("projection-corruption", target / "corruption.mdbx", 2)
    checkpoints = {i: run("projection-checkpoint-prepare-controls", target / f"checkpoint-{i}.mdbx", i)
                   for i in (128, 1024)}
    crashes = {}
    for mode, code in (("before", 41), ("after", 42)):
        database = target / f"crash-{mode}.mdbx"
        shutil.copyfile(seed, database)
        command = [str(exe), "projection-crash", str(database), "2", mode]
        crashed = subprocess.run(command, capture_output=True, text=True, timeout=60, check=False)
        write_new(target / f"crash-{mode}-exit.json", {
            "argv": command, "returncode": crashed.returncode, "expected": code,
            "stdout": crashed.stdout, "stderr": crashed.stderr,
        })
        if crashed.returncode != code or not expected_exit_stderr(crashed.stderr):
            raise RuntimeError(f"unexpected crash exit: {mode}")
        crashes[mode] = run("projection-crash-reopen", database, 2, semantics["final_generation"], mode, suffix=mode)
    write_new(target / "summary.json", {
        "semantics": semantics, "corruption": corruption, "checkpoint_preparation": checkpoints,
        "crash_and_reopen": crashes,
    })
    print(f"Root-local controls passed; receipts in {target}")


if __name__ == "__main__":
    main()
