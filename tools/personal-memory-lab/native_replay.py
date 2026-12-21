"""Capture actual C++ replay and the matched lexical inputs without shell redirection."""

import argparse
import hashlib
import json
import subprocess
from pathlib import Path

from corpus import EVENTS, HERE, TASKS
from local_model import digest, encode
from native_queries import lines


def snapshots(log):
    """Validate PM1 fixture bindings against a writer-serialized C++ replay."""
    expected = {"initial": set(), "edited": {32}, "deleted": {32, 33}, "reopened": {32, 33}}
    data = {phase: {} for phase in expected}
    for line in log:
        if line.startswith("witness "):
            _, phase, i, *record = line.split()
            if int(i) in data[phase]:
                raise ValueError("duplicate observation")
            data[phase][int(i)] = record
    chats, actors, entries, units = {}, {}, set(), set()
    initial = data["initial"]
    for ev in EVENTS:
        unit, status, chat, entry, rev, state, actor, day, seen, body = initial[ev.id]
        chats.setdefault(ev.chat, len(chats) + 1)
        actors.setdefault(ev.account, len(actors) + 1)
        if (status != "current" or (chat, entry) in entries or unit in units
                or int(chat) != chats[ev.chat] or int(actor) != actors[ev.account]
                or int(day) != ev.day * 86400000000 or int(seen) != ev.seen * 86400000000
                or int(rev) != ev.rev or state != rev
                or hashlib.sha256(ev.text.encode()).hexdigest() != body):
            raise ValueError(f"mismatched PM1 witness {ev.id}")
        entries.add((chat, entry))
        units.add(unit)
    if len(initial) != len(EVENTS) or log[-1] != "pm1: PASS":
        raise ValueError("incomplete replay")
    for name, stale in expected.items():
        if data[name] != {i: [v[0], "stale"] if i in stale else v for i, v in initial.items()}:
            raise ValueError(f"unexpected withdrawal in {name}")
    return data


def capture_witnesses(binary, scratch, out):
    target = out / "witnesses.json"
    if target.exists():
        raise FileExistsError(target)
    source = HERE / "messages.tsv"
    run = subprocess.run([binary, source, scratch, "--witnesses"], stdout=subprocess.PIPE, check=True)
    log = run.stdout.decode().splitlines()
    data = snapshots(log)
    with target.open("xb") as file:
        file.write(encode(dict(binary=digest(binary), sources=digest(source), log=log)) + b"\n")
    print({k: sum(row[1] == "current" for row in v.values()) for k, v in data.items()})


def match_deliveries(root, calls):
    """After the independent scope audit: map delivered bytes to current roots."""
    ledger = json.loads((root / "witnesses.json").read_bytes())
    if ledger["sources"] != digest(HERE / "messages.tsv"):
        raise ValueError("input mismatch")
    states = snapshots(ledger["log"])
    plans, affected = {}, {k: [0, 0] for k in states}
    delivered = 0
    for r in calls:
        key = (r["id"], r["question"])
        q = TASKS[r["id"] - 1]
        lines = r["prompt"].split("Записи:\n", 1)[1].split("\nРеплика: ", 1)[0].splitlines()
        selected = set()
        for line, (chat, i, rev) in zip(lines, r["slots"]):
            source = EVENTS[i - 1]
            location = q.chat if r["arm"] == "moved" else source.chat
            suffix = line.encode()[-len(source.text.encode()):]
            actual = states["initial"][i]
            if (source.id != i or location != chat or rev != int(actual[5])
                    or hashlib.sha256(suffix).hexdigest() != actual[-1]):
                raise ValueError("unmatched delivery bytes")
            selected.add(i)
            delivered += 1
        if len(selected) != len(r["slots"]):
            raise ValueError("missing or duplicate delivery")
        if r["mode"] in ("plan", "free_plan"):
            plans[key] = selected
        lineage = selected | plans[key] if r["arm"] == "R5" else selected
        for phase, table in states.items():
            for idx, roots in enumerate((selected, lineage)):
                affected[phase][idx] += any(table[i][1] != "current" for i in roots)
    return dict(delivered=delivered, affected=affected)


def check(binary, scratch, out, copies=None, boundary=False, cached=False):
    source = out / "lexical.tsv"
    if not copies and not boundary and not cached:
        with source.open("x", encoding="utf-8", newline="\n") as file:
            for line in lines():
                print(line, file=file)
    if source.read_text(encoding="utf-8").splitlines() != list(lines()):
        raise ValueError("unmatched token stream")
    request = "--cached" if cached else "--boundary" if boundary else source
    command = [binary, HERE / "messages.tsv", scratch, request]
    if copies:
        command.append(str(copies))
    result = subprocess.run(command, check=True, stdout=subprocess.PIPE)
    payload = dict(binary=digest(binary), queries=digest(out / "lexical.tsv"),
                   sources=digest(HERE / "messages.tsv"), log=result.stdout.decode().splitlines())
    target = f"native-x{copies}.json" if copies else "native.json"
    if boundary or cached:
        target = "cached.json" if cached else "boundary.json"
        del payload["queries"]
    with (out / target).open("xb") as file:
        file.write(encode(payload) + b"\n")
    print(payload)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("binary", "scratch", "out"):
        parser.add_argument(name, type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--copies", type=int, choices=[1, 4, 16])
    mode.add_argument("--boundary", action="store_true")
    mode.add_argument("--cached", action="store_true")
    mode.add_argument("--witnesses", action="store_true")
    args = parser.parse_args()
    if args.witnesses:
        capture_witnesses(args.binary, args.scratch, args.out)
    else:
        check(args.binary, args.scratch, args.out, args.copies, args.boundary, args.cached)
