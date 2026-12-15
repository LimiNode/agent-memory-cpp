"""Exercise the selected MDBX provider in separate writer and reader processes."""

from pathlib import Path
import subprocess
import sys
import tempfile


def main(executable: str) -> None:
    program = Path(executable).resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="am-mdbx-backup-") as directory:
        for mode in ("write", "source", "compact", "normal"):
            subprocess.run([str(program), mode], cwd=directory, check=True)


if __name__ == "__main__":
    main(sys.argv[1])
