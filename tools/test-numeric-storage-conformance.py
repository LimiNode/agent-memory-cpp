#!/usr/bin/env python3
"""Reject unrelated native failures while admitting prefixed MDBX logging."""
import importlib.util
import os
from pathlib import Path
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
            marker.write_text("gitdir: C:/repo/.git/worktrees/native\n", encoding="utf-8")
            self.assertEqual(
                DRIVER.translate_gitdir("C:/repo/.git/worktrees/native", wsl=False),
                "C:/repo/.git/worktrees/native",
            )
            expected = "/mnt/c/repo/.git/worktrees/native" if DRIVER.running_under_wsl() \
                else "C:/repo/.git/worktrees/native"
            self.assertEqual(DRIVER.git_environment(source)["GIT_DIR"].replace("\\", "/"), expected)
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

    def test_invalid_marker_is_preserved_for_git_to_reject(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory)
            (source / ".git").write_text("gitdir: Z:/does/not/exist\n", encoding="utf-8")
            environment = DRIVER.git_environment(source)
            expected = "/mnt/z/does/not/exist" if DRIVER.running_under_wsl() else "Z:/does/not/exist"
            self.assertEqual(environment["GIT_DIR"].replace("\\", "/"), expected)


if __name__ == "__main__":
    unittest.main()
