#!/usr/bin/env python3
"""Measure a verified fixture with a fresh process for every observation."""
import argparse
import hashlib
import json
import pathlib
import subprocess
import time

FIXTURES = [(256, "edit8"), (2048, "edit8"), (8192, "plain"),
            (32768, "plain"), (2048, "mixed")]


def invoke(*args):
    p = subprocess.run(list(map(str, args)), text=True, capture_output=True)
    if p.returncode:
        raise RuntimeError((args, p.returncode, p.stderr[-3000:]))
    return json.loads(p.stdout.strip().splitlines()[-1])


def digest(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for buf in iter(lambda: f.read(1024 * 1024), b""):
            h.update(buf)
    return h.hexdigest()


def run(n, out, build, cache):
    with open(out, "x", encoding="utf-8") as log:
        def record(**data):
            print(json.dumps(data, separators=(",", ":"), allow_nan=False), file=log, flush=True)

        cases = []
        for roots, kind in FIXTURES:
            name = f"{kind}{roots}.mdbx"
            if build:
                if pathlib.Path(name).exists():
                    raise FileExistsError(name)
                record(db=name, build=invoke("./screen", "build", name, roots, kind, cache))
            before = digest(name)
            oracle = invoke("./screen", "verify", name, roots, kind, 32, 1, cache, 0)
            if not oracle["verified"] or oracle["roots"] != roots or digest(name) != before:
                raise RuntimeError(name)
            record(db=name, before=before, oracle=oracle)
            cases.append((name, roots, before, oracle))
        for i in range(n):
            print(i + 1, "/", n, flush=True)
            for j in range(len(cases)):
                db, roots, _, oracle = cases[(i + j) % len(cases)]
                variants = [
                    ("first", "./phases", db, cache, 0, 32),
                    ("profile", "./phases", db, cache, 1, 32),
                    ("alloc", "./screen", "first", db, roots, 32, 0, 1, 1, cache, 0),
                    ("warm", "./screen", "first", db, roots, 32, 1, 1, 1, cache, 0),
                ]
                for k in range(len(variants)):
                    variant, *cmd = variants[(i + j + k) % len(variants)]
                    start = time.monotonic_ns()
                    r = invoke(*cmd)
                    elapsed = time.monotonic_ns() - start
                    if variant in ("first", "profile"):
                        if r["messages"] != 32 or r["generation"] != oracle["final_generation"]:
                            raise RuntimeError(r)
                    elif r["refused"] or (variant == "warm" and r["cache_hit_pages"] != 1):
                        raise RuntimeError(r)
                    record(db=db, trial=i, variant=variant, cmd=cmd, elapsed_ns=elapsed, result=r)
        for db, _, before, _ in cases:
            after = digest(db)
            record(db=db, after=after)
            if after != before:
                raise RuntimeError("modified data: " + db)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--trials", type=int, default=30)
    parser.add_argument("--cache", type=int, default=64)
    parser.add_argument("--build", action="store_true")
    parser.add_argument("--out", default="baseline.jsonl")
    args = parser.parse_args()
    run(args.trials, args.out, args.build, args.cache)
