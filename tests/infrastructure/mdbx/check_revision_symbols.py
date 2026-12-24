"""Use separate processes and isolated copies; the native consumer checks the actual bytes."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


with tempfile.TemporaryDirectory(prefix="am-symbols-") as work:
    root = Path(work)
    original = root / "initial.mdbx"
    for mode in ("create", "check", "race", "conflict", "extend", "rollback",
                 "restore", "descriptor", "missing", "wrong-kind", "unpublished"):
        path = original if mode in ("create", "check") else root / (mode + ".mdbx")
        if mode not in ("create", "check", "race", "conflict"):
            shutil.copyfile(original, path)
        subprocess.run([sys.argv[1], str(path), mode], check=True)
