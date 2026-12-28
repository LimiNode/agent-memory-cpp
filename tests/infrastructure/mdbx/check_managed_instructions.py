"""Fresh-process approved instruction and final handoff checks."""
from pathlib import Path
import queue
import subprocess
import sys
import tempfile
import threading
import uuid


def check(ok, detail):
    if not ok:
        raise RuntimeError(detail)


def scenario(binary, path):
    base = [binary, str(path), uuid.uuid4().hex]

    def expect(result, *command):
        # Text mode would hide a CRT expansion of LF beyond the approved byte budget.
        proc = subprocess.run([*base, *map(str, command)], capture_output=True, timeout=20)
        check(proc.returncode == 0 and proc.stdout == (result + "\n").encode("utf-8"),
              (command, result, proc.stdout, proc.stderr))

    def grant(result, consumer, old, document, block, profile):
        expect(result, "publisher", "approve", consumer, old, document, block, profile)

    builder = "Build policy\n\nUse C++17. Verify the installed SDK.\n\nFor builder."
    reviewer = "Build policy\n\nUse C++17."
    ok = "Handoff builder document=1 block=2 profile=2 sequence="
    pinned = "Handoff reviewer document=0 block=1 profile=1 sequence="
    expect("Prepared", "publisher", "init")
    expect("Denied", "builder", "deliver", "builder", 200, 0)
    expect("Denied", "builder", "approve", "builder", 0, 0, 1, 1)
    grant("Unavailable", "builder", 0, 99, 1, 1)
    grant("Unavailable", "builder", 0, 0, 1, 99)
    grant("WrongControl", "builder", 0, 1, 1, 1)
    # Profile 3 compiles an identical quote under a different block ID.
    grant("RequiredMissing", "builder", 0, 0, 1, 3)
    grant("Approved", "reviewer", 0, 0, 1, 1)
    grant("Approved", "builder", 0, 1, 2, 2)
    grant("Conflict", "builder", 0, 0, 1, 1)
    expect("Denied", "builder", "deliver", "reviewer", 200, 1)
    expect("Conflict", "builder", "deliver", "builder", 200, 0)
    expect("CompileRefused", "builder", "deliver", "builder", 200, 1, "missing")
    budget = len(builder.encode("utf-8"))
    expect("BudgetExceeded", "builder", "deliver", "builder", budget - 1, 1)
    expect("Changed", "reviewer", "deliver", "reviewer", 200, 1, "trim")
    expect(ok + "1\n" + builder, "builder", "deliver", "builder", budget, 1)
    expect(pinned + "1\n" + reviewer, "reviewer", "deliver", "reviewer", len(reviewer), 1)
    print("PASS exact versions, hidden control and decoy, stale grant, missing input, trim, byte budget")

    # A separate publisher revokes the exact grant after rendering, before handoff.
    child = subprocess.Popen([*base, "builder", "deliver", "builder", "200", "1", "barrier"],
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                             encoding="utf-8", errors="replace")
    try:
        signal = queue.Queue()
        threading.Thread(target=lambda: signal.put(child.stdout.readline()), daemon=True).start()
        check(signal.get(timeout=20) == "ready\n", "delivery was not paused")
        expect("Revoked", "publisher", "revoke", "builder", 1)
        out, err = child.communicate(input="go\n", timeout=20)
        check(child.returncode == 0 and out == "Conflict\n", (out, err))
    finally:
        if child.poll() is None:
            child.kill()
            child.communicate()
    expect("Denied", "builder", "deliver", "builder", 200, 2)
    expect(pinned + "2\n" + reviewer, "reviewer", "deliver", "reviewer", 200, 1)
    grant("Approved", "builder", 2, 1, 2, 2)
    expect(ok + "2\n" + builder, "builder", "deliver", "builder", 200, 3)
    grant("Approved", "reviewer", 1, 1, 2, 1)
    expect("Conflict", "reviewer", "deliver", "reviewer", 200, 1)
    expect("Handoff reviewer document=1 block=2 profile=1 sequence=3\n" +
           reviewer + " Verify the installed SDK.", "reviewer", "deliver", "reviewer", 200, 2)
    expect(ok + "3\n" + builder, "builder", "deliver", "builder", 200, 3)
    print("PASS independent pins, revoke during handoff, no partial output or false receipt, reapproval")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="instructions ") as root:
        scenario(str(Path(sys.argv[1]).resolve(strict=True)), Path(root) / "project.mdbx")
