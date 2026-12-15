#!/usr/bin/env python3
"""Same-host, same-version, closed MDBX + retained CAS fixture. Not a portable backup API."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


DB = "cohabitation.mdbx"
PROFILE = "test.local-frozen-24.v1"


class Refused(Exception):
    """The staged copy must remain unpublished."""


def require(condition, reason):
    if not condition:
        raise Refused(reason)


def digest(path):
    with path.open("rb") as stream:
        result = hashlib.sha256()
        for chunk in iter(lambda: stream.read(65536), b""):
            result.update(chunk)
    return result.hexdigest()


def probe(exe, root, mode):
    child = subprocess.run([exe, mode, str(root)], capture_output=True, timeout=20, text=True)
    require(child.returncode == 0, f"{mode}: {child.stderr}")
    rows = [line.split() for line in child.stdout.splitlines() if line.startswith(("FRONTIER ", "TABLE ", "CAS "))]
    frontier = [r[1:] for r in rows if r[0] == "FRONTIER"]
    tables = [r[1:] for r in rows if r[0] == "TABLE"]
    objects = [r[1:] for r in rows if r[0] == "CAS"]
    require(len(frontier) == 1 and len(tables) == len({t[0] for t in tables}) == 24, "DBI inventory")
    require(len(objects) == len({a[1] for a in objects}) == 3, "binding inventory")
    return dict(frontier=frontier[0], tables=tables, objects=objects)


def verify_files(root, expected):
    # The paths are fixed by the trusted fixture. Never resolve a path from
    # a candidate-supplied manifest or copy MDBX lock/owner files.
    database = root / DB
    require(database.is_file() and database.stat().st_size == expected["length"] and
            digest(database) == expected["sha256"], "snapshot mismatch")
    wanted = set()
    for _, _, artifact_id, size in expected["snapshot"]["objects"]:
        algorithm, value = artifact_id.split(":")
        require(algorithm == "sha256" and len(value) == 64 and
                all(c in "0123456789abcdef" for c in value), "unknown artifact identity")
        path = root / "cas" / algorithm / value[:2] / (value + ".raw")
        require(path.is_file() and path.stat().st_size == int(size), "missing or wrong-size CAS")
        require(digest(path) == value, "wrong CAS digest")
        wanted.add(path)
    require(wanted == {p for p in (root / "cas").rglob("*") if p.is_file()}, "incomplete CAS closure")


def encode(manifest):
    return json.dumps(manifest, sort_keys=True, separators=(",", ":")).encode("ascii")


def copy_closed(source, target, manifest, interrupt=False):
    target.mkdir()
    shutil.copyfile(source / DB, target / DB)
    if interrupt:
        os._exit(47)
    shutil.copytree(source / "cas", target / "cas")
    verify_files(target, manifest)
    (target / "manifest.json").write_bytes(encode(manifest))


def restore(exe, backup, target, expected, inject=None):
    seal = backup / "manifest.json"
    require(not target.exists() and seal.is_file(), "unsealed backup")
    encoded = encode(expected)
    require(seal.stat().st_size == len(encoded) and seal.read_bytes() == encoded, "manifest mismatch")
    verify_files(backup, expected)
    # A staging path is never authoritative. Publish only after a new process
    # verified the exact logical rows, references and retained objects.
    stage = target.with_suffix(".stage")
    copy_closed(backup, stage, expected)
    (stage / ".fixture").touch()
    if inject:
        inject(stage)
    require(probe(exe, stage, "verify") == expected["snapshot"], "restored identity mismatch")
    stage.rename(target)


def exercise(exe, work):
    source, backup = work / "source", work / "backup"
    source.mkdir()
    (source / ".fixture").touch()
    initial = probe(exe, source, "seed")
    require(initial == probe(exe, source, "verify"), "unstable source")
    # All stores, host connection and subprocess have exited. Keep the
    # expected root independent of the copied media until validation.
    manifest = dict(profile=PROFILE, snapshot=initial, length=(source / DB).stat().st_size,
                    sha256=digest(source / DB))
    verify_files(source, manifest)
    copy_closed(source, backup, manifest)

    def rejected(name, candidate, why, inject=None):
        target = work / ("restore-" + name)
        try:
            restore(exe, candidate, target, manifest, inject)
        except Refused as failure:
            require(why in str(failure) and not target.exists(), f"{name}: {failure}")
        else:
            raise AssertionError(f"accepted {name}")

    partial = work / "interrupted"
    child = subprocess.run([sys.executable, __file__, "--interrupt", str(source), str(partial)], timeout=15)
    require(child.returncode == 47 and (partial / DB).is_file(), "interruption not exercised")
    rejected("interrupted", partial, "unsealed backup")

    def damage(name, mutate, reason):
        broken = work / name
        shutil.copytree(backup, broken)
        mutate(broken)
        rejected(name, broken, reason)

    def history(root):
        # The older document revision must be present even if @2 survived.
        _, _, artifact_id, _ = initial["objects"][1]
        return next((root / "cas").rglob(artifact_id[7:] + ".raw"))

    damage("missing", lambda root: history(root).unlink(), "missing or wrong-size CAS")
    damage("length", lambda root: history(root).write_bytes(b"short"), "missing or wrong-size CAS")
    damage("suffix", lambda root: history(root).write_bytes(history(root).read_bytes() + b"!"),
           "missing or wrong-size CAS")
    damage("corrupt", lambda root: history(root).write_bytes(b"!" * history(root).stat().st_size), "wrong CAS digest")
    damage("truncated", lambda root: (root / DB).write_bytes(b"short"), "snapshot mismatch")
    damage("mdbx-absent", lambda root: (root / DB).unlink(), "snapshot mismatch")
    damage("profile", lambda root: (root / "manifest.json").write_bytes(
        encode(dict(manifest, profile="other"))), "manifest mismatch")
    damage("frontier", lambda root: (root / "manifest.json").write_bytes(
        encode(dict(manifest, snapshot=dict(initial, frontier=initial["frontier"][:-1] + ["2"])))),
        "manifest mismatch")

    def corrupt_database(root):
        with (root / DB).open("r+b") as database:
            data = database.read(1)
            database.seek(0)
            database.write(bytes([data[0] ^ 1]))

    damage("changed-page", corrupt_database, "snapshot mismatch")

    def swap_binding(stage):
        changed = subprocess.run([exe, "misbind", str(stage)], timeout=15)
        require(changed.returncode == 0, "could not stage mismatched binding")

    rejected("binding", backup, "document revision lost its exact artifact binding", swap_binding)
    target = work / "accepted"
    restore(exe, backup, target, manifest)
    require(probe(exe, target, "verify") == initial, "reopen changed restored evidence")
    without = probe(exe, target, "evict")
    require(without != initial and without["frontier"] == initial["frontier"], "eviction not exercised")
    require(probe(exe, target, "rebuild") == initial, "rebuild changed history")
    require(probe(exe, target, "verify") == initial, "rebuild did not persist")
    verify_files(source, manifest)
    verify_files(backup, manifest)
    print("verified cold snapshot, 24 table digests, 3 retained objects and 11 refusals; rebuilt Summary")


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "--interrupt":
        copy_closed(Path(sys.argv[2]), Path(sys.argv[3]), None, interrupt=True)
    else:
        with tempfile.TemporaryDirectory(prefix="am-cold-") as directory:
            exercise(sys.argv[1], Path(directory))
