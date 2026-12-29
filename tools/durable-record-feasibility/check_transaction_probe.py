#!/usr/bin/env python3
"""Use only owned temporary stores; each invocation opens in a fresh process."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import tempfile


def main(executable: str) -> None:
    def run(root: Path, mode: str, batch="a", code=0) -> str:
        completed = subprocess.run(
            [executable, mode, str(root), batch], capture_output=True, text=True, timeout=15)
        if completed.returncode != code:
            raise RuntimeError(f"{mode}: expected {code}, got {completed!r}")
        return completed.stdout.strip()

    def expect(actual, expected) -> None:
        if actual != expected:
            raise RuntimeError(f"expected {expected!r}, got {actual!r}")

    def start(root: Path) -> None:
        (root / "record-feasibility.marker").write_text(
            "agent-memory synthetic record transaction fixture\n", encoding="ascii")
        run(root, "init")

    with tempfile.TemporaryDirectory(prefix="agent-record-process-") as directory:
        root = Path(directory)
        start(root)
        expect(run(root, "stale-authority"), "conflict")
        expect(run(root, "inspect"), "empty")
        expect(run(root, "before-commit", code=41), "")
        expect(run(root, "inspect"), "empty")
        expect(run(root, "lost-ack", code=42), "")
        expect(run(root, "inspect"), "a")
        expect(run(root, "append"), "conflict")
        expect(run(root, "inspect"), "a")

    with tempfile.TemporaryDirectory(prefix="agent-record-race-") as directory:
        root = Path(directory)
        start(root)
        with ThreadPoolExecutor(max_workers=2) as pool:
            a = pool.submit(run, root, "append", "a")
            b = pool.submit(run, root, "append", "b")
            results = (a.result(), b.result())
        expect(sorted(results), ["committed", "conflict"])
        expect(run(root, "inspect"), "a" if results[0] == "committed" else "b")


if __name__ == "__main__":
    main(sys.argv[1])
