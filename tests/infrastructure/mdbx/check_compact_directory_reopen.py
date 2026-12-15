"""One fresh database per unclean process exit; keep the approval out of MDBX."""
from pathlib import Path
import subprocess
import sys
import tempfile


def main(exe):
    with tempfile.TemporaryDirectory(prefix="compact_interruption_") as folder:
        for phase in ("stage", "certified", "active", "edited"):
            path = Path(folder) / (phase+".db")
            trial = subprocess.run([exe, phase, path], stdout=subprocess.PIPE, timeout=300)
            if trial.returncode != 42:
                raise RuntimeError(f"{phase} did not reach the interruption")
            expected = "absent" if phase in ("stage", "certified") else "read"
            if expected == "read" and trial.stdout.split()[0] != (b"2" if phase == "edited" else b"1"):
                raise RuntimeError("wrong generation")
            subprocess.run([exe, expected, path], input=trial.stdout, timeout=120, check=True)
            print(phase, expected)


if __name__ == "__main__":
    main(sys.argv[1])
