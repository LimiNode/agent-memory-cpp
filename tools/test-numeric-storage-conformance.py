#!/usr/bin/env python3
"""Reject unrelated native failures while admitting prefixed MDBX logging."""
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock


SPEC = importlib.util.spec_from_file_location(
    "numeric_conformance", Path(__file__).with_name("run-numeric-storage-conformance.py"))
assert SPEC is not None and SPEC.loader is not None
DRIVER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(DRIVER)


class FailureDiagnostic(unittest.TestCase):
    def test_expected_check_is_required(self):
        with self.assertRaises(RuntimeError):
            DRIVER.require_failure_diagnostic("FAIL: unrelated failure\n", "")

    def test_fixture_failure_with_optional_mdbx_logging(self):
        for stderr in ("FAIL: canonical flat block row missing\n",
                       "dxb_set_readahead:20195 readahead ON 0..80\n"
                       "FAIL: canonical flat block row missing\n",
                       "diagnostic\r\nFAIL: canonical flat block row missing\r\n"):
            with self.subTest(stderr=stderr):
                DRIVER.require_failure_diagnostic(stderr, "missing")

    def test_unrelated_missing_or_ambiguous_failure_is_rejected(self):
        for stderr in ("", "dxb_set_readahead: readahead ON\n", "FAIL: \n",
                       "prefix FAIL: canonical flat block row missing\n",
                       "missing\nFAIL: unrelated failure\n",
                       "FAIL: canonical flat block row missing\nFAIL: another failure\n"):
            with self.subTest(stderr=stderr):
                with self.assertRaises(RuntimeError):
                    DRIVER.require_failure_diagnostic(stderr, "missing")


class GitMetadataResolution(unittest.TestCase):
    def test_inherited_git_environment_is_removed_for_normal_checkout(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory)
            (source / ".git").mkdir()
            with mock.patch.dict(os.environ, {
                "GIT_DIR": "/wrong/dir", "GIT_WORK_TREE": "/wrong/tree", "GIT_COMMON_DIR": "/wrong/common",
            }, clear=False):
                environment = DRIVER.git_environment(source)
            self.assertNotIn("GIT_DIR", environment)
            self.assertNotIn("GIT_WORK_TREE", environment)
            self.assertNotIn("GIT_COMMON_DIR", environment)

    def test_native_absolute_and_relative_worktree_markers(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "checkout"
            source.mkdir()
            marker = source / ".git"
            native = source.parent / "metadata" / "worktrees" / "native"
            marker.write_text(f"gitdir: {native.as_posix()}\n", encoding="utf-8")
            self.assertEqual(Path(DRIVER.git_environment(source)["GIT_DIR"]), native)
            relative = source / "relative"
            relative.mkdir()
            relative_marker = relative / ".git"
            relative_marker.write_text("gitdir: ../metadata/worktrees/relative\n", encoding="utf-8")
            self.assertEqual(
                Path(DRIVER.git_environment(relative)["GIT_DIR"]),
                (relative_marker.parent / "../metadata/worktrees/relative").resolve(),
            )

    def test_windows_marker_is_translated_only_for_wsl(self):
        self.assertEqual(
            DRIVER.translate_gitdir("E:/repo/.git/worktrees/linked", wsl=True),
            "/mnt/e/repo/.git/worktrees/linked",
        )
        self.assertEqual(
            DRIVER.translate_gitdir("E:/repo/.git/worktrees/linked", wsl=False),
            "E:/repo/.git/worktrees/linked",
        )

    @unittest.skipIf(os.name == "nt", "Generic POSIX path semantics")
    def test_foreign_drive_marker_is_rejected_before_starting_git(self):
        # WSL's Windows-mounted temp directory might not permit a literal
        # colon; use the POSIX temp filesystem for the generic POSIX control.
        with tempfile.TemporaryDirectory(dir="/tmp") as directory:
            source = Path(directory)
            marker = "Z:/repo/.git"
            (source / ".git").write_text(f"gitdir: {marker}\n", encoding="utf-8")
            for exists in (False, True):
                with self.subTest(relative_directory_exists=exists):
                    if exists:
                        (source / marker).mkdir(parents=True)
                    self.assertEqual((source / marker).is_dir(), exists)
                    with mock.patch.object(DRIVER, "running_under_wsl", return_value=False), \
                            mock.patch.object(DRIVER.subprocess, "check_output") as git:
                        with self.assertRaisesRegex(ValueError, "Windows worktree marker is unsupported"):
                            DRIVER.git_output(source, "rev-parse", "HEAD")
                        git.assert_not_called()

    def test_real_linked_worktree_uses_its_own_metadata_and_clears_overrides(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "repo"
            linked = Path(directory) / "linked"
            root.mkdir()
            # Setup writes must be confined to the fixture even when the
            # test process was launched with Git repository overrides.
            fixture_env = {key: value for key, value in os.environ.items()
                           if not key.upper().startswith("GIT_")}
            fixture_env.update(GIT_CONFIG_NOSYSTEM="1", GIT_CONFIG_GLOBAL=os.devnull)

            def git(*args):
                return subprocess.check_output(
                    ["git", *args], cwd=root, env=fixture_env, text=True).strip()
            git("init", "--quiet")
            git("config", "user.email", "qualification@example.test")
            git("config", "user.name", "qualification")
            (root / "marker.txt").write_text("linked-worktree\n", encoding="utf-8")
            git("add", "marker.txt")
            git("commit", "--quiet", "-m", "fixture")
            expected_head = git("rev-parse", "HEAD")
            git("worktree", "add", "--quiet", "--detach", str(linked))
            git("commit", "--quiet", "--allow-empty", "-m", "different checkout")
            self.assertNotEqual(git("rev-parse", "HEAD"), expected_head)
            with mock.patch.dict(os.environ, {
                "GIT_DIR": str(root / ".git"),
                "GIT_WORK_TREE": str(root),
                "GIT_COMMON_DIR": str(root / "wrong-common-dir"),
                "GIT_INDEX_FILE": str(root / "wrong-index"),
            }, clear=False):
                environment = DRIVER.git_environment(linked)
                self.assertNotEqual(environment.get("GIT_WORK_TREE"), str(root))
                self.assertNotIn("GIT_INDEX_FILE", environment)
                self.assertNotIn("GIT_COMMON_DIR", environment)
                self.assertEqual(DRIVER.git_output(linked, "rev-parse", "HEAD"), expected_head)
                self.assertEqual(DRIVER.git_output(linked, "status", "--porcelain"), "")
                (linked / "marker.txt").write_text("edited\n", encoding="utf-8")
                self.assertEqual(
                    DRIVER.git_output(linked, "status", "--porcelain"), "M marker.txt")


if __name__ == "__main__":
    unittest.main()
