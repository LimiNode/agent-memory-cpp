from pathlib import Path
import subprocess
import sys
import tempfile


def run(executable, mode, directory, expected=0):
    result = subprocess.run([executable, mode, str(directory)], check=False, timeout=15)
    if result.returncode != expected:
        raise RuntimeError(f"{mode}: expected exit {expected}, got {result.returncode}")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="agent-memory-r3b-") as temporary:
        root = Path(temporary)
        for case in ("budget", "aggregate", "parity", "before", "after", "ack-error"):
            directory = root / case
            directory.mkdir()
            (directory / "r3b-fixture.marker").write_text("agent-memory R3/B scratch\n", encoding="ascii")
        if sys.argv[2:] == ["--aggregate-only"]:
            run(sys.argv[1], "aggregate", root / "aggregate")
            sys.exit(0)
        if sys.argv[2:]:
            raise RuntimeError("unknown fixture option")
        run(sys.argv[1], "budget", root / "budget")
        run(sys.argv[1], "aggregate", root / "aggregate")
        run(sys.argv[1], "parity", root / "parity")
        for phase, observed in (("before", "absent"), ("after", "committed")):
            run(sys.argv[1], "seed", root / phase)
            run(sys.argv[1], phase, root / phase, expected=77)
            run(sys.argv[1], observed, root / phase)
        run(sys.argv[1], "seed", root / "ack-error")
        run(sys.argv[1], "ack-error", root / "ack-error")
        run(sys.argv[1], "committed", root / "ack-error")
