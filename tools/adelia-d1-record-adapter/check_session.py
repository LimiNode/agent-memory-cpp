from pathlib import Path
import subprocess
import sys
import tempfile


def run(executable, mode, directory, expected=0):
    result = subprocess.run([executable, mode, str(directory)], check=False, timeout=15)
    if result.returncode != expected:
        raise RuntimeError(f"{mode}: expected exit {expected}, got {result.returncode}")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="agent-memory-verified-session-") as temporary:
        for stage in ("before", "after"):
            directory = Path(temporary) / stage
            directory.mkdir()
            (directory / "session-fixture.marker").write_text(
                "agent-memory verified session fixture\n", encoding="ascii")
            run(sys.argv[1], "begin", directory)
            run(sys.argv[1], stage, directory, expected=77)
            if stage == "before":
                run(sys.argv[1], "resume", directory)
            run(sys.argv[1], "completed", directory)
            run(sys.argv[1], "compare", directory)
            run(sys.argv[1], "foreign", directory)
