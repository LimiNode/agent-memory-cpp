#!/usr/bin/env python3
"""Build two exact revisions and qualify an installed OLD -> NEW MDBX replay.

The retained pre-numeric replay is historical evidence only and must be selected
explicitly with ``--allow-pre-numeric-baseline``. ``--verify-main-pin`` runs the
same fixture with unchanged library sources on the two audited mainline
dependency sets. Neither is migration proof. ``--post-numeric-upgrade``
currently exits unsuccessfully with a NOT_EXECUTED receipt: the historical
consumer does not exercise the numeric storage adapters. A CLI flag or a DBI
manifest is not runtime migration evidence. No existing database/output is
removed. Use a fresh artifact
directory each run. Build roots should be under the canonical checkout's
``.build/``, not a worktree.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import subprocess
from datetime import datetime, timezone
from pathlib import Path

OLD_COMMIT = "52004324bc0d2b07c3657245195db349dd391774"
AUDITED_OLD_EXTERNAL_TREE = "b949d6822582edc1f445837442b91aabf5093ac6"
AUDITED_NEW_EXTERNAL_TREE = "b816ddeccafa0375c15b977e71d4a36f6728f59f"
AUDITED_OLD_CONTAINERS = "4ab32b5eab3cdfce95d1a6c0f05f566019793ec4"
AUDITED_NEW_CONTAINERS = "c2a2326273a3d85f29283e2cd34942c7b8d72cbd"
DEPENDENCY_AUDIT_ID = "mdbxc-db-load-private-template-2026-11-20"
AUDITED_MERGED_EXTERNAL_TREE = "f5679c6faf286af65e637301aed320c4e433f918"
AUDITED_MERGED_CONTAINERS = "b28ce3a969ccde427e699cbb3ece74d35acc08c5"
MERGED_DEPENDENCY_AUDIT_ID = "mdbxc-335-336-merged-corrections-2026-11-27"
AUDITED_BACKUP_EXTERNAL_TREE = "825d3249fd5574ffac5138ef2c5515ef76f098d0"
AUDITED_OLD_PROVIDER = "fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f"
AUDITED_BACKUP_PROVIDER = "a032e40c1c06eaf695a163cfc32d4a01ffb8b26c"
BACKUP_DEPENDENCY_AUDIT_ID = "libmdbx-0.14.4-copy-2026-12-15"
MAIN_PIN_BASE = "1682c0be6d183244401bb4eb4c32e19796cb8b0d"
AUDITED_B2A_EXTERNAL_TREE = "40eb87a6726a55af9c2b4d312c6e9704f575cce5"
AUDITED_B2A_CONTAINERS = "c890f934634f60ff7f05d0638b773cffa091d36d"
B2A_HISTORICAL_AUDIT_ID = "mdbxc-361-historical-2026-12-24"
B2A_MAIN_PIN_AUDIT_ID = "mdbxc-361-main-pin-2026-12-24"
AUDITED_CHECKED_EXTERNAL_TREE = "2f874c384bfce4923386af8dbb3bfa6625c531cb"
AUDITED_CHECKED_CONTAINERS = "579c4c763ef9734a6ed554e7b90ee3b7c9052ca3"
CHECKED_HISTORICAL_AUDIT_ID = "mdbxc-368-historical-2026-12-26"
CHECKED_MAIN_PIN_AUDIT_ID = "mdbxc-368-main-pin-2026-12-26"


def git(source: Path, *args: str) -> str:
    return subprocess.check_output(["git", "-C", str(source), *args], text=True).strip()


def sha(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check_container_install(source: Path, prefix: Path) -> str:
    """Reject stale or mixed header-only dependencies before linking a consumer."""
    def inventory(root: Path) -> dict[str, str]:
        headers = root / "include/mdbx_containers"
        return {
            item.relative_to(headers).as_posix(): sha(item)
            for item in headers.rglob("*")
            if item.is_file() and item.suffix in {".hpp", ".ipp", ".h"}
        }

    expected = inventory(source)
    if not expected or inventory(prefix) != expected:
        raise RuntimeError("installed mdbx-containers headers differ from the selected source")
    return hashlib.sha256(json.dumps(expected, sort_keys=True).encode()).hexdigest()


def check_provider_install(source: Path, prefix: Path) -> str:
    """Reject mixed libmdbx headers before linking the consumer."""
    result = {}
    for name in ("mdbx.h", "mdbx.h++"):
        installed = prefix / "include" / name
        if not installed.is_file() or sha(source / name) != sha(installed):
            raise RuntimeError(f"installed libmdbx header differs: {name}")
        result[name] = sha(installed)
    return hashlib.sha256(json.dumps(result, sort_keys=True).encode()).hexdigest()


def check_package_selection(build: Path, name: str, prefix: Path) -> None:
    # mdbx-containers tries MDBX first, then mdbx. A case-insensitive
    # filesystem can resolve mdbxConfig.cmake on that first attempt.
    names = ("MDBX", "mdbx") if name == "mdbx" else (name,)
    lines = (build / "CMakeCache.txt").read_text(encoding="utf-8").splitlines()
    selected = None
    error = f"consumer did not select its own installed {name} package"
    for package in names:
        key = f"{package}_DIR:PATH="
        values = [line[len(key):] for line in lines if line.startswith(key)]
        if not values or values == [f"{package}_DIR-NOTFOUND"]:
            continue
        if len(values) != 1 or not Path(values[0]).is_absolute():
            raise RuntimeError(error)
        directory = Path(values[0]).resolve()
        if selected is not None and selected != directory:
            raise RuntimeError(error)
        selected = directory
    if selected is None or prefix.resolve() not in selected.parents:
        raise RuntimeError(error)


def audited_gitlinks(containers: str, provider: str) -> str:
    """Exact git ls-tree -z output, including links common to both endpoints."""
    return (
        "160000 commit 3f3429661187e4c24a490a0f148fc6bc89042b3d\thnswlib\0"
        f"160000 commit {provider}\tlibmdbx\0"
        f"160000 commit {containers}\tmdbx-containers\0"
        "160000 commit 009c67807670d16f8984c0534aef0e630e5465a4\tsimdcomp\0"
        "160000 commit f8745da6ff1ad1e7bab384bd1f9d742439278e99\tzstd\0"
    )


def audit_dependency_transition(
    old_tree: str, new_tree: str, old_entries: str, new_entries: str
) -> str:
    """Admit identical dependencies or an exact, directional dependency audit."""
    if old_tree == new_tree and old_entries == new_entries:
        return "identical-external-trees"
    audited_destinations = {
        AUDITED_NEW_EXTERNAL_TREE: (
            AUDITED_NEW_CONTAINERS, AUDITED_OLD_PROVIDER, DEPENDENCY_AUDIT_ID
        ),
        AUDITED_MERGED_EXTERNAL_TREE: (
            AUDITED_MERGED_CONTAINERS, AUDITED_OLD_PROVIDER, MERGED_DEPENDENCY_AUDIT_ID
        ),
        AUDITED_BACKUP_EXTERNAL_TREE: (
            AUDITED_MERGED_CONTAINERS, AUDITED_BACKUP_PROVIDER, BACKUP_DEPENDENCY_AUDIT_ID
        ),
        AUDITED_B2A_EXTERNAL_TREE: (
            AUDITED_B2A_CONTAINERS, AUDITED_BACKUP_PROVIDER, B2A_HISTORICAL_AUDIT_ID
        ),
        AUDITED_CHECKED_EXTERNAL_TREE: (
            AUDITED_CHECKED_CONTAINERS, AUDITED_BACKUP_PROVIDER, CHECKED_HISTORICAL_AUDIT_ID
        ),
    }
    if old_tree == AUDITED_OLD_EXTERNAL_TREE and new_tree in audited_destinations:
        containers, provider, audit_id = audited_destinations[new_tree]
        if (old_entries == audited_gitlinks(AUDITED_OLD_CONTAINERS, AUDITED_OLD_PROVIDER)
                and new_entries == audited_gitlinks(containers, provider)):
            return audit_id
    raise RuntimeError(
        "dependency pins differ; no explicit audit admits this exact external-tree transition"
    )


def audit_main_pin(old_tree: str, new_tree: str, old_entries: str, new_entries: str) -> str:
    """Only the mainline containers update, never a historical exception."""
    audited_destinations = {
        AUDITED_B2A_EXTERNAL_TREE: (AUDITED_B2A_CONTAINERS, B2A_MAIN_PIN_AUDIT_ID),
        AUDITED_CHECKED_EXTERNAL_TREE: (AUDITED_CHECKED_CONTAINERS, CHECKED_MAIN_PIN_AUDIT_ID),
    }
    if old_tree == AUDITED_BACKUP_EXTERNAL_TREE and new_tree in audited_destinations:
        containers, audit_id = audited_destinations[new_tree]
        if (old_entries == audited_gitlinks(AUDITED_MERGED_CONTAINERS, AUDITED_BACKUP_PROVIDER)
                and new_entries == audited_gitlinks(containers, AUDITED_BACKUP_PROVIDER)):
            return audit_id
    raise RuntimeError("no main pin audit admits this exact external-tree transition")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--old-source", required=True, type=Path)
    parser.add_argument("--new-source", required=True, type=Path)
    parser.add_argument("--new-commit", required=True)
    parser.add_argument(
        "--old-commit", default=OLD_COMMIT,
        help="Exact OLD revision expected by the selected evidence mode"
    )
    parser.add_argument("--build-root", required=True, type=Path)
    parser.add_argument("--artifacts", required=True, type=Path)
    parser.add_argument("--mingw", action="store_true", help="Use installed GCC/Ninja on Windows")
    parser.add_argument(
        "--allow-pre-numeric-baseline", action="store_true",
        help="Run the retained pre-numeric historical replay; never claim migration proof"
    )
    parser.add_argument(
        "--post-numeric-upgrade", action="store_true",
        help="Report NOT_EXECUTED until a real numeric OLD/NEW consumer is implemented"
    )
    parser.add_argument(
        "--verify-main-pin", action="store_true",
        help="Replay the exact-generation fixture across the audited mainline containers pin"
    )
    args = parser.parse_args()
    if sum((args.allow_pre_numeric_baseline, args.post_numeric_upgrade, args.verify_main_pin)) != 1:
        raise RuntimeError(
            "select exactly one evidence mode: --allow-pre-numeric-baseline, "
            "--verify-main-pin or --post-numeric-upgrade"
        )
    if args.post_numeric_upgrade:
        # Neither requested revisions, manifest text nor supplied files prove
        # that numeric DBIs were exercised by the historical consumer below.
        receipt = {
            "schema": "agent_memory.exact_generation_upgrade.v1",
            "created_utc": datetime.now(timezone.utc).isoformat(),
            "old_commit": args.old_commit, "new_commit": args.new_commit,
            "evidence_class": "NOT_EXECUTED",
            "migration_proof": False,
            "post_migration_upgrade_proof": False,
            "fresh_process_reopen": False,
            "logical_row_validation": [],
            "processes": [], "commands": [],
            "result": "NOT_EXECUTED",
            "reason": "No numeric OLD/NEW migration consumer has executed",
        }
        artifacts = args.artifacts.resolve()
        artifacts.mkdir(parents=True, exist_ok=True)
        with (artifacts / "receipt.json").open("x", encoding="utf-8") as output:
            json.dump(receipt, output, indent=2)
            output.write("\n")
        print("NOT_EXECUTED receipt:", artifacts / "receipt.json", flush=True)
        raise SystemExit(3)
    if args.allow_pre_numeric_baseline and args.old_commit != OLD_COMMIT:
        raise RuntimeError(
            "historical replay must use the pinned pre-numeric OLD revision"
        )
    if args.verify_main_pin and args.old_commit != MAIN_PIN_BASE:
        raise RuntimeError("main pin replay must use the audited main revision")
    old, new = args.old_source.resolve(), args.new_source.resolve()
    for source, expected in ((old, args.old_commit), (new, args.new_commit)):
        if git(source, "rev-parse", "HEAD") != expected:
            raise RuntimeError(f"revision mismatch: {source}")
        if git(source, "status", "--porcelain", "--untracked-files=normal"):
            raise RuntimeError(f"source must be clean for exact-revision proof: {source}")
    old_external_tree = git(old, "rev-parse", "HEAD:external")
    new_external_tree = git(new, "rev-parse", "HEAD:external")
    if args.verify_main_pin and git(old, "rev-parse", "HEAD:src") != git(new, "rev-parse", "HEAD:src"):
        raise RuntimeError("main pin replay requires unchanged library sources")
    audit = audit_main_pin if args.verify_main_pin else audit_dependency_transition
    dependency_audit_id = audit(
        old_external_tree, new_external_tree,
        git(old, "ls-tree", "-z", "HEAD:external"),
        git(new, "ls-tree", "-z", "HEAD:external"),
    )
    root, artifacts = args.build_root.resolve(), args.artifacts.resolve()
    artifacts.mkdir(parents=True, exist_ok=True)
    db, cas, snapshot = artifacts / "knowledge.mdbx", artifacts / "cas", artifacts / "canonical.snapshot"
    if db.exists() or snapshot.exists():
        raise RuntimeError("artifact database already exists; use a fresh artifact directory")
    root.mkdir(parents=True, exist_ok=True)
    flags = ["-DCMAKE_CXX_FLAGS=/EHsc /Zc:__cplusplus /DNOMINMAX /MP4"] if os.name == "nt" else []
    if args.mingw:
        if os.name != "nt":
            raise RuntimeError("--mingw requires Windows")
        flags = ["-G", "Ninja", "-DCMAKE_C_COMPILER=gcc", "-DCMAKE_CXX_COMPILER=g++", "-DCMAKE_CXX_FLAGS=-DNOMINMAX"]
    receipt = {
        "schema": "agent_memory.exact_generation_upgrade.v1",
        "created_utc": datetime.now(timezone.utc).isoformat(),
        "old_commit": args.old_commit, "new_commit": args.new_commit,
        "old_src_tree": git(old, "rev-parse", "HEAD:src"),
        "new_src_tree": git(new, "rev-parse", "HEAD:src"),
        "dependencies_tree": new_external_tree,
        "old_external_tree": old_external_tree,
        "new_external_tree": new_external_tree,
        "dependency_audit_id": dependency_audit_id,
        "platform": platform.platform(),
        "cmake": subprocess.check_output(["cmake", "--version"], text=True).splitlines()[0],
        "options": {"cxx_standard": 17, "mdbx": True, "json": False, "config": "Release", "extra_flags": flags},
        "canonical_format": "existing knowledge_unit.v1 / projection.v1; all preexisting DBI rows and CAS hashed",
        "derived_format": "exact_generation schema=1, completion=1, fp32-le-v1",
        "recipe": "SHA256(exact canonical primary_text UTF-8), first two unsigned bytes -> FP32",
        "purpose": "deterministic identity/lifecycle fixture, NOT semantic embeddings or ANN performance",
        "evidence_class": "MAIN_PIN_ONLY" if args.verify_main_pin else "HISTORICAL_ONLY",
        "migration_proof": False,
        "post_migration_upgrade_proof": False,
        "fresh_process_reopen": False,
        "logical_row_validation": [],
        "processes": [], "commands": [],
    }
    with (artifacts / "upgrade.log").open("w", encoding="utf-8") as log:
        def run(command: list[str], expected: int = 0, capture: bool = False) -> str:
            # CMake embeds -D paths in generated install scripts; Windows
            # backslashes there become escapes (for example \a). Use CMake paths.
            command = [str(x).replace("\\", "/") for x in command]
            receipt["commands"].append(command)
            print("RUN", subprocess.list2cmdline(command), flush=True)
            log.write("\n$ " + subprocess.list2cmdline(command) + "\n"); log.flush()
            result = subprocess.run(command, stdout=subprocess.PIPE if capture else log,
                                    stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace",
                                    timeout=120 if capture else None)
            output = result.stdout or ""
            if capture:
                log.write(output); print(output, end="", flush=True)
            log.flush()
            if result.returncode != expected:
                raise RuntimeError(f"exit {result.returncode}, expected {expected}; inspect {log.name}")
            return output

        def configure(source: Path, build: Path, options: list[str]) -> None:
            run(["cmake", "-S", source, "-B", build, "-DCMAKE_BUILD_TYPE=Release", *flags, *options])

        def build_install(build: Path, prefix: Path, target: str | None = None) -> None:
            run(["cmake", "--build", build, "--config", "Release", "--parallel", "4", *(["--target", target] if target else [])])
            run(["cmake", "--install", build, "--config", "Release", "--prefix", prefix])

        executables = {}
        for label, source in (("old", old), ("new", new)):
            # Use this side's exact headers and static provider. Cross the
            # version boundary only on disk, never within one executable.
            provider = source / "external/libmdbx"
            provider_pin = git(source, "rev-parse", "HEAD:external/libmdbx")
            if git(provider, "rev-parse", "HEAD") != provider_pin or git(provider, "status", "--porcelain"):
                raise RuntimeError(f"unmatched libmdbx checkout: {label}")
            receipt[f"{label}_libmdbx_commit"] = provider_pin
            provider_build = root / f"{label}-provider"
            dep_prefix = root / f"{label}-provider-prefix"
            configure(new / "packaging/test-dependencies/mdbx-provider", provider_build,
                      [f"-DMDBX_SOURCE_DIR={provider}"])
            build_install(provider_build, dep_prefix, "mdbx-static")
            receipt[f"{label}_libmdbx_headers_sha256"] = check_provider_install(provider, dep_prefix)

            containers = source / "external/mdbx-containers"
            pin = git(source, "rev-parse", "HEAD:external/mdbx-containers")
            if git(containers, "rev-parse", "HEAD") != pin or git(containers, "status", "--porcelain"):
                raise RuntimeError(f"unmatched mdbx-containers checkout: {label}")
            containers_build = root / f"{label}-containers"
            containers_prefix = root / f"{label}-containers-prefix"
            configure(containers, containers_build,
                      [f"-DCMAKE_PREFIX_PATH={dep_prefix}", "-DMDBXC_DEPS_MODE=SYSTEM",
                       "-DMDBXC_BUILD_TESTS=OFF", "-DMDBXC_BUILD_EXAMPLES=OFF",
                       "-DMDBXC_BUILD_BENCHMARKS=OFF", "-DMDBXC_USE_ASAN=OFF"])
            check_package_selection(containers_build, "mdbx", dep_prefix)
            build_install(containers_build, containers_prefix)
            receipt[f"{label}_containers_commit"] = pin
            receipt[f"{label}_containers_headers_sha256"] = check_container_install(
                containers, containers_prefix
            )
            prefix, build = root / f"{label}-prefix", root / f"{label}-library"
            configure(source, build,
                      ["-DAGENT_MEMORY_ENABLE_MDBX=ON", "-DAGENT_MEMORY_ENABLE_JSON=OFF",
                       "-DAGENT_MEMORY_BUILD_TESTS=OFF", "-DAGENT_MEMORY_BUILD_EXAMPLES=OFF",
                       "-DAGENT_MEMORY_BUILD_BENCHMARKS=OFF", "-DAGENT_MEMORY_BUILD_RESEARCH_TESTS=OFF",
                       f"-DAGENT_MEMORY_MDBX_CONTAINERS_SOURCE_DIR={containers}",
                       "-DAGENT_MEMORY_MDBX_DEPS_MODE=SYSTEM", f"-DCMAKE_PREFIX_PATH={dep_prefix}"])
            check_package_selection(build, "mdbx", dep_prefix)
            build_install(build, prefix)
            consumer = root / f"{label}-consumer"
            configure(new / "tests/installed-exact-generation", consumer,
                      [f"-DCMAKE_PREFIX_PATH={prefix};{containers_prefix};{dep_prefix}",
                       f"-DUPGRADE_NEW={'ON' if label == 'new' else 'OFF'}"])
            check_package_selection(consumer, "agent_memory", prefix)
            check_package_selection(consumer, "mdbx_containers", containers_prefix)
            check_package_selection(consumer, "mdbx", dep_prefix)
            run(["cmake", "--build", consumer, "--config", "Release", "--parallel", "4"])
            executable = consumer / ("exact_generation_upgrade.exe" if os.name == "nt" else "exact_generation_upgrade")
            if os.name == "nt" and not args.mingw:
                executable = consumer / "Release/exact_generation_upgrade.exe"
            executables[label] = executable
            receipt[f"{label}_executable_sha256"] = sha(executable)
            receipt[f"{label}_cmake_cache_sha256"] = sha(build / "CMakeCache.txt")
            receipt[f"{label}_toolchain"] = [line for line in (build / "CMakeCache.txt").read_text().splitlines()
                                            if any(line.startswith(key + ":") for key in
                                                   ("CMAKE_CXX_COMPILER", "CMAKE_GENERATOR", "CMAKE_CXX_FLAGS"))]
        for label, mode, expected in (("old", "create", 0), ("new", "upgrade", 0),
                                       ("new", "interrupt", 24), ("new", "verify", 0),
                                       ("new", "crash", 23), ("new", "verify", 0), ("old", "verify", 0)):
            output = run([executables[label], mode, db, cas, snapshot], expected, capture=True)
            receipt["processes"].append({"library": label, "mode": mode, "exit": expected, "output": output})
        for source, expected in ((old, args.old_commit), (new, args.new_commit)):
            if git(source, "rev-parse", "HEAD") != expected or git(source, "status", "--porcelain"):
                raise RuntimeError(f"source changed during upgrade proof: {source}")
        receipt["canonical_snapshot_sha256"] = sha(snapshot)
        receipt["canonical_snapshot"] = snapshot.read_text()
        receipt["fixture_source_sha256"] = sha(new / "tests/installed-exact-generation/consumer.cpp")
        receipt["fixture_helper_sha256"] = sha(new / "tests/infrastructure/mdbx/exact_generation_fixture.hpp")
        receipt["fresh_process_reopen"] = True
        receipt["result"] = "PASS"
        (artifacts / "receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
        print("PASS receipt:", artifacts / "receipt.json", flush=True)


if __name__ == "__main__":
    main()
