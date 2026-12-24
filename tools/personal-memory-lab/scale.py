"""Directional scaling on synthetic replicas. No database or language model."""

import argparse
import time
from dataclasses import replace
from pathlib import Path

import psutil

from corpus import EVENTS, TASKS, frontier
from evaluate import dist
from lifecycle import Session
from local_model import encode
from view import View


def bench(operation, n):
    # Windows process CPU time is coarse for tiny operations.
    start = time.perf_counter_ns()
    operation()
    elapsed = max(1, time.perf_counter_ns() - start)
    n = max(n, min(50000, int(250000000 / elapsed)))
    samples = []
    before = time.process_time_ns()
    for _ in range(n):
        start = time.perf_counter_ns()
        operation()
        samples.append((time.perf_counter_ns() - start) / 1000)
    return dict(cpu_us=(time.process_time_ns() - before) / (1000 * n), **dist(samples))


def measure(copies, repeats):
    # Repeated topics deliberately stress a hot subject; not distinct users.
    q = replace(TASKS[52], day=1000 * copies)
    events = tuple(replace(e, id=e.id + 100 * i, day=e.day + 500 * i, seen=e.seen + 500 * i)
                   for i in range(copies) for e in EVENTS)
    visible = frontier(q, events)
    old = next(e for e in visible if e.id == 50)
    new = replace(old, rev=2, text="Мой кактус зовут Алмаз.")
    changed = tuple(new if e == old else e for e in visible)
    session = Session()
    first = session.get(q, events)
    sample = first.card(q.focus)
    updated = View(visible)
    updated.update(new)
    assert updated.sections == View(changed).sections
    target = View(visible)

    def toggle():
        event = target.by_source[old.id].source
        next_event = replace(new if event.rev % 2 else old, rev=event.rev + 1)
        target.update(next_event)
        target.card(q.focus)

    def remove_and_restore():
        target.drop(old.id)
        target.card(q.focus)
        target.update(old)
        target.card(q.focus)

    def warm():
        view = session.get(q, events)
        if view.card(q.focus) != sample:
            raise RuntimeError("cached result mismatch")

    def pack(f):
        return [*f.source.signature, f.source.author, f.subjects, f.topic, f.state,
                f.origin, f.quoted]

    return dict(copies=copies, total=len(events), authorized=len(visible),
                raw_utf8=sum(len(e.text.encode()) for e in visible),
                projections_json=len(encode([pack(f) for f in first.by_source.values()])),
                card_json=len(encode({k: list(map(pack, v)) for k, v in sample.items()})),
                view_items=len(first.by_source), card_items=sum(map(len, sample.values())),
                cold=bench(lambda: Session().get(q, events).card(q.focus), repeats),
                warm=bench(warm, repeats), local_change=bench(toggle, repeats),
                drop_restore=bench(remove_and_restore, repeats),
                card_only=bench(lambda: first.card(q.focus), repeats),
                rss=psutil.Process().memory_info().rss)



if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    parser.add_argument("--repeats", type=int, default=101)
    args = parser.parse_args()
    with args.out.open("xb") as file:
        for copies in (1, 10, 100):
            row = measure(copies, args.repeats)
            file.write(encode(row) + b"\n")
            print(row["total"], "cold/warm/update, us",
                  *(round(row[k]["p50"], 1) for k in ("cold", "warm", "local_change")))
