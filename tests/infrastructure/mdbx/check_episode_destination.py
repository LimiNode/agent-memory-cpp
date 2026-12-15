#!/usr/bin/env python3
"""Exercise exception, process exit and lost acknowledgement on a disposable destination."""
from pathlib import Path
import subprocess
import sys
import tempfile


def main(executable: str) -> None:
    with tempfile.TemporaryDirectory(prefix="am-episode-destination-") as directory:
        root = Path(directory)
        (root / "episode-test.marker").touch()

        def run(mode, *args, expected=0):
            child = subprocess.run([executable, mode, str(root), *args],
                                   capture_output=True, timeout=15)
            if child.returncode != expected:
                raise RuntimeError(f"{mode}: expected {expected}, got {child!r}")
            return child.stdout

        before = run("init")
        for stage in ("unit", "projection", "body", "manifest", "marker"):
            if run("throw", stage) != before or run("one") != before:
                raise RuntimeError(f"{stage} exception leaked a change")
            run("crash", stage, expected=42)
            if run("one") != before:
                raise RuntimeError(f"{stage} crash leaked a change")
        run("lost-ack", expected=43)
        after = run("two")
        if after == before or run("replay") != after or run("two") != after:
            raise RuntimeError("lost acknowledgement changed the published rows on retry")


if __name__ == "__main__":
    main(sys.argv[1])
