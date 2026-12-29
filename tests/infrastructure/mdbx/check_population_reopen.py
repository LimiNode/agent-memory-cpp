"""Exercise committed boundaries and old backup images in separate processes."""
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

        # Both backup images predate a committed append in the source.
        source = Path(folder) / "source.db"
        subprocess.run([exe, "backup", source], timeout=120, check=True)
        subprocess.run([exe, "read", source], timeout=120, check=True)
        for mode in ("normal", "compact"):
            copy = source.with_suffix(".db." + mode)
            if not copy.is_file():
                raise RuntimeError(f"missing {mode} backup")
            subprocess.run([exe, "restore", copy], timeout=120, check=True)
            subprocess.run([exe, "rebuilt", copy], timeout=120, check=True)
            print(mode, "restore and rebuild")


if __name__ == "__main__":
    main(sys.argv[1])
