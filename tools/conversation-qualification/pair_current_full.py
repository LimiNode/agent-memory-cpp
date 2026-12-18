#!/usr/bin/env python3
"""Alternate two independent, fully prechecked runs of run_current_full.py."""
import argparse
from contextlib import ExitStack, contextmanager
import json
import os
from pathlib import Path
import platform

from analyze_current_full import cases, analyze
from run_current_full import (Screen, COLD, SCALE, WARMUPS, WALKS, NORMAL, LARGE, WIDTHS,
                              digest, emit, filename, require)


@contextmanager
def directory(root):
    previous = Path.cwd()
    os.chdir(root)
    try:
        yield
    finally:
        os.chdir(previous)


def binaries(root):
    return {name: digest(root / "bin" / name) for name in (
        "current-control", "current-experiment", "current-large",
        "conversation-current-interval", "conversation-current-screen")}


def fixtures(root, workloads):
    return {filename(*case): digest(root / filename(*case)) for case in workloads}


def check(root, suffix, workloads):
    choices = binaries(root)
    before = fixtures(root, workloads)
    for name in ("limits" + suffix, "verify" + suffix, "controls"):
        path = root / (name + ".jsonl")
        raw = path.read_text().splitlines()
        require(json.loads(raw[0])["candidates"] == choices, "wrong executable in " + name)
        if name != "controls":
            require(json.loads(raw[1])["before"] == before, "wrong corpus in " + name)
        suite, body = cases(path)
        require(len(list(analyze(suite, body))) > 0, "missing prechecks")
    return choices, before


def compare(roots, large):
    workloads = LARGE if large else NORMAL
    trials = SCALE if large else COLD
    suffix = "-large" if large else ""
    name = "time" + suffix
    initial = [check(root, suffix, workloads) for root in roots]
    (programs, before), (second, other) = initial
    require(before == other and {k for k in programs if programs[k] != second[k]} ==
            {"current-experiment"}, "only current-experiment may vary")
    require(all(not (root / (name + ".jsonl")).exists() for root in roots), "fresh timing logs required")
    with ExitStack() as stack:
        runners = []
        for root, (choices, _) in zip(roots, initial):
            f = stack.enter_context((root / (name + ".jsonl")).open("x", encoding="utf-8"))
            emit(f, system=platform.platform(), affinity=sorted(os.sched_getaffinity(0)),
                 suite=name, candidates=choices, ordering="paired-alternating")
            emit(f, before=before)
            runners.append(Screen(root / "bin", f))
        for trial in range(trials):
            print(name, trial + 1, "/", trials, flush=True)
            for i in range(len(workloads)):
                case = workloads[(trial + i) % len(workloads)]
                for j in range(len(WIDTHS)):
                    width = WIDTHS[(trial + i + j) % len(WIDTHS)]
                    for step in (0, 1):
                        side = (trial + j + step) % 2
                        with directory(roots[side]):
                            runners[side].run(case, width, "cold", args=(0, 0, 1), trial=trial)
        for i, width in enumerate(WIDTHS):
            for j, case in enumerate(workloads):
                for step in (0, 1):
                    side = (i + j + step) % 2
                    with directory(roots[side]):
                        runners[side].run(case, width, "warm", args=(0, WARMUPS, WALKS))
                        runners[side].run(case, width, "memory", observe=True)
        for root, (choices, _), screen in zip(roots, initial, runners):
            after = fixtures(root, workloads)
            require(before == after and choices == binaries(root), "input drift")
            emit(screen.log, after=after)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("inputs", type=Path, nargs=2)
    p.add_argument("--large", action="store_true")
    args = p.parse_args()
    compare([v.resolve(strict=True) for v in args.inputs], args.large)
