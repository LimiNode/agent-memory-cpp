#!/usr/bin/env python3
"""Check cross-version refusal or same-profile R2 adapter compatibility."""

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


def check_same_profile(before: str, after: str) -> None:
    fingerprints = set()
    for writer, reader in ((before, after), (after, before)):
        with tempfile.TemporaryDirectory(prefix="am-record-adapter-test-") as temp:
            root = Path(temp)
            (root / "mdbx-record-test.marker").write_text(
                "temporary mdbx record store test\n", encoding="ascii"
            )
            run(writer, "init", root)
            initial = run(reader, "snapshot", root)
            if not initial.startswith("AMDR0002") or len(initial) != 72:
                raise RuntimeError("expected an initialized R2 profile")
            for mode, error in (("partial", 42), ("precommit", 43)):
                run(writer, mode, root, error)
                if run(reader, "verify", root) != "0" or run(reader, "snapshot", root) != initial:
                    raise RuntimeError(f"{mode}: rollback changed the initial journal")
            run(writer, "lost-ack", root, 44)
            stored = run(reader, "snapshot", root)
            if stored == initial or run(reader, "verify", root) != "1":
                raise RuntimeError("committed batch missing on reopen")
            if run(reader, "writer-a", root) != "conflict" or run(writer, "verify", root) != "1":
                raise RuntimeError("retry changed the original batch")
            if run(writer, "snapshot", root) != stored:
                raise RuntimeError("reopen or retry changed physical key/value bytes")
            fingerprints.add((initial, stored))
    if len(fingerprints) != 1:
        raise RuntimeError("cross-adapter table order, keys or values differ")
    print("AMDR0002 both directions: empty and committed fingerprints", *fingerprints.pop())


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "--same-profile":
        check_same_profile(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 3:
        check(sys.argv[1], sys.argv[2])
    else:
        raise SystemExit("usage: check_record_profile_versions.py [--same-profile] OLD_EXECUTABLE NEW_EXECUTABLE")
