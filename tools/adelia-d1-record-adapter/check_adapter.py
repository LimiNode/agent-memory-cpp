from pathlib import Path
import hashlib
import subprocess
import sys
import tempfile


def run(executable, mode, directory, expected=0):
    print("process", mode, "expected", expected, flush=True)
    result = subprocess.run([executable, mode, str(directory)], check=False, timeout=15)
    if result.returncode != expected:
        raise RuntimeError(f"{mode}: expected exit {expected}, got {result.returncode}")


def mixed_readers(current, previous, root):
    """Keep the original reader's interface; only current knows how to add the tail."""
    for writer, reader, label in ((previous, current, "old-new"), (current, previous, "new-old")):
        for phase, code in (("after", 77), ("ack-error", 0)):
            directory = root / (label + "-" + phase)
            directory.mkdir()
            (directory / "r3b-fixture.marker").write_text("agent-memory R3/B scratch\n", encoding="ascii")
            run(writer, "seed", directory)
            run(writer, phase, directory, expected=code)
            run(current, "advance", directory)
            image = directory / "r3b.mdbx"
            original = hashlib.sha256(image.read_bytes()).hexdigest()
            for exe, check in ((reader, "committed"), (current, "delayed")):
                run(exe, check, directory)
                if hashlib.sha256(image.read_bytes()).hexdigest() != original:
                    raise RuntimeError(f"{label} {phase} {check}: reconciliation changed the database")
            print("PASS", label, phase, original, flush=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="agent-memory-r3b-") as temporary:
        root = Path(temporary)
        if len(sys.argv) == 4 and sys.argv[2] == "--previous":
            mixed_readers(sys.argv[1], sys.argv[3], root)
            sys.exit(0)
        for case in ("budget", "aggregate", "parity", "before", "after", "ack-error", "late-exit", "late-ack"):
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
        for case, phase, code in (("late-exit", "after", 77), ("late-ack", "ack-error", 0)):
            directory = root / case
            run(sys.argv[1], "seed", directory)
            run(sys.argv[1], phase, directory, expected=code)
            run(sys.argv[1], "advance", directory)
            image = directory / "r3b.mdbx"
            before = hashlib.sha256(image.read_bytes()).digest()
            run(sys.argv[1], "delayed", directory)
            if hashlib.sha256(image.read_bytes()).digest() != before:
                raise RuntimeError("read-only reconciliation changed the database")
