#!/usr/bin/env python3
"""Fail-closed controls for the separate-process Current qualification runner."""

import contextlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

import run_current_screen as screen


class RunnerControls(unittest.TestCase):
    def test_refused_read_is_not_a_successful_timing_sample(self):
        with tempfile.TemporaryDirectory() as directory:
            receipt = Path(directory) / "refused.json"
            completed = subprocess.CompletedProcess([], 0, json.dumps({"refused": 1}), "")
            with mock.patch.object(screen.subprocess, "run", return_value=completed):
                with self.assertRaisesRegex(RuntimeError, "not successful performance samples"):
                    screen.invoke(Path("screen"), ["first"], receipt)
            self.assertEqual(json.loads(receipt.read_text())["result"]["refused"], 1)

    def test_nonzero_exit_preserves_diagnostic_receipt(self):
        with tempfile.TemporaryDirectory() as directory:
            receipt = Path(directory) / "failed.json"
            completed = subprocess.CompletedProcess([], 1, "", "oracle mismatch")
            with mock.patch.object(screen.subprocess, "run", return_value=completed):
                with self.assertRaisesRegex(RuntimeError, "screen refused/failed"):
                    screen.invoke(Path("screen"), ["verify"], receipt)
            self.assertEqual(json.loads(receipt.read_text())["stderr"], "oracle mismatch")

    def run_fixture(self, directory, verification, mutate_during_timing=False):
        directory = Path(directory)
        database = directory / "fixture.mdbx"
        executable = directory / "screen.exe"
        database.write_bytes(b"immutable-test-fixture")
        executable.write_bytes(b"test-executable")
        arguments = ["runner", "--exe", str(executable), "--database", str(database),
                     "--output", str(directory / "receipt"), "--source-commit", "test-only",
                     "--roots", "2", "--regime", "plain", "--fresh-processes", "1", "--repeats", "1"]
        calls = []

        def invoke(_executable, args, output):
            calls.append(args[0])
            if args[0] == "verify":
                result = verification(database)
            else:
                result = {"refused": 0, "open_ms": 1, "page": {"p95_ms": 2}}
                if args[0] == "query" and mutate_during_timing:
                    database.write_bytes(b"changed-during-timing")
            receipt = {"result": result}
            screen.write_new(output, receipt)
            return receipt

        with mock.patch.object(sys, "argv", arguments), mock.patch.object(screen, "invoke", side_effect=invoke):
            with contextlib.redirect_stdout(io.StringIO()):
                screen.main()
        return calls, directory / "receipt"

    def test_oracle_process_precedes_all_timed_processes(self):
        with tempfile.TemporaryDirectory() as directory:
            calls, receipt = self.run_fixture(directory, lambda _database: {"verified": True, "outside_timing": True})
            self.assertEqual(calls, ["verify", "query", "first"])
            self.assertTrue(json.loads((receipt / "summary.json").read_text())["eligible_successful_reads"])

    def test_failed_verification_never_starts_timing(self):
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaisesRegex(RuntimeError, "oracle verification did not succeed"):
                self.run_fixture(directory, lambda _database: {"verified": False, "outside_timing": True})
            self.assertFalse((Path(directory) / "receipt" / "warm-process.json").exists())

    def test_verification_must_not_change_database(self):
        def mutate(database):
            database.write_bytes(b"modified-fixture")
            return {"verified": True, "outside_timing": True}

        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaisesRegex(RuntimeError, "verification changed the database"):
                self.run_fixture(directory, mutate)
            self.assertFalse((Path(directory) / "receipt" / "warm-process.json").exists())

    def test_timing_must_not_change_verified_database(self):
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaisesRegex(RuntimeError, "timing changed the verified database"):
                self.run_fixture(directory, lambda _database: {"verified": True, "outside_timing": True}, True)
            self.assertFalse((Path(directory) / "receipt" / "summary.json").exists())

    def test_phase_profiler_cannot_produce_serving_gate_evidence(self):
        with tempfile.TemporaryDirectory() as directory:
            with mock.patch.dict(screen.os.environ, {"AGENT_MEMORY_PROFILE_CURRENT": "1"}):
                with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as rejected:
                    self.run_fixture(directory, lambda _database: {"verified": True, "outside_timing": True})
            self.assertEqual(rejected.exception.code, 2)
            self.assertFalse((Path(directory) / "receipt").exists())


if __name__ == "__main__":
    unittest.main()
