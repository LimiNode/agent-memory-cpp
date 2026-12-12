#!/usr/bin/env python3
"""Check fresh-only R2 format refusal using two independently built versions."""

from pathlib import Path
import subprocess
import sys
import tempfile


def run(executable: str, mode: str, directory: Path, expected: int = 0) -> str:
    process = subprocess.run(
        [executable, mode, str(directory)], capture_output=True, text=True, timeout=30
    )
    if process.returncode != expected:
        raise RuntimeError(f"{mode}: expected {expected}, got {process!r}")
    return (process.stdout if expected == 0 else process.stderr).strip()


def check(legacy: str, current: str) -> None:
    for writer, marker, other in (
            (legacy, "AMDR0001", current), (current, "AMDR0002", legacy)):
        with tempfile.TemporaryDirectory(prefix="am-record-version-test-") as temp:
            directory = Path(temp)
            (directory / "mdbx-record-test.marker").write_text(
                "temporary mdbx record store test\n", encoding="ascii"
            )
            run(writer, "init", directory)
            if run(writer, "writer-a", directory) != "committed":
                raise RuntimeError(f"{marker}: expected a nonempty profile")
            before = run(current, "snapshot", directory)
            if not before.startswith(marker) or len(before) != 8 + 64:
                raise RuntimeError(f"unexpected marker or snapshot: {before!r}")
            if other == current:
                run(other, "incompatible", directory)
            else:
                error = run(other, "verify", directory, expected=1)
                if "record profile validation refused" not in error:
                    raise RuntimeError(f"old reader did not report profile refusal: {error!r}")
            run(current, "already-exists", directory)
            if run(current, "snapshot", directory) != before:
                raise RuntimeError(f"{marker}: refused open/create changed the logical journal")
            if run(writer, "verify", directory) != "1":
                raise RuntimeError(f"{marker}: original reader failed after cross-version refusal")
            print(f"{marker}: cross-version refusal, unchanged logical rows, original reader reopen PASS")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("usage: check_record_profile_versions.py OLD_EXECUTABLE NEW_EXECUTABLE")
    check(sys.argv[1], sys.argv[2])
