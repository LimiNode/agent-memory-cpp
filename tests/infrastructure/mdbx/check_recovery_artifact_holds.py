"""Exercise the isolated process-restart boundary of the R4 overlay."""

import subprocess
import sys
import tempfile


exe = sys.argv[1]
for stage in ("reservation", "cas", "catalog", "finalize", "release"):
    with tempfile.TemporaryDirectory(prefix="am-recovery-holds-") as temp:
        for mode, expected in (("crash", 91), ("replay", 0)):
            run = subprocess.run([exe, mode, stage, temp], timeout=30, capture_output=True, text=True)
            if run.returncode != expected:
                raise RuntimeError(f"{stage}/{mode}: expected {expected}, got {run.returncode}\n{run.stdout}{run.stderr}")
        print(f"{stage}: child terminated, fresh process reconciled")
