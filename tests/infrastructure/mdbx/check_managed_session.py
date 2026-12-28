"""Reopen a bounded session. No real service, message transport or tool dispatch."""
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import uuid


def check(ok, detail):
    if not ok:
        raise RuntimeError(detail)


def service(database, incarnation, action):
    # A disposable service, independent of both MDBX and the reported tool output.
    with sqlite3.connect(database) as db:
        db.execute("CREATE TABLE IF NOT EXISTS effects (store TEXT, task TEXT, chat TEXT, "
                   "source TEXT, invocation TEXT, requested TEXT, allowed TEXT, attempt INTEGER, "
                   "result TEXT, observation INTEGER, outcome TEXT)")
        if action == "record":
            db.execute("INSERT INTO effects VALUES (?, 'task-1', 'workspace/1', '1@2', '2@1', "
                       "'test-request-all', 'test-allowed-sdk-only', 1, '3@1', 1, 'passed')",
                       (incarnation,))
        for store, task, chat, source, call, requested, allowed, attempt, result, obs, outcome in db.execute(
                "SELECT * FROM effects"):
            print(store, task, chat, f"message={source}", f"call={call}", f"request={requested}",
                  f"effective={allowed}", f"attempt={attempt}", f"result={result}",
                  f"observation=simulator/{obs}", f"outcome={outcome}")
    db.close()


def scenario(client, root):
    identity = uuid.uuid4().hex
    session = [client, str(root / "session.mdbx"), identity]
    simulator = [sys.executable, str(Path(__file__).resolve()), "--service",
                 str(root / "simulator.sqlite"), identity]

    def observe(action="inspect"):
        return subprocess.check_output([*simulator, action], text=True, timeout=20)

    def expect(result, actor, action, code=0, proof=""):
        proc = subprocess.run([*session, actor, action], capture_output=True, timeout=25,
                              input=proof.encode("utf-8"))
        output = proc.stdout.decode("utf-8").replace("\r\n", "\n")
        check(proc.returncode == code and output == (result + "\n" if result else ""),
              (actor, action, proc.returncode, result, proc.stdout, proc.stderr))

    task = "Test the installed SDK@2"
    worker = task + " | Private scratch note"
    requested = " | attempt=none report=none effect=Unknown next=Wait"
    pending = " | attempt=1 report=none effect=Unknown next=Wait"
    reported = " | attempt=1 report=Succeeded effect=Unknown next=Wait"
    verified = " | attempt=1 report=Succeeded effect=Confirmed next=Review"
    expect("Denied", "reviewer", "private")
    expect("Denied", "worker", "init")
    expect("Requested", "host", "init")
    expect(task + requested, "reviewer", "resume")
    expect(worker + requested, "worker", "resume")
    expect("Denied", "reviewer", "private")
    expect("Denied", "reviewer", "history")
    expect("Denied", "observer", "resume")
    expect("Denied", "host", "private")
    expect("Denied", "stranger", "resume")
    expect("BudgetExhausted", "worker", "limited")
    expect("Test the entire project@1 -> scope-correction@2", "host", "history")
    expect("Denied", "reviewer", "attempt")
    expect("Conflict", "host", "report")
    expect("", "host", "attempt-exit", 41)
    expect(task + pending, "reviewer", "resume")
    expect("Conflict", "host", "attempt")
    check(observe() == "", "request, attempt or resume had an external effect")
    expect("", "host", "report-exit", 42)
    expect(worker + pending, "worker", "resume")
    expect("RecoveredReport", "host", "report")
    expect(task + reported, "reviewer", "resume")
    expect("Unknown", "observer", "verify", proof=observe())
    expect("Conflict", "host", "report")
    check(observe() == "", "tool report unexpectedly affected simulator")
    print("PASS private scope, correction and exact history, attempt crash and response replay")

    # Only the test host performs the synthetic operation, once.
    receipt = observe("record")
    expect(worker + reported, "worker", "resume")
    expect("Denied", "worker", "verify", proof=receipt)
    for before, after in [(identity, uuid.uuid4().hex), ("task-1", "task-2"), ("workspace/1", "workspace/2"),
                          ("1@2", "1@1"), ("2@1", "2@2"), ("attempt=1", "attempt=2"), ("3@1", "3@2"),
                          ("request-all", "request-sdk"), ("sdk-only", "all"), ("simulator/1", "simulator/2"),
                          ("passed", "failed")]:
        check(before in receipt, before)
        expect("Unknown", "observer", "verify", proof=receipt.replace(before, after))
    expect("Unknown", "observer", "verify", proof=receipt.rstrip())
    expect("Unknown", "observer", "verify", proof=receipt + receipt)
    # A Windows text-mode pipe may treat SUB as EOF and hide the second record.
    for suffix in ("\x1a", "\x1a" + receipt, "\x00", "\n", "\r\n"):
        expect("Unknown", "observer", "verify", proof=receipt + suffix)
    for terminator in ("\r", "\r\r\n", "\r\n\x1a", "\r\n" + receipt):
        expect("Unknown", "observer", "verify", proof=receipt.rstrip("\n") + terminator)
    expect(task + reported, "reviewer", "resume")
    expect("Confirmed", "observer", "verify", proof=observe().replace("\n", "\r\n"))
    expect(task + verified, "reviewer", "resume")
    expect(worker + verified, "worker", "resume")
    expect("Conflict", "observer", "verify", proof=observe())
    expect("Revised", "host", "revise")
    expect("Test the relocated SDK@3 | attempt=1 report=Succeeded effect=Unknown "
           "prior-effect=Confirmed@2 next=Reconcile",
           "reviewer", "resume")
    expect("StaleTask", "host", "attempt")
    expect("Denied", "reviewer", "attempt")
    expect("Denied", "worker", "verify", proof=receipt)
    expect("StaleTask", "observer", "verify", proof=receipt)
    check(observe() == receipt and len(receipt.splitlines()) == 1, "duplicate simulator action")
    print("PASS independent simulator observation, historical evidence after change, no automatic dispatch")


if __name__ == "__main__":
    if sys.argv[1] == "--service":
        service(*sys.argv[2:])
    else:
        with tempfile.TemporaryDirectory(prefix="session ") as directory:
            scenario(str(Path(sys.argv[1]).resolve(strict=True)), Path(directory))
