"""Exercise abrupt exits in independent, private 67-slot MDBX fixtures."""
from pathlib import Path
import subprocess
import sys
import tempfile


def main(probe, suffix):
    for cut, visible in (("stage", "partial"), ("pre-activate", "sealed"),
                         ("post-activate", "base"), ("pre-edit", "base"), ("post-edit", "changed")):
        with tempfile.TemporaryDirectory(dir=Path.cwd()) as cwd:
            result = subprocess.run([probe, "cut" + suffix, cut], cwd=cwd)
            if result.returncode != 72:
                raise RuntimeError(f"{cut}: expected explicit process cut, got {result.returncode}")
            subprocess.run([probe, "recover" + suffix, visible], cwd=cwd, check=True)
            other = "base" if visible == "changed" else "changed"
            wrong = subprocess.run([probe, "recover" + suffix, other], cwd=cwd, capture_output=True)
            if wrong.returncode != 1 or b"wrong recovered" not in wrong.stderr:
                raise RuntimeError(f"{cut}: wrong generation not rejected")
            print(cut + suffix, "->", visible)


if __name__ == "__main__":
    for suffix in ("", "-paired"):
        main(Path(sys.argv[1]).resolve(), suffix)
