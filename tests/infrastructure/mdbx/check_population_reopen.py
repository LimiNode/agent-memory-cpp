"""Stop immediately at each committed boundary. Reopen using a fresh process."""
from pathlib import Path
import subprocess
import sys
import tempfile


def main(exe):
    with tempfile.TemporaryDirectory(prefix="coverage_interruption_") as folder:
        for phase, expected in (("bootstrap", "recover"), ("canonical", "catchup"),
                                ("advanced", "read"), ("fold", "read")):
            path = Path(folder) / (phase + ".db")
            trial = subprocess.run([exe, phase, path], timeout=300)
            if trial.returncode != 42:
                raise RuntimeError(f"{phase} did not reach the interruption")
            subprocess.run([exe, expected, path], timeout=120, check=True)
            print(phase, expected)


if __name__ == "__main__":
    main(sys.argv[1])
