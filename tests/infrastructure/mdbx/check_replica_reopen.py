#!/usr/bin/env python3
"""Offline, same-host evidence, not an Agent Memory sync profile or a transport."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from check_storage_foundation_restore import DB, Refused, digest, probe, require, verify_files


def exercise(am, relay, work):
    frozen, staged = work / "frozen", work / "staged"
    for folder in (frozen, staged):
        folder.mkdir()
        (folder / ".fixture").touch()
    full = probe(am, frozen, "seed")
    require(probe(am, frozen, "verify") == full, "unstable source")
    image = probe(am, frozen, "evict")
    require(image != full and image["frontier"] == full["frontier"] and image["objects"] == full["objects"],
            "eviction changed authoritative identity")
    changed = [a[0] for a, b in zip(image["tables"], full["tables"]) if a != b]
    require(changed == ["knowledge_unit_projections"], "non-local projection eviction")
    original = dict(snapshot=image, length=(frozen / DB).stat().st_size, sha256=digest(frozen / DB))
    verify_files(frozen, original)

    def step(mode, expected=0):
        child = subprocess.run([relay, mode], cwd=work, capture_output=True, timeout=30, text=True)
        require(child.returncode == expected, f"{mode}: {child.returncode}: {child.stderr}")
        if mode == "source-full":
            print(child.stdout.strip())

    step("initialize")
    step("publish-pre", 81)
    step("source-empty")
    step("publish-post", 82)
    step("source-full")
    step("apply-pre", 83)
    step("replica-empty")
    step("apply-post", 84)
    step("replica-full")
    step("replay")
    step("replica-full")
    step("extract")
    verify_files(frozen, original)

    def rejected(reason):
        try:
            probe(am, staged, "verify")
        except Refused as failure:
            require(reason in str(failure), f"unexpected refusal: {failure}")
        else:
            raise AssertionError(f"accepted: {reason}")

    rejected("retained document unavailable")
    # Transfer only the three retained files after checking source closure.
    shutil.copytree(frozen / "cas", staged / "cas", dirs_exist_ok=True)
    rejected("summary projection lost exact source")
    require(probe(am, staged, "rebuild") == full, "replica rebuild changed historical data")
    require(probe(am, staged, "verify") == full, "replica evidence did not persist")
    step("replica-full")
    verify_files(frozen, original)
    print("verified replica apply, exact replay, 24 table digests, 3 retained objects and Summary rebuild")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="am-replica-") as directory:
        exercise(str(Path(sys.argv[1]).resolve()), str(Path(sys.argv[2]).resolve()), Path(directory))
