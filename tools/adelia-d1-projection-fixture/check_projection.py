#!/usr/bin/env python3
"""Own the fixture root and separate D1 producer and projection processes."""
from hashlib import sha256
from pathlib import Path
import subprocess
import sys
import tempfile


def main(executable: str) -> None:
    def run(root: Path, mode: str, expected: str) -> None:
        completed = subprocess.run(
            [executable, mode, str(root)], capture_output=True, text=True, timeout=15)
        if completed.returncode != 0 or completed.stdout.strip() != expected:
            raise RuntimeError(f"expected {mode} to report {expected!r}, got {completed!r}")

    with tempfile.TemporaryDirectory(prefix="adelia-d1-projection-") as directory:
        root = Path(directory)
        (root / "projection-fixture.marker").write_text(
            "agent-memory synthetic D1 history fixture\n", encoding="ascii")
        run(root, "produce", "D1 committed")
        source = root / "history.d1"
        original_digest = sha256(source.read_bytes()).digest()
        for _ in range(2):
            run(root, "project", "D1 history verified and projected")
            if sha256(source.read_bytes()).digest() != original_digest:
                raise RuntimeError("projection changed the authoritative D1 log")


if __name__ == "__main__":
    main(sys.argv[1])
