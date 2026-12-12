"""Paired diagnostic, not a replacement for the unchanged CTest timeout."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import time


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--old", type=Path, required=True)
    parser.add_argument("--new", type=Path, required=True)
    args = parser.parse_args()
    environment = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1",
                       UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")
    samples = []
    for candidate in ("old", "new", "new", "old", "old", "new"):
        executable = getattr(args, candidate).resolve()
        start = time.perf_counter()
        result = subprocess.run([str(executable)], env=environment, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                timeout=180, check=False)
        phases = {name: float(value) for name, value in re.findall(
            r"scenario=(\w+) elapsed_ms=([0-9.]+)", result.stdout)}
        sample = dict(candidate=candidate, elapsed_ms=(time.perf_counter() - start) * 1000,
                      returncode=result.returncode, phases_ms=phases,
                      executable_sha256=hashlib.sha256(executable.read_bytes()).hexdigest(),
                      stdout=result.stdout, stderr=result.stderr)
        samples.append(sample)
        print(json.dumps(sample), flush=True)
        if result.returncode or len(phases) != 4:
            raise RuntimeError("incomplete/failed sanitizer comparison")
    print(json.dumps(dict(samples=samples, ctest_timeout_unchanged_seconds=60)), flush=True)


if __name__ == "__main__":
    main()
