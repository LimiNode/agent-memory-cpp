#!/usr/bin/env python3
"""Use fixture-owned temporary directories and separate bounded child runs."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import tempfile


def main(executable: str) -> None:
    def run(root: Path, mode: str, expected=0) -> str:
        result = subprocess.run(
            [executable, mode, str(root)], capture_output=True, text=True, timeout=20)
        if result.returncode != expected:
            raise RuntimeError(f"{mode}: expected {expected}, got {result!r}")
        return result.stdout.strip()

    def mark(root: Path) -> None:
        (root / "mdbx-record-test.marker").write_text(
            "temporary mdbx record store test\n", encoding="ascii")

    def expect(value, expected) -> None:
        if value != expected:
            raise RuntimeError(f"expected {expected!r}, got {value!r}")

    with tempfile.TemporaryDirectory(prefix="am-mdbx-record-parity-") as directory:
        root = Path(directory)
        mark(root)
        print(run(root, "parity"))
        run(root, "reconnect")
        run(root, "verify-reconnect")
        run(root, "init")
        for mode, code in (("before-writes", 41), ("partial", 42), ("precommit", 43)):
            expect(run(root, mode, code), "")
            expect(run(root, "verify"), "0")
        expect(run(root, "lost-ack", 44), "")
        expect(run(root, "verify"), "1")

    with tempfile.TemporaryDirectory(prefix="am-mdbx-record-race-") as directory:
        root = Path(directory)
        mark(root)
        run(root, "init")
        with ThreadPoolExecutor(max_workers=2) as pool:
            futures = [pool.submit(run, root, mode) for mode in ("writer-a", "writer-b")]
            expect(sorted(f.result() for f in futures), ["committed", "conflict"])
        expect(run(root, "verify"), "1")


if __name__ == "__main__":
    main(sys.argv[1])
