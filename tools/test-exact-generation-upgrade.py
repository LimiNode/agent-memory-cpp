#!/usr/bin/env python3
"""Negative controls: requested or forged evidence is not numeric execution."""
from __future__ import annotations

import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


SCRIPT = Path(__file__).with_name("run-exact-generation-upgrade.py")
SPEC = importlib.util.spec_from_file_location("exact_generation_upgrade", SCRIPT)
assert SPEC is not None and SPEC.loader is not None
UPGRADE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(UPGRADE)


class InstalledPairTest(unittest.TestCase):
    def test_header_inventory_rejects_mixed_and_stale_files(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            source, prefix = Path(tmp) / "source", Path(tmp) / "installed"
            for base in (source, prefix):
                headers = base / "include/mdbx_containers"
                headers.mkdir(parents=True)
                (headers / "Table.hpp").write_bytes(b"old")
            self.assertTrue(UPGRADE.check_container_install(source, prefix))
            (headers / "Table.hpp").write_bytes(b"new")
            with self.assertRaisesRegex(RuntimeError, "headers differ"):
                UPGRADE.check_container_install(source, prefix)
            (headers / "Table.hpp").write_bytes(b"old")
            (headers / "Extra.ipp").write_bytes(b"stale")
            with self.assertRaisesRegex(RuntimeError, "headers differ"):
                UPGRADE.check_container_install(source, prefix)

    def test_actual_provider_headers_must_match(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            source, prefix = Path(tmp) / "source", Path(tmp) / "installed"
            source.mkdir()
            (prefix / "include").mkdir(parents=True)
            for name in ("mdbx.h", "mdbx.h++"):
                (source / name).write_bytes(b"old")
                (prefix / "include" / name).write_bytes(b"old")
            self.assertTrue(UPGRADE.check_provider_install(source, prefix))
            for name in ("mdbx.h", "mdbx.h++"):
                header = prefix / "include" / name
                header.write_bytes(b"new")
                with self.assertRaisesRegex(RuntimeError, "libmdbx header differs"):
                    UPGRADE.check_provider_install(source, prefix)
                header.write_bytes(b"old")

    def test_package_cache_cannot_substitute_another_prefix(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            prefix = root / "old"
            cache = root / "CMakeCache.txt"
            line = "mdbx_containers_DIR:PATH="
            cache.write_text(f"{line}{prefix}/lib/cmake/mdbx_containers\n")
            UPGRADE.check_package_selection(root, "mdbx_containers", prefix)
            for value in ("", f"{line}{prefix}-new/lib/cmake/mdbx_containers\n"):
                cache.write_text(value)
                with self.assertRaisesRegex(RuntimeError, "own installed"):
                    UPGRADE.check_package_selection(root, "mdbx_containers", prefix)

    def test_provider_config_search_accepts_either_cmake_spelling(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            prefix = root / "installed"
            cache = root / "CMakeCache.txt"
            directory = (prefix / "lib/cmake/mdbx").as_posix()
            lower = f"mdbx_DIR:PATH={directory}\n"
            upper = f"MDBX_DIR:PATH={directory}\n"
            for value in (upper, lower, upper + lower, "MDBX_DIR:PATH=MDBX_DIR-NOTFOUND\n" + lower):
                with self.subTest(cache=value):
                    cache.write_text(value)
                    UPGRADE.check_package_selection(root, "mdbx", prefix)

    def test_provider_config_search_rejects_mixed_and_missing_packages(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            prefix = root / "installed"
            cache = root / "CMakeCache.txt"
            lower = f"mdbx_DIR:PATH={prefix}/lib/cmake/mdbx\n"
            foreign = f"MDBX_DIR:PATH={prefix}-new/lib/cmake/mdbx\n"
            for value in ("", "MDBX_DIR:PATH=MDBX_DIR-NOTFOUND\n", "MDBX_DIR:PATH=relative\n",
                          lower + "MDBX_DIR:PATH=\n", foreign,
                          lower + foreign, foreign + lower, lower + lower,
                          lower + f"MDBX_DIR:PATH={prefix}/alternate\n"):
                with self.subTest(cache=value):
                    cache.write_text(value)
                    with self.assertRaisesRegex(RuntimeError, "own installed"):
                        UPGRADE.check_package_selection(root, "mdbx", prefix)


class DependencyAuditTest(unittest.TestCase):
    OLD_TREE = "b949d6822582edc1f445837442b91aabf5093ac6"
    NEW_TREE = "b816ddeccafa0375c15b977e71d4a36f6728f59f"
    OLD_CONTAINERS = "4ab32b5eab3cdfce95d1a6c0f05f566019793ec4"
    NEW_CONTAINERS = "c2a2326273a3d85f29283e2cd34942c7b8d72cbd"
    MERGED_TREE = "f5679c6faf286af65e637301aed320c4e433f918"
    MERGED_CONTAINERS = "b28ce3a969ccde427e699cbb3ece74d35acc08c5"
    BACKUP_TREE = "825d3249fd5574ffac5138ef2c5515ef76f098d0"
    PROVIDER = "a032e40c1c06eaf695a163cfc32d4a01ffb8b26c"
    OLD_ENTRIES = "\0".join((
        "160000 commit 3f3429661187e4c24a490a0f148fc6bc89042b3d\thnswlib",
        "160000 commit fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f\tlibmdbx",
        f"160000 commit {OLD_CONTAINERS}\tmdbx-containers",
        "160000 commit 009c67807670d16f8984c0534aef0e630e5465a4\tsimdcomp",
        "160000 commit f8745da6ff1ad1e7bab384bd1f9d742439278e99\tzstd",
        "",
    ))
    NEW_ENTRIES = OLD_ENTRIES.replace(OLD_CONTAINERS, NEW_CONTAINERS)
    MERGED_ENTRIES = OLD_ENTRIES.replace(OLD_CONTAINERS, MERGED_CONTAINERS)
    BACKUP_ENTRIES = MERGED_ENTRIES.replace("fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f", PROVIDER)
    B2A_TREE = "40eb87a6726a55af9c2b4d312c6e9704f575cce5"
    B2A_CONTAINERS = "c890f934634f60ff7f05d0638b773cffa091d36d"
    B2A_ENTRIES = BACKUP_ENTRIES.replace(MERGED_CONTAINERS, B2A_CONTAINERS)
    CHECKED_TREE = "2f874c384bfce4923386af8dbb3bfa6625c531cb"
    CHECKED_CONTAINERS = "579c4c763ef9734a6ed554e7b90ee3b7c9052ca3"
    CHECKED_ENTRIES = BACKUP_ENTRIES.replace(MERGED_CONTAINERS, CHECKED_CONTAINERS)

    def test_checked_keys_exact_directions(self) -> None:
        for check, origin, before, mode in (
            (UPGRADE.audit_dependency_transition, self.OLD_TREE, self.OLD_ENTRIES, "historical"),
            (UPGRADE.audit_main_pin, self.BACKUP_TREE, self.BACKUP_ENTRIES, "main-pin"),
        ):
            with self.subTest(mode=mode):
                self.assertEqual(check(origin, self.CHECKED_TREE, before, self.CHECKED_ENTRIES),
                                 f"mdbxc-368-{mode}-2026-12-26")

    def test_checked_keys_reject_mixed_or_substituted_dependencies(self) -> None:
        target, rows = self.CHECKED_TREE, self.CHECKED_ENTRIES
        for check, origin, before, other, mixed in (
            (UPGRADE.audit_dependency_transition, self.OLD_TREE, self.OLD_ENTRIES,
             self.BACKUP_TREE, self.BACKUP_ENTRIES),
            (UPGRADE.audit_main_pin, self.BACKUP_TREE, self.BACKUP_ENTRIES,
             self.OLD_TREE, self.OLD_ENTRIES),
        ):
            for name, args in {
                "reverse": (target, origin, rows, before),
                "mixed": (other, target, mixed, rows),
                "incremental": (self.B2A_TREE, target, self.B2A_ENTRIES, rows),
                "wrong_tree": (origin, self.B2A_TREE, before, rows),
                "previous": (origin, target, before, self.B2A_ENTRIES),
                "pr_head": (origin, target, before, rows.replace(
                    self.CHECKED_CONTAINERS, "d0bddb46cd37797991a9a52f4e7353e9995fc188")),
                "nested_provider": (origin, target, before, rows.replace(
                    self.PROVIDER, "5315e9905b525a0a183b76fc787317c51076f944")),
                "other_gitlink": (origin, target, before, rows.replace("3f342966", "ffffffff")),
                "same_substitution": (origin, target, before.replace("3f342966", "ffffffff"),
                                      rows.replace("3f342966", "ffffffff")),
                "missing": (origin, target, before, rows.split("\0", 1)[1]),
            }.items():
                with self.subTest(audit=check.__name__, case=name), self.assertRaises(RuntimeError):
                    check(*args)

    def test_b2a_audits_use_distinct_exact_origins(self) -> None:
        target = self.B2A_TREE
        rows = self.B2A_ENTRIES
        self.assertEqual(UPGRADE.audit_dependency_transition(
            self.OLD_TREE, target, self.OLD_ENTRIES, rows
        ), "mdbxc-361-historical-2026-12-24")
        self.assertEqual(UPGRADE.audit_main_pin(
            self.BACKUP_TREE, target, self.BACKUP_ENTRIES, rows
        ), "mdbxc-361-main-pin-2026-12-24")
        with self.assertRaises(RuntimeError):
            UPGRADE.audit_dependency_transition(self.BACKUP_TREE, target, self.BACKUP_ENTRIES, rows)
        with self.assertRaises(RuntimeError):
            UPGRADE.audit_main_pin(self.OLD_TREE, target, self.OLD_ENTRIES, rows)

    def test_b2a_rejects_substitutions_in_both_modes(self) -> None:
        target = self.B2A_TREE
        rows = self.B2A_ENTRIES
        fields = rows.split("\0")
        wrong_headers = rows.replace(self.B2A_CONTAINERS, "13446204a8ee0aed5175a1a6835b9783b906c44d")
        for check, origin, before in (
            (UPGRADE.audit_dependency_transition, self.OLD_TREE, self.OLD_ENTRIES),
            (UPGRADE.audit_main_pin, self.BACKUP_TREE, self.BACKUP_ENTRIES),
        ):
            controls = {
                "reverse": (target, origin, rows, before),
                "wrong_origin": (self.MERGED_TREE, target, before, rows),
                "wrong_target": (origin, "f" * 40, before, rows),
                "not_merge": (origin, target, before, wrong_headers),
                "wrong_provider": (origin, target, before, rows.replace(self.PROVIDER, "e" * 40)),
                "old_draft": (origin, target, before, rows.replace(
                    self.B2A_CONTAINERS, "0ce676430043b8a41845fb2ea2495a1463faf8d8")),
                "extra": (origin, target, before, rows + "160000 commit " + "1" * 40 + "\textra\0"),
                "order": (origin, target, before, "\0".join([fields[1], fields[0], *fields[2:]])),
                "mode": (origin, target, before, rows.replace("160000", "100644", 1)),
                "missing": (origin, target, before, rows.replace(fields[2] + "\0", "")),
                "unrelated": (origin, target, before, rows.replace("hnswlib", "other")),
                "old_pin_missing": (origin, target, before.replace("libmdbx", "other"), rows),
            }
            for name, args in controls.items():
                with self.subTest(audit=check.__name__, case=name), self.assertRaises(RuntimeError):
                    check(*args)

    def test_pin_only_rejects_unchanged_or_substituted_provider(self) -> None:
        before = self.BACKUP_ENTRIES
        with self.assertRaises(RuntimeError):
            UPGRADE.audit_main_pin(self.BACKUP_TREE, self.BACKUP_TREE, before, before)
        with self.assertRaises(RuntimeError):
            UPGRADE.audit_main_pin(
                self.BACKUP_TREE, self.B2A_TREE, before.replace(self.PROVIDER, "1" * 40),
                self.B2A_ENTRIES.replace(self.PROVIDER, "1" * 40),
            )

    def test_exact_backup_provider_audit(self) -> None:
        self.assertEqual(UPGRADE.audit_dependency_transition(
            self.OLD_TREE, self.BACKUP_TREE, self.OLD_ENTRIES, self.BACKUP_ENTRIES
        ), "libmdbx-0.14.4-copy-2026-12-15")

    def test_backup_provider_audit_remains_directional(self) -> None:
        old, new = self.OLD_ENTRIES, self.BACKUP_ENTRIES
        extra = "160000 commit " + "3" * 40 + "\tunaudited\0"
        controls = {
            "reverse": (self.BACKUP_TREE, self.OLD_TREE, new, old),
            "incremental": (self.MERGED_TREE, self.BACKUP_TREE, self.MERGED_ENTRIES, new),
            "wrong_containers": (
                self.OLD_TREE, self.BACKUP_TREE, old,
                new.replace(self.MERGED_CONTAINERS, self.NEW_CONTAINERS),
            ),
            "substituted_old_pin": (
                self.OLD_TREE, self.BACKUP_TREE,
                old.replace("fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f", self.PROVIDER), new,
            ),
            "previous_pin": (self.OLD_TREE, self.BACKUP_TREE, old, self.MERGED_ENTRIES),
            "previous_tree": (self.OLD_TREE, self.MERGED_TREE, old, new),
            "wrong_origin": (self.NEW_TREE, self.BACKUP_TREE, old, new),
            "extra_entry": (self.OLD_TREE, self.BACKUP_TREE, old, new + extra),
            "mode": (self.OLD_TREE, self.BACKUP_TREE, old, new.replace("160000", "100644", 1)),
            "changed_provider": (
                self.OLD_TREE, self.BACKUP_TREE, old,
                new.replace(self.PROVIDER, "2" * 40)
            ),
        }
        for name, values in controls.items():
            with self.subTest(control=name), self.assertRaisesRegex(
                RuntimeError, "no explicit audit admits"
            ):
                UPGRADE.audit_dependency_transition(*values)

    def test_exact_directional_audit(self) -> None:
        self.assertEqual(UPGRADE.audit_dependency_transition(
            self.OLD_TREE, self.NEW_TREE, self.OLD_ENTRIES, self.NEW_ENTRIES
        ), "mdbxc-db-load-private-template-2026-11-20")

    def test_identical_dependencies_remain_supported(self) -> None:
        self.assertEqual(UPGRADE.audit_dependency_transition(
            self.OLD_TREE, self.OLD_TREE, self.OLD_ENTRIES, self.OLD_ENTRIES
        ), "identical-external-trees")

    def test_exact_merged_corrections_audit(self) -> None:
        self.assertEqual(UPGRADE.audit_dependency_transition(
            self.OLD_TREE, self.MERGED_TREE, self.OLD_ENTRIES, self.MERGED_ENTRIES
        ), "mdbxc-335-336-merged-corrections-2026-11-27")

    def test_merged_audit_does_not_admit_other_transitions(self) -> None:
        controls = {
            "wrong_pin": (self.OLD_TREE, self.MERGED_TREE, self.OLD_ENTRIES, self.NEW_ENTRIES),
            "wrong_tree": (self.OLD_TREE, self.NEW_TREE, self.OLD_ENTRIES, self.MERGED_ENTRIES),
            "reverse": (self.MERGED_TREE, self.OLD_TREE, self.MERGED_ENTRIES, self.OLD_ENTRIES),
            "incremental": (self.NEW_TREE, self.MERGED_TREE, self.NEW_ENTRIES, self.MERGED_ENTRIES),
            "changed_libmdbx": (
                self.OLD_TREE, self.MERGED_TREE, self.OLD_ENTRIES,
                self.MERGED_ENTRIES.replace("fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f", "1" * 40)
            ),
            "extra_entry": (
                self.OLD_TREE, self.MERGED_TREE, self.OLD_ENTRIES,
                self.MERGED_ENTRIES + "160000 commit " + "2" * 40 + "\tunaudited\0"
            ),
        }
        for name, values in controls.items():
            with self.subTest(control=name), self.assertRaisesRegex(
                RuntimeError, "no explicit audit admits"
            ):
                UPGRADE.audit_dependency_transition(*values)

    def test_unaudited_transitions_fail_closed(self) -> None:
        changed_libmdbx = self.NEW_ENTRIES.replace(
            "fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f", "1" * 40
        )
        changed_containers = self.NEW_ENTRIES.replace(self.NEW_CONTAINERS, "2" * 40)
        extra_entry = "160000 commit " + "3" * 40 + "\tunaudited\0"
        controls = {
            "libmdbx": (self.OLD_TREE, self.NEW_TREE, self.OLD_ENTRIES, changed_libmdbx),
            "containers": (self.OLD_TREE, self.NEW_TREE, self.OLD_ENTRIES, changed_containers),
            "reversed": (self.NEW_TREE, self.OLD_TREE, self.NEW_ENTRIES, self.OLD_ENTRIES),
            "extra_entry": (
                self.OLD_TREE, self.NEW_TREE, self.OLD_ENTRIES, self.NEW_ENTRIES + extra_entry
            ),
            "unknown_tree": (self.OLD_TREE, "4" * 40, self.OLD_ENTRIES, self.NEW_ENTRIES),
            "forged_identical_tree": (
                self.OLD_TREE, self.OLD_TREE, self.OLD_ENTRIES, changed_libmdbx
            ),
        }
        for name, values in controls.items():
            with self.subTest(control=name), self.assertRaisesRegex(
                RuntimeError, "no explicit audit admits"
            ):
                UPGRADE.audit_dependency_transition(*values)


class UpgradeEvidenceTest(unittest.TestCase):
    def test_main_pin_is_separate_from_history_and_numeric_upgrade(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for modes, reason in (
                (["--verify-main-pin"], "main pin replay must use"),
                (["--verify-main-pin", "--post-numeric-upgrade"], "select exactly one"),
                (["--verify-main-pin", "--allow-pre-numeric-baseline"], "select exactly one"),
                (["--allow-pre-numeric-baseline", "--old-commit", "1682c0be6d183244401bb4eb4c32e19796cb8b0d"],
                 "historical replay must use"),
            ):
                with self.subTest(modes=modes):
                    result = subprocess.run([
                        sys.executable, str(SCRIPT), *modes, "--old-source", tmp, "--new-source", tmp,
                        "--new-commit", "1" * 40, "--build-root", str(root / "build"),
                        "--artifacts", str(root / "output"),
                    ], capture_output=True, text=True, timeout=15)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn(reason, result.stderr)
                    self.assertFalse((root / "output").exists())
                    self.assertFalse((root / "build").exists())

    def test_numeric_gate_never_promotes_unexecuted_evidence(self) -> None:
        build_root = SCRIPT.resolve().parents[1] / ".build"
        build_root.mkdir(exist_ok=True)
        for control in ("cli_flag", "manifest_text", "forged_evidence"):
            with self.subTest(control=control), tempfile.TemporaryDirectory(
                prefix="upgrade-evidence-", dir=build_root
            ) as temporary:
                root = Path(temporary)
                source = root / "fake-source"
                source.mkdir()
                if control != "cli_flag":
                    (source / "guides").mkdir()
                    (source / "guides/dbi-manifest.yaml").write_text(
                        "knowledge_units_numeric_v1: POST_NUMERIC_UPGRADE\n",
                        encoding="utf-8",
                    )
                if control == "forged_evidence":
                    (source / "receipt.json").write_text(json.dumps({
                        "result": "PASS", "post_migration_upgrade_proof": True,
                        "fresh_process_reopen": True,
                        "logical_row_validation": ["counts", "no_reuse"],
                    }), encoding="utf-8")
                artifacts = root / "artifacts"
                result = subprocess.run([
                    sys.executable, str(SCRIPT), "--post-numeric-upgrade",
                    "--old-source", str(source), "--new-source", str(source),
                    "--old-commit", "1" * 40, "--new-commit", "2" * 40,
                    "--build-root", str(root / "build"),
                    "--artifacts", str(artifacts),
                ], capture_output=True, text=True, timeout=15)
                self.assertEqual(result.returncode, 3, result.stderr)
                receipt = json.loads((artifacts / "receipt.json").read_text(encoding="utf-8"))
                self.assertEqual(receipt["result"], "NOT_EXECUTED")
                self.assertEqual(receipt["evidence_class"], "NOT_EXECUTED")
                self.assertIs(receipt["migration_proof"], False)
                self.assertIs(receipt["post_migration_upgrade_proof"], False)
                self.assertIs(receipt["fresh_process_reopen"], False)
                self.assertEqual(receipt["logical_row_validation"], [])
                self.assertEqual(receipt["processes"], [])
                self.assertEqual(receipt["commands"], [])
                self.assertFalse((root / "build").exists())


if __name__ == "__main__":
    unittest.main()
