#!/usr/bin/env python3
"""Replay selected/revalidated RAM checkpoints. Use only disposable authored fixtures."""
import argparse
import json
from pathlib import Path
import subprocess
from measure_current import FIXTURES, digest, invoke


def interval(*argv):
    p = subprocess.run(["./interval", *map(str, argv)], capture_output=True, text=True, timeout=180)
    if p.returncode:
        raise RuntimeError((argv, p.returncode, p.stderr[-1200:]))
    return [json.loads(row) for row in p.stdout.splitlines()]


def run(args):
    with open(args.baseline, encoding="utf-8") as log:
        expected = {r["db"]: r["after"] for r in map(json.loads, log) if "after" in r}
    fixtures = [f"{kind}{n}.mdbx" for n, kind in FIXTURES]
    if set(expected) != set(fixtures) or args.trials < 1:
        raise ValueError("use verified baseline")
    with open(args.out, "x", encoding="utf-8") as log:
        def record(**data):
            print(json.dumps(data, separators=(",", ":"), allow_nan=False), file=log, flush=True)

        def verify(name):
            if not Path(name).is_file() or digest(name) != expected[name]:
                raise ValueError("fixture changed: " + name)

        scratch = Path(args.scratch).resolve()
        scratch.mkdir(exist_ok=False)
        record(controls=interval("controls", scratch / "controls.mdbx"))
        for db in fixtures:
            verify(db)
            result = interval("verify", db, 64)
            if sum(r["variant"] == "parity" for r in result) != 3:
                raise RuntimeError("no parity")
            record(db=db, before=expected[db], parity=result)
        for i in range(args.trials):
            print(i + 1, "/", args.trials, flush=True)
            for j in range(len(fixtures)):
                db = fixtures[(i + j) % len(fixtures)]
                order = (i + j) % 4
                for d in ([0, 8, 64, None][order:] + [0, 8, 64, None][:order]):
                    if d is None:
                        record(db=db, trial=i, baseline=invoke("./phases", db, 64, 0, 32))
                    else:
                        results = interval("time", db, d)
                        if [r["variant"] for r in results] != ["prefix", "tail", "audit_and_tail"]:
                            raise RuntimeError("missing trial variant")
                        record(db=db, trial=i, distance=d, results=results)
        for db in ("edit82048.mdbx", "plain32768.mdbx"):
            verify(db)
            dest = scratch / db
            series = interval("maintain", db, dest)
            if len(series) != 64:
                raise RuntimeError("missing updates")
            record(db=db, maintenance=series, modified_fixture=digest(dest))
            for frontier in (series[0]["frontier"] - 1, series[31]["frontier"], series[-1]["frontier"]):
                for i in range(args.history):
                    result = invoke("./phases", dest, 64, 1, 32, frontier)
                    if result["generation"] != frontier or result["messages"] != 32:
                        raise RuntimeError("pin mismatch")
                    record(db=db, history=i, frontier=frontier, profile=result)
            if digest(dest) == expected[db]:
                raise RuntimeError("write controls not exercised")
        for db in fixtures:
            verify(db)
            record(db=db, after=expected[db])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--trials", type=int, default=30)
    parser.add_argument("--history", type=int, default=10)
    parser.add_argument("--out", default="interval.jsonl")
    parser.add_argument("--baseline", default="baseline.jsonl")
    parser.add_argument("--scratch", default="interval-scratch")
    run(parser.parse_args())
