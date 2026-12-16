"""Drive the table-only ownership fixture across contention and process death."""

import subprocess
import sys
import tempfile
from pathlib import Path


with tempfile.TemporaryDirectory(prefix="am-lease-") as directory:
    path = str(Path(directory) / "shared.mdbx")
    exe = sys.argv[1]
    with subprocess.Popen([exe, "crash", path], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          text=True) as holder:
        try:
            if holder.stdout.readline().strip() != "claimed":
                raise RuntimeError("owner failed to acquire its claim")
            subprocess.run([exe, "contender", path], check=True, timeout=15)
            holder.communicate("crash\n", timeout=15)
            if holder.returncode != 37:
                raise RuntimeError(f"unexpected crash exit: {holder.returncode}")
        finally:
            if holder.poll() is None:
                holder.kill()
    for mode in ("recover", "reopen"):
        subprocess.run([exe, mode, path], check=True, timeout=15)
