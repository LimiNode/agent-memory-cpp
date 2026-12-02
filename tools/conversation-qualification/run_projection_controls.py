#!/usr/bin/env python3
"""Preserve executable oracle, corruption and process-crash controls."""
import argparse
import json
import shutil
import subprocess
from pathlib import Path

from run_current_screen import invoke, sha256, write_new


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--source-commit", required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)
    write_new(args.output / "manifest.json", {"executable_sha256": sha256(args.exe),
              "source_commit": args.source_commit, "isolated_fresh_environments": True})
    results = {}
    for interval in (0, 128, 1024):
        directory = args.output / str(interval)
        directory.mkdir()
        semantic = invoke(args.exe, ["projection-controls", directory / "semantics.mdbx", interval],
                          directory / "semantics.json")["result"]
        base = directory / "corruption.mdbx"
        corruption = invoke(args.exe, ["projection-corruption", base, interval],
                            directory / "corruption.json")["result"]
        before = invoke(args.exe, ["projection-status", base, interval], directory / "before.json")["result"]
        crashes = {}
        for stage, expected_code in (("before", 41), ("after", 42)):
            copy = directory / f"crash-{stage}.mdbx"
            shutil.copyfile(base, copy)
            argv = [str(args.exe), "projection-crash", str(copy), str(interval), stage]
            result = subprocess.run(argv, capture_output=True, text=True, timeout=60, check=False)
            write_new(directory / f"crash-{stage}.json", {"argv": argv, "returncode": result.returncode,
                      "stdout": result.stdout, "stderr": result.stderr})
            if result.returncode != expected_code:
                raise RuntimeError("crash hook did not terminate at requested commit boundary")
            reopened = invoke(args.exe, ["projection-status", copy, interval],
                              directory / f"reopened-{stage}.json")["result"]
            increment = int(stage == "after")
            if (reopened["generation"] != before["generation"] + increment or
                    reopened["messages"] != before["messages"] + increment or not reopened["scrub_passed"]):
                raise RuntimeError("crash left inconsistent canonical/projection publication")
            crashes[stage] = reopened
        results[str(interval)] = {"semantics": semantic, "corruption": corruption, "crash_reopen": crashes}
    write_new(args.output / "summary.json", results)
    print(json.dumps(results, sort_keys=True))


if __name__ == "__main__":
    main()
