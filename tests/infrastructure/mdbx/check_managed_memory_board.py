"""Independent processes exercising the public C++17 board client on fresh files."""
import argparse
import os
from pathlib import Path
import queue
import subprocess
import tempfile
import threading
import uuid
from contextlib import contextmanager


def check(ok, detail):
    if not ok:
        raise RuntimeError(detail)


class Processes:
    def __init__(self, executable):
        self.binary = str(Path(executable).resolve(strict=True))
        self.count = 0

    @contextmanager
    def board(self):
        with tempfile.TemporaryDirectory(prefix="board ") as directory:
            self.path = str(Path(directory) / "доска 🗃.mdbx")
            self.incarnation = uuid.uuid4().hex
            self.expect("Published", "A", "init")
            yield

    def start(self, *args, fault="", incarnation=None):
        self.count += 1
        env = os.environ.copy()
        env["AM_BOARD_TEST_CHECKPOINT"] = fault
        return subprocess.Popen(
            [self.binary, self.path, incarnation or self.incarnation, *map(str, args)],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            text=True, encoding="utf-8", errors="replace", env=env)

    def finish(self, child, code=0):
        try:
            out, err = child.communicate(timeout=25)
        except subprocess.TimeoutExpired:
            child.kill()
            child.communicate()
            raise
        check(child.returncode == code, (child.args, child.returncode, out, err))
        return out.strip()

    def expect(self, result, *args, **kwargs):
        code = kwargs.pop("code", 0)
        actual = self.finish(self.start(*args, **kwargs), code)
        check(result == actual, (args, result, actual))
        return actual

    @contextmanager
    def paused(self, *commands):
        # A thread per pipe also works on Windows, where select() only accepts sockets.
        ready = queue.Queue()
        children = []
        try:
            for command in commands:
                child = self.start(*command, fault="barrier")
                children.append(child)
                threading.Thread(target=lambda p=child: ready.put(p.stdout.readline().strip()),
                                 daemon=True).start()
            for _ in children:
                check(ready.get(timeout=25) == "ready", ("barrier refused", commands))
            yield children
        finally:
            for child in children:
                if child.poll() is None:
                    child.kill()
                    child.communicate()

    def resume(self, children):
        for child in children:
            child.stdin.write("go\n")
            child.stdin.flush()
        return [self.finish(child) for child in children]


def assigned(actor="B", task="1", ordinal=2):
    return f"Assigned {task} owner={actor} document=0 block=1 ordinal={ordinal}"


def task_view(task="1", owner="B", source=1, document=0, block=1, progress=0, audit=1,
              text="Check retry receipts"):
    return (f"Task {task} owner={owner} source={source} document={document} block={block} "
            f"progress={progress} audit={audit} text={text}")


def recovery(p):
    original = ("B", "claim", "op:1", "1", 1, "build|sdk:17")
    with p.board():
        p.expect("BudgetExhausted", *original, fault="budget")
        p.expect("NoReceipt", "B", "resolve", "op:1")
        p.expect("", *original, fault="before", code=41)
        p.expect("NoReceipt", "B", "resolve", "op:1")
        p.expect(task_view(owner="-", audit=0), "A", "view", 1)
        p.expect("", *original, fault="lost", code=43)
        p.expect(assigned(), "B", "resolve", "op:1")
        p.expect("Recorded", "A", "note", "follow-up", 1)
        p.expect(assigned(), *original)
        p.expect("Conflict", *original[:-1], "different")
        p.expect("Conflict", "D", *original[1:])
        p.expect("Conflict", "B", "claim", "op:1", 2, 1, original[-1])
        p.expect("Denied", "D", "resolve", "op:1")
        p.expect("Denied", *original, fault="deny")
        p.expect("Denied", "B", "view", 1, fault="deny")
        p.expect("BudgetExhausted", *original, fault="budget")
        p.expect("Unavailable", "B", "resolve", "op:1", incarnation=uuid.uuid4().hex)
        p.expect(assigned(), "B", "resolve", "op:1")
        p.expect(task_view(audit=2), "A", "view", 1)
    print("PASS before write, lost ACK, exact replay after advance, changed request, access and budgets")


def review(p):
    with p.board():
        p.expect(assigned(), "B", "claim", "own", 1, 1, "sdk")
        p.expect("ReviewRequired", "B", "progress", "premature", 1, 0)
        p.expect("Denied", "B", "approve", "self", 1, 1, 0)
        p.expect("Approved", "C", "approve", "first", 1, 1, 0)
        p.expect("Denied", "D", "progress", "other", 1, 1)
        p.expect("NoChange", "A", "edit", "same", 1, 0, "Check retry receipts")
        p.expect("Recorded", "B", "progress", "step", 1, 1)
        p.expect("Published", "A", "edit", "sibling", 2, 0, "Test package")
        p.expect("Conflict", "A", "edit", "stale", 1, 0, "Check retry receipts")
        p.expect("Published", "A", "edit-status", "sibling")
        p.expect("Recorded", "B", "progress", "sibling", 1, 1)
        p.expect(task_view(progress=2), "B", "view", 1)
        with p.paused(("B", "progress", "in-flight", 1, 1)) as workers:
            p.expect("Published", "A", "edit", "correct", 1, 1, "Check failed retries")
            check(p.resume(workers) == ["Conflict"], "source changed between check and append")
        p.expect("ReviewRequired", "B", "progress", "obsolete", 1, 1)
        p.expect("Conflict", "C", "approve", "stale", 1, 1, 1)
        p.expect("Published", "A", "edit", "back", 1, 2, "Check retry receipts")
        p.expect("ReviewRequired", "B", "progress", "aba", 1, 1)
        p.expect("Approved", "C", "approve", "second", 1, 5, 1)
        p.expect("Recorded", "B", "progress", "current", 1, 2)
        with p.paused(("B", "progress", "revoking", 1, 2)) as workers:
            p.expect("Revoked", "C", "revoke", "withdraw", 1, 5, 2)
            check(p.resume(workers) == ["Conflict"], "revoked between check and append")
        p.expect("ReviewRequired", "B", "progress", "revoked", 1, 3)
        p.expect("Conflict", "C", "approve", "late", 1, 5, 2)
        p.expect("Denied", "B", "progress", "forbidden", 1, 3, fault="deny")
        p.expect(assigned(), "B", "claim", "own", 1, 1, "sdk")
        p.expect("Conflict", "B", "claim", "own", 1, 5, "sdk")
        p.expect(task_view(source=5, document=3, block=3, progress=3), "A", "view", 1)
    print("PASS exact review, sibling, correction, ABA, revocation and overlapping progress CAS")


def split(p):
    with p.board():
        p.expect(assigned(), "B", "claim", "own", 1, 1, "sdk")
        p.expect("Approved", "C", "approve", "first", 1, 1, 0)
        p.expect("", "A", "edit", "gap", 1, 0, "Inspect delivery", fault="split", code=42)
        p.expect("Unknown", "A", "edit-status", "gap")
        p.expect("Denied", "B", "inspect", "gap", 1)
        p.expect("Unknown prior=0 observed=1 block=2 text=Inspect delivery", "A", "inspect", "gap", 1)
        p.expect("Unknown", "B", "view", 1)
        p.expect("Unknown", "B", "overview")
        p.expect("Unknown", "B", "progress", "stale", 1, 1)
        p.expect("Unknown", "A", "edit", "retry", 1, 1, "Inspect delivery")
        p.expect("Denied", "B", "adopt", "adopt", 1, 1, "gap")
        p.expect("Conflict", "A", "adopt", "wrong", 1, 0, "gap")
        p.expect("Conflict", "A", "adopt", "wrong", 1, 1, "other")
        p.expect("Adopted", "A", "adopt", "explicit", 1, 1, "gap")
        p.expect("Unknown", "A", "edit-status", "gap")
        p.expect("ReviewRequired", "B", "progress", "old", 1, 1)
        p.expect("Approved", "C", "approve", "second", 1, 3, 1)
        p.expect("Recorded", "B", "progress", "new", 1, 2)
        p.expect(task_view(source=3, document=1, block=2, progress=1, text="Inspect delivery"),
                 "B", "view", 1)
    print("PASS canonical/receipt gap: Unknown, no automatic retry, explicit adoption and fresh review")


def overlap(p):
    with p.board():
        with p.paused(("B", "claim", "delayed", 1, 1, "sdk")) as writers:
            p.expect("Published", "A", "edit", "correct", 1, 0, "Inspect retry")
            check(p.resume(writers) == ["Conflict"], "assigned a stale source")
        p.expect("Conflict", "B", "resolve", "delayed")
        p.expect("Conflict", "B", "claim", "delayed", 1, 3, "sdk")
        p.expect("Assigned 1 owner=B document=1 block=2 ordinal=5", "B", "claim", "fresh", 1, 3, "sdk")
        with p.paused(("C", "approve", "waiting", 1, 3, 0)) as reviewers:
            p.expect("Published", "A", "edit", "again", 1, 1, "Inspect corrected retry")
            check(p.resume(reviewers) == ["Conflict"], "approved stale task")
        p.expect("ReviewRequired", "B", "progress", "stale", 1, 1)
        p.expect("Approved", "C", "approve", "latest", 1, 5, 0)
        with p.paused(("B", "progress", "allowed", 1, 1)) as workers:
            p.expect("Published", "A", "edit", "sibling", 2, 2, "Run client")
            check(p.resume(workers) == ["Recorded"], "sibling change blocked progress")
        p.expect("BudgetExhausted", "B", "progress", "budget", 1, 1, fault="budget")
        p.expect(task_view(source=5, document=2, block=3, progress=1, text="Inspect corrected retry"),
                 "A", "view", 1)
    print("PASS simultaneous edits with claim, review, progress, rebase and budget refusal")


def withdraw(p):
    with p.board():
        with p.paused(("B", "claim", "pending", 1, 1, "sdk")) as writers:
            p.expect("Withdrawn", "A", "withdraw", "block", "B")
            check(p.resume(writers) == ["Denied"], "claim ignored access withdrawal")
        p.expect(task_view(owner="-", audit=0), "A", "view", 1)
        p.expect(assigned("D", ordinal=3), "D", "claim", "own", 1, 1, "build")
        p.expect("Approved", "C", "approve", "accept", 1, 1, 0)
        with p.paused(("D", "progress", "active", 1, 1)) as workers:
            p.expect("Withdrawn", "A", "withdraw", "block-other", "D")
            check(p.resume(workers) == ["Conflict"], "progress ignored access withdrawal")
        p.expect("Denied", "D", "resolve", "own")
        p.expect("Denied", "D", "claim", "own", 1, 1, "build")
        p.expect("Denied", "D", "view", 1)
        p.expect(task_view(owner="D"), "C", "view", 1)
    print("PASS durable access withdrawal during claim and progress, no text on later replay")


def unicode_task(p):
    with p.board():
        title = "Проверить восстановление копии 🗃"
        p.expect("Published", "A", "edit", "правка", 1, 0, title)
        p.expect(task_view(owner="-", source=3, document=1, block=2, audit=0, text=title),
                 "B", "view", 1)
        claim = ("B", "claim", "заявка", 1, 3, "проверка 🗃")
        result = "Assigned 1 owner=B document=1 block=2 ordinal=4"
        p.expect(result, *claim)
        p.expect(result, "B", "resolve", "заявка")
        p.expect("Conflict", *claim[:-1], "проверка ??")
        p.expect(task_view(source=3, document=1, block=2, text=title), "A", "view", 1)
    print("PASS UTF-8 task, operation ID and claim bytes after reopen")


def overview(p, actor, previous=None, *, opened="1,2", available="-", mine="-", changed="-"):
    args = () if previous is None else (previous,)
    result = p.finish(p.start(actor, "overview", *args))
    state, sep, bookmark = result.partition(" bookmark=")
    expected = f"open={opened} available={available} mine={mine} changed={changed}"
    check(state == expected and sep and bookmark, (expected, result))
    return bookmark


def bookmarks(p):
    with p.board():
        start = overview(p, "B", available="1,2", changed="1,2")
        other = overview(p, "D", available="1,2", changed="1,2")
        check(overview(p, "B", start, available="1,2") == start, "reading was an event")
        p.expect("InvalidBookmark", "D", "overview", start)
        p.expect("InvalidBookmark", "B", "overview", start[:-1])
        p.expect("InvalidBookmark", "B", "overview", start[:-1] + "9")
        p.expect("Denied", "B", "overview", start, fault="deny")
        with p.paused(("B", "overview", start), ("D", "overview", other)) as readers:
            p.expect(assigned(), "B", "claim", "own", 1, 1, "private note")
            prefix = "open=1,2 available=1,2 mine=- changed=- bookmark="
            check(p.resume(readers) == [prefix + start, prefix + other], "mixed read cuts")
        claimed = overview(p, "B", start, available="2", mine="1", changed="1")
        overview(p, "D", other, available="2", changed="1")
        p.expect("Conflict", "D", "claim", "rejected", 1, 1, "other")
        check(overview(p, "B", claimed, available="2", mine="1") == claimed,
              "rejected claim changed a public bookmark")
        p.expect("Approved", "C", "approve", "accept", 1, 1, 0)
        seen = overview(p, "B", claimed, available="2", mine="1", changed="1")
        p.expect(assigned("D", 2, 5), "D", "claim", "second", 2, 1, "other")
        overview(p, "B", seen, mine="1", changed="2")
        overview(p, "D", other, mine="2", changed="1,2")
        p.expect("Withdrawn", "A", "withdraw", "block", "B")
        p.expect("Denied", "B", "overview", seen)
        p.expect("Denied", "B", "complete", "late", 1, 1)
    with p.board():
        p.expect("InvalidBookmark", "B", "overview", start)
        with p.paused(("B", "overview")) as readers:
            p.expect("Published", "A", "edit", "change", 2, 0, "Check the latest package")
            check(p.resume(readers) == ["Unknown"], "mixed content and journal versions")
    print("PASS independent read bookmarks, stable pinned views, shared and private changes, access")


def completion(p):
    with p.board():
        p.expect(assigned(), "B", "claim", "own", 1, 1, "sdk")
        p.expect("ReviewRequired", "B", "complete", "premature", 1, 0)
        p.expect("Approved", "C", "approve", "accept", 1, 1, 0)
        p.expect("Denied", "D", "complete", "other", 1, 1)
        original = overview(p, "B", available="2", mine="1", changed="1,2")
        with p.paused(("B", "progress", "active", 1, 1)) as workers:
            p.expect("", "B", "complete", "finish", 1, 1, fault="lost", code=43)
            check(p.resume(workers) == ["Conflict"], "continued after completion")
        closed = overview(p, "B", original, opened="2", available="2", changed="1")
        p.expect("BudgetExhausted", "B", "overview", original, fault="budget")
        p.expect("Closed", "B", "complete", "again", 1, 1)
        p.expect("Closed", "B", "progress", "after", 1, 1)
        p.expect(task_view(progress=1), "A", "view", 1)
        p.expect("Published", "A", "edit", "sibling", 2, 0, "Test package")
        sibling = overview(p, "B", closed, opened="2", available="2", changed="2")
        p.expect("Revoked", "C", "revoke", "after", 1, 1, 1)
        seen = overview(p, "B", sibling, opened="2", available="2", changed="1")
        p.expect("Published", "A", "edit", "correct", 1, 1, "Update instructions")
        p.expect("Published", "A", "edit", "aba", 1, 2, "Check retry receipts")
        overview(p, "B", seen, available="2", mine="1", changed="1")
        p.expect("ReviewRequired", "B", "complete", "finish", 1, 1)
        p.expect("Approved", "C", "approve", "current", 1, 5, 2)
        p.expect("ReviewRequired", "B", "complete", "stale", 1, 1)
        p.expect("Conflict", "B", "complete", "finish", 1, 3)
        with p.paused(("B", "complete", "pending", 1, 3)) as workers:
            p.expect("Published", "A", "edit", "again", 1, 3, "Inspect failover")
            check(p.resume(workers) == ["Conflict"], "completed a corrected task")
        p.expect("Approved", "C", "approve", "latest", 1, 7, 3)
        p.expect("Completed", "B", "complete", "latest", 1, 4)
        overview(p, "B", seen, opened="2", available="2", changed="1")
        p.expect("Assigned 2 owner=D document=1 block=2 ordinal=17",
                 "D", "claim", "second", 2, 3, "other")
        p.expect("Approved", "C", "approve", "second", 2, 3, 0)
        with p.paused(("D", "complete", "other", 2, 1)) as workers:
            p.expect("Recorded", "D", "progress", "active", 2, 1)
            check(p.resume(workers) == ["Conflict"], "failed to compare progress")
        with p.paused(("D", "complete", "second", 2, 1)) as workers:
            p.expect("NoChange", "A", "edit", "same", 2, 4, "Test package")
            check(p.resume(workers) == ["Completed"], "same text revoked completion")
        overview(p, "A", opened="-", changed="1,2")
    print("PASS exact closure, lost reply, concurrent progress, correction, ABA and re-review")


def capacity(p):
    with p.board():
        original = ("B", "claim", "own", 1, 1, "sdk")
        p.expect("ResourceLimit", "B", "claim", "big", 1, 1, "x" * 4097)
        p.expect("NoReceipt", "B", "resolve", "big")
        p.expect(assigned(), *original)
        for i in range(99):
            p.expect("Recorded", "A", "note", f"note-{i}", 1)
        p.expect("ResourceLimit", "A", "note", "overflow", 1)
        p.expect(assigned(), *original)
        p.expect(assigned("D", 2, 102), "D", "claim", "other", 2, 1, "check")
        p.expect(assigned("D", 2, 102), "D", "resolve", "other")
        p.expect(assigned(), "B", "resolve", "own")
        p.expect("Withdrawn", "A", "withdraw", "block", "B")
        p.expect("Denied", "B", "resolve", "own")
        p.expect(task_view(audit=100), "A", "view", 1)
    with p.board():
        for revision in range(49):
            p.expect("Published", "A", "edit", f"update-{revision}", 1, revision, f"text-{revision}")
        p.expect("ResourceLimit", "A", "edit", "overflow", 1, 49, "must not create an intent")
        p.expect(task_view(owner="-", source=99, document=49, block=50, audit=0, text="text-48"),
                 "A", "view", 1)
        p.expect("NoChange", "A", "edit", "same", 1, 49, "text-48")
    print("PASS bounded admission, exact replay, other task, withdrawal and no stranded intent")


def races(p, rounds):
    first = ("B", "claim", "first", 1, 1, "sdk")
    for kind, other in [("same", ("D", "claim", "second", 1, 1, "test")),
                        ("different", ("D", "claim", "second", 2, 1, "test")),
                        ("duplicate", first)]:
        for _ in range(rounds):
            with p.board():
                with p.paused(first, other) as children:
                    left, right = p.resume(children)
                if kind == "same":
                    check((left, right) in [(assigned(), "Conflict"), ("Conflict", assigned("D"))],
                          (kind, left, right))
                    owner = "B" if left == assigned() else "D"
                    loser = other if owner == "B" else first
                    p.expect("Conflict", loser[0], "claim", loser[2], 2, 1, "rebased")
                elif kind == "different":
                    check((left, right) in [(assigned(), assigned("D", 2, 3)),
                                             (assigned(ordinal=3), assigned("D", 2))], (kind, left, right))
                    owner = "B"
                    p.expect(task_view(2, "D", text="Run downstream client"), "A", "view", 2)
                else:
                    check(left == right == assigned(), (kind, left, right))
                    owner = "B"
                p.expect(left, "B", "resolve", "first")
                p.expect(right, other[0], "resolve", other[2])
                p.expect(task_view(owner=owner), "A", "view", 1)
        print(f"PASS {kind}: {rounds} synchronized pairs and reopen")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("client")
    parser.add_argument("--rounds", type=int, default=2)
    args = parser.parse_args()
    check(args.rounds >= 1, "expected at least one pair")
    processes = Processes(args.client)
    recovery(processes)
    review(processes)
    split(processes)
    overlap(processes)
    withdraw(processes)
    unicode_task(processes)
    bookmarks(processes)
    completion(processes)
    capacity(processes)
    races(processes, args.rounds)
    print(f"PASS {processes.count} child processes")
