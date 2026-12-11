#!/usr/bin/env python3
"""Run one record qualification executable with a distinct disposable MDBX root."""
import subprocess
import sys
import tempfile


with tempfile.TemporaryDirectory(prefix="am-record-characterization-") as temporary:
    result = subprocess.run([sys.argv[1], temporary], check=False, timeout=100)
    sys.exit(result.returncode)
