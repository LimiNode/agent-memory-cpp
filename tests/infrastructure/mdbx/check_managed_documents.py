"""Run a new C++17 consumer for each operation on one shared canonical document."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import tempfile


SOURCE = """# adr: Accept the change subject to conditions
- date: 2026-12-29
- condition: C++17 consumer passes
- rationale: Use one source of truth
- alternative: Duplicate snapshots
- consequences: Require a rebuild
- status: Proposed
- reason: Initial proposal
- successor: None
- risk-window: 2 < 5 & 9 > 7

# backlog: Open tasks
## restore: Check backup restore
- copy: Use an isolated copy
- verify: Verify history

## package: Build SDK
- install: Install package

# done: Completed tasks
# notes: Заметки
- locale: Пример UTF-8
"""


def check(value, detail):
    if not value:
        raise RuntimeError(detail)


def scenario(client, root):
    db = root / "проект 🗃.mdbx"
    source = root / "решение 🗃.md"

    def run(role, action, *args):
        # Windows MDBX diagnostics can use the system code page. Only the protocol
        # on stdout is UTF-8. Decode it on this thread so errors fail the test.
        process = subprocess.run([client, str(db), role, action, *map(str, args)], capture_output=True, timeout=15)
        check(process.returncode == 0, (action, args, process.returncode, process.stderr))
        return process.stdout.decode("utf-8").replace("\r\n", "\n").rstrip("\n")

    def expect(expected, role, action, *args):
        actual = run(role, action, *args)
        check(actual == expected, (role, action, args, expected, actual))

    def card(at="current"):
        return run("reader", "card", at)

    def fields(text):
        # Discard only the shared document revision. Retain all other references and bytes.
        return {s.split("@", 1)[0]: s for s in (row.split("/", 1)[1] for row in text.splitlines()[1:])}

    def changed(before, after, ids):
        left, right = fields(before), fields(after)
        actual = {key for key in left.keys() | right.keys() if left.get(key) != right.get(key)}
        check(actual == set(ids), (actual, left, right))

    expect("Denied", "stranger", "card", "current")
    expect("Denied", "reader", "import", source)
    for malformed in [b"## orphan: Bad\n", b"- orphan: Bad\n", b"no prefix\n",
                      SOURCE.encode() + b"- date: duplicate\n",
                      SOURCE.encode() + b"- condition-check: forged\n",
                      SOURCE.encode() + b"- extra: \x00\n", SOURCE.encode() + b"- extra: \xed\xa0\x80\n",
                      SOURCE.encode() + b"- extra: \xf4\x90\x80\x80\n", b"x" * 32769]:
        source.write_bytes(malformed)
        expect("Invalid", "editor", "import", source)
        check(not db.exists(), "rejected input created storage")
    source.write_bytes(SOURCE.replace("\n", "\r\n").encode())
    expect("Created@0", "editor", "import", source)
    expect("Conflict", "editor", "import", source)
    initial = card()
    check(initial.startswith("condition-check=Unchecked\nworkspace@0/adr@1 "), initial)
    expect("BudgetExceeded", "reader", "limited", "current")
    expect("NotFound", "reader", "card", 99)
    expect("Denied", "reader", "set", 0, "date", "tomorrow")
    expect("Denied", "editor", "review", 0)
    expect("Applied@1", "reviewer", "review", 0)
    reviewed = card()
    check("condition-check=Verified" in reviewed and "reviewer workspace@0/condition@1" in reviewed, reviewed)
    changed(initial, reviewed, {"condition-check"})
    expect("Invalid", "editor", "set", 1, "condition-check", "forged")
    expect("Applied workspace@2/date@2 pinned=workspace@1/date@1", "editor", "set", 1, "date", "2027-01-08")
    expect("Conflict", "editor", "set", 1, "date", "2026-12-29")
    expect("Conflict", "reviewer", "review", 1)
    dated = card()
    check("condition-check=Verified" in dated, dated)
    changed(reviewed, dated, {"date"})
    expect("NoChange workspace@2/date@2 pinned=workspace@2/date@2", "editor", "set", 2, "date", "2027-01-08")
    expect("Applied@3", "editor", "amend", 2, "Relocated SDK passes", "Also test relocation")
    amended = card()
    changed(dated, amended, {"condition", "reason"})
    check("condition-check=Historical" in amended and "reviewer workspace@0/condition@1" in amended, amended)
    expect("Conflict", "editor", "amend", 2, "Unwanted", "Must not leak into current")
    expect("Applied workspace@4/condition@3 pinned=workspace@3/condition@2",
           "editor", "set", 3, "condition", "C++17 consumer passes")
    check("condition-check=Historical" in card(), "A-B-A restored an old check")
    expect("Applied@5", "reviewer", "review", 4)
    restored = card()
    check("condition-check=Verified" in restored and "reviewer workspace@4/condition@3" in restored, restored)
    expect("Applied workspace@6/status@2 pinned=workspace@5/status@1", "editor", "set", 5, "status", "Superseded")
    status = card()
    changed(restored, status, {"status"})
    expect("Applied workspace@7/successor@2 pinned=workspace@6/successor@1",
           "editor", "set", 6, "successor", "ADR-8")
    superseded = card()
    changed(status, superseded, {"successor"})
    check([card(i) for i in [0, 1, 2, 3]] == [initial, reviewed, dated, amended], "lost history")
    print("PASS validated import, scoped edit, historical checks, condition ABA and selective ADR revision")

    expect("Applied@8", "editor", "insert", 7, "dry-run", "restore", "Try offline")
    before = run("reader", "list", 8, "restore")
    check(before.index("/dry-run@") < before.index("/copy@") < before.index("/verify@"), before)
    expect("Applied@9", "editor", "move", 8, "restore", "done")
    after = run("reader", "list", "current", "done")
    check("restore@2 parent=done" in after and "dry-run@1 parent=restore" in after, after)
    check("/restore@" not in run("reader", "list", "current", "backlog"), "duplicated task")
    expect("workspace@9/copy@1 parent=restore Use an isolated copy", "reader", "search", 9, "isolated")
    expect("Applied@10", "editor", "delete", 9, "dry-run")
    expect("InvalidEdit", "editor", "insert", 10, "dry-run", "restore", "Recycled")
    expect("NoMatches", "reader", "search", "current", "Try offline")
    expect("workspace@8/dry-run@1 parent=restore Try offline", "reader", "search", 8, "Try offline")
    expect("Invalid", "editor", "delete", 10, "condition")
    expect("Invalid", "editor", "move", 10, "restore", "adr")
    check(run("reader", "list", 8, "restore") == before and fields(card()) == fields(superseded),
          "list edit changed a decision or its history")
    print("PASS stable item identity, subtree order, delete without ID reuse and exact search")

    md = run("reader", "markdown", "current")
    html = run("reader", "html", "current")
    check(md == run("reader", "markdown", 10) and html == run("reader", "html", 10), "unstable rendering")
    check("Пример UTF-8" in md and "Пример UTF-8" in html and "2 &lt; 5 &amp; 9 &gt; 7" in html, html)
    check("# Completed tasks\n\n## Check backup restore" in md and "Try offline" not in md, md)
    check("workspace@10/" in card(), "rendering changed canonical state")
    with ThreadPoolExecutor(max_workers=2) as pool:
        results = list(pool.map(lambda value: run("editor", "set", 10, "date", value),
                                ["2027-01-09", "2027-01-10"]))
    check(sorted(results) == ["Applied workspace@11/date@3 pinned=workspace@10/date@2", "Conflict"], results)
    check("condition-check=Verified" in card() and run("reader", "markdown", 10) == md, "pinned view changed")
    print("PASS deterministic Markdown, escaped HTML, competing writers and immutable earlier views")
    expect("Applied@12", "editor", "insert", 11, "recheck", "backlog", "Review the package")
    expect("Applied@13", "editor", "insert", 12, "inspect", "recheck", "Inspect installed headers")
    expect("Applied@14", "editor", "move", 13, "recheck", "done")
    closed = run("reader", "list", "current", "done")
    check("recheck@2 parent=done" in closed and "inspect@1 parent=recheck" in closed and
          "restore@2 parent=done" in closed and "verify@1 parent=restore" in closed, closed)
    print("PASS added a task and closed its subtree without replacing earlier work")
    title = "Проверить восстановление копии 🗃"
    expect("Applied workspace@15/reason@3 pinned=workspace@14/reason@2",
           "editor", "set", 14, "reason", title)
    expect("workspace@15/reason@3 parent=adr " + title, "reader", "search", "current", title)
    expect("NoMatches", "reader", "search", 14, title)
    check(title in card() and title not in card(14), "UTF-8 revision lost on reopen")
    print("PASS UTF-8 CLI text, exact search and historical isolation")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="document ") as directory:
        scenario(str(Path(sys.argv[1]).resolve(strict=True)), Path(directory))
