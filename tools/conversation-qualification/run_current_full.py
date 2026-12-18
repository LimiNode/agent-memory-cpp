#!/usr/bin/env python3
"""Linux, synthetic data only. Run from a fresh directory, one suite at a time."""
import argparse
import json
import os
from pathlib import Path
import platform
import subprocess
import time

from measure_current import digest

NORMAL = [(2048, 8), (32768, 0)]
LARGE = [(65536, 0), (131072, 0)]
WIDTHS = (0, 1, 2, 4, 8)
COLD = 100
SCALE = 10
RACES = 10
WARMUPS = 10
WALKS = 100


def require(ok, detail):
    if not ok:
        raise RuntimeError(detail)


def filename(roots, edits):
    return f"{'edit8' if edits else 'plain'}{roots}.mdbx"


def execute(command, expected=0, observe=False):
    # The sampler is a separate, untimed arm, never used for latency claims.
    command = list(map(str, command))
    samples = []
    with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) as proc:
        if observe:
            status = Path(f"/proc/{proc.pid}/status")
            deadline = time.monotonic() + 90
            while proc.poll() is None:
                if time.monotonic() > deadline:
                    proc.kill()
                    raise RuntimeError(("memory probe timeout", command))
                try:
                    row = {"ns": time.monotonic_ns()}
                    for line in status.read_text().splitlines():
                        field, _, value = line.partition(":")
                        if field in ("VmRSS", "VmHWM", "RssAnon", "RssFile", "Threads"):
                            row[field] = int(value.strip().split()[0])
                    if "RssAnon" in row:
                        samples.append(row)
                except (FileNotFoundError, ProcessLookupError):
                    break
                time.sleep(.002)
        stdout, stderr = proc.communicate(timeout=7200)
    require(proc.returncode == expected, (command, proc.returncode, stderr[-1800:]))
    return {"cmd": [Path(command[0]).name, *command[1:]], "exit": proc.returncode,
            "data": [json.loads(v) for v in stdout.splitlines() if v.startswith("{")], "memory": samples}


def emit(log, **values):
    print(json.dumps(values, separators=(",", ":"), allow_nan=False), file=log, flush=True)


class Screen:
    def __init__(self, path, log):
        self.path = path
        self.log = log

    def raw(self, label, name, *args, expected=0, observe=False, **meta):
        result = execute([self.path / name, *args], expected, observe)
        emit(self.log, stage=label, **meta, **result)
        return result

    def run(self, case, width, stage, *, action="sample", profile=None, cache=None,
            budget=262144, args=(1, 0, 1), trial=0, observe=False, path=None):
        roots, edits = case
        profile = profile or ("scale" if case in LARGE else "extended")
        if cache is None:
            cache = 256 if profile == "scale" else 64
        exe = "current-experiment" if width or profile == "scale" else "current-control"
        return self.raw(stage, exe, action, path or filename(*case), roots, width, profile, cache,
                        budget, *args, roots=roots, edits=edits, lanes=width, trial=trial,
                        profile=profile, cache=cache, budget=budget, observe=observe)

    def seed(self, case):
        roots, edits = case
        db = filename(*case)
        require(not Path(db).exists() and not Path(db + "-lck").exists(), db)
        if case in LARGE:
            self.raw("build", "current-large", "create", db, roots)
        else:
            self.raw("build", "conversation-current-screen", "build", db, roots,
                     "edit8" if edits else "plain", 64)

    def verify(self, case):
        roots, edits = case
        db = filename(*case)
        if case in LARGE:
            self.raw("exact", "current-large", "verify", db, roots)
        else:
            result = self.raw("oracle", "conversation-current-screen", "verify", db, roots,
                              "edit8" if edits else "plain", 32, 1, 64, 0)["data"]
            require(len(result) == 1 and result[0]["verified"] and result[0]["roots"] == roots, case)
        for width in WIDTHS:
            result = self.run(case, width, "parity", action="verify", args=(edits,))["data"]
            require(len(result) == 1 and result[0]["verified"] == roots, (case, width))

    def limits(self, case):
        roots, edits = case
        count = roots * (edits + 1)
        if case in LARGE:
            # Stop after two pages when the ordinary cache cannot retain the fold.
            for profile, cache, budget in (("default", 0, 4096), ("default", 64, count),
                                           ("extended", 64, 262144), ("scale", 256, 4096),
                                           ("scale", 256, 262144)):
                self.run(case, 0, "limit", profile=profile, cache=cache, budget=budget, args=(2, 0, 1))
            return
        for profile in ("default", "extended"):
            for cache in (0, 64):
                for budget in (0, 4096, count - 1, count, 262144):
                    self.run(case, 0, "limit", profile=profile, cache=cache, budget=budget, args=(2, 0, 1))
        for width in WIDTHS:
            for cache in (0, 64):
                self.run(case, width, "retry", profile="default", cache=cache, budget=4096,
                         action="retry", args=(count,))
                if width:
                    self.run(case, width, "limit", profile="extended", cache=cache, args=(2, 0, 1))

    def controls(self):
        for width in WIDTHS:
            for fault in range(4):
                self.run((128, 0), width, "fault", path=f"scratch-controls/fault-{width}-{fault}.mdbx",
                         action="integrity", args=(fault // 2, fault % 2))
        exe = "conversation-current-interval"
        self.raw("checkpoint", exe, "controls", "scratch-controls/checkpoint.mdbx")
        for stage in (1, 2, 3):
            db = f"scratch-controls/abrupt-{stage}.mdbx"
            self.raw("boundary", exe, "crash", db, stage, expected=70 + stage)
            self.raw("recover", exe, "recover", db, stage)

    def time(self, cases, trials):
        # Warm OS cache, fresh process; rotate both the corpus and the lanes.
        for trial in range(trials):
            print("walk", trial + 1, "/", trials, flush=True)
            for i in range(len(cases)):
                case = cases[(trial + i) % len(cases)]
                for j in range(len(WIDTHS)):
                    width = WIDTHS[(trial + i + j) % len(WIDTHS)]
                    self.run(case, width, "cold", args=(0, 0, 1), trial=trial)
        for width in WIDTHS:
            for case in cases:
                self.run(case, width, "warm", args=(0, WARMUPS, WALKS))
                self.run(case, width, "memory", observe=True)

    def concurrent(self):
        for trial in range(RACES):
            print("race", trial + 1, "/", RACES, flush=True)
            for i, case in enumerate(NORMAL):
                for j in range(len(WIDTHS)):
                    width = WIDTHS[(trial + j + i) % len(WIDTHS)]
                    for cache, writer in ((0, False), (64, True), (64, False), (0, True)):
                        # A full file copy, outside measurement, never a live backup.
                        path = f"scratch-races/copy-{case[0]}-{width}-{trial}-{cache}.mdbx" if writer else "-"
                        self.run(case, width, "race", cache=cache, action="concurrent", args=(4, path),
                                 trial=trial)
                        if writer:
                            # Only this invocation's successful private copies.
                            for item in (Path(path), Path(path + "-lck")):
                                require(item.parent == Path("scratch-races") and not item.is_symlink() and
                                        item.is_file(), item)
                                item.unlink()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bin", type=Path)
    parser.add_argument("suite", choices=["seed", "verify", "controls", "limits", "time", "races", "maintain"])
    parser.add_argument("--large", action="store_true", help="explicit experimental capacities, not serving")
    args = parser.parse_args()
    require(not args.large or args.suite not in ("controls", "races", "maintain"), args.suite)
    cases = LARGE if args.large else NORMAL
    path = args.bin.resolve(strict=True)
    name = args.suite + ("-large" if args.large else "")
    if args.suite in ("controls", "races", "maintain"):
        Path("scratch-" + name).mkdir()
    with open(name + ".jsonl", "x", encoding="utf-8") as log:
        runner = Screen(path, log)
        binaries = {exe: digest(path / exe) for exe in
                    ("current-control", "current-experiment", "current-large", "conversation-current-interval",
                     "conversation-current-screen")}
        emit(log, system=platform.platform(), affinity=sorted(os.sched_getaffinity(0)),
             suite=name, candidates=binaries)
        if args.suite == "controls":
            runner.controls()
            return
        if args.suite == "seed":
            for case in cases:
                runner.seed(case)
            return
        def hashes():
            return {filename(*case): digest(filename(*case)) for case in cases}
        before = hashes()
        emit(log, before=before)
        if args.suite in ("time", "races", "maintain"):
            for prerequisite in ("limits", "verify"):
                prior = prerequisite + ("-large" if args.large else "")
                records = [json.loads(l) for l in Path(prior + ".jsonl").read_text().splitlines()]
                require(records[0]["candidates"] == binaries and records[-1]["after"] == before and
                        records[1]["before"] == before, "stale " + prerequisite)
        if args.suite == "time":
            runner.time(cases, SCALE if args.large else COLD)
        elif args.suite == "races":
            runner.concurrent()
        elif args.suite == "maintain":
            for case in cases:
                db = filename(*case)
                runner.raw("delta", "conversation-current-interval", "maintain", db,
                           "scratch-maintain/" + db, roots=case[0])
        else:
            for case in cases:
                getattr(runner, args.suite)(case)
        after = hashes()
        emit(log, after=after)
        require(before == after, "input mutated")


if __name__ == "__main__":
    main()
