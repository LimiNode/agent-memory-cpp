"""Dataset-independent smoke and refusal checks. Stdlib only."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import tempfile


def must(ok, msg):
    if not ok:
        raise RuntimeError(msg)


def run(tool, options, refusal=None):
    v = subprocess.run([tool], input=json.dumps(options), text=True, capture_output=True,
                       encoding="utf-8", errors="replace", timeout=60)
    if refusal is not None:
        must(v.returncode == 1 and not v.stdout and refusal in v.stderr, (refusal, v.stderr))
        return
    must(v.returncode == 0, v.stderr)
    return json.loads(v.stdout)


def binary(where, data):
    with where.open("xb") as f:
        f.write(data)
    return where.as_posix()


def exercise(args, folder):
    n = 67
    values = [struct.pack("<384f", i % 13 + 1, i / 1024, *([0]*382)) for i in range(n)]
    raw = b"".join(values)
    q = binary(folder/"q", struct.pack("<384f", 1, *([0]*383)))
    inputs = dict(n=n, fp=binary(folder/"raw", raw))
    params = dict(rows=n, page=4096, a=21, b=21, split=False, first="fp", last="fp",
                  identity=hashlib.sha256(raw).hexdigest())
    job = dict(limit=0, eligible=n, count=1, reps=2, sweep=False)
    read = dict(queries=q, q=1, books=folder.as_posix(), jobs=[job], route="none", index={})
    expected = sorted(range(n), key=lambda x: (-(x % 13), x))[:10]
    for name in ("fp", "half"):
        shape = dict(params, first=name, last=name)
        fixture = dict(spec=shape, dir=(folder/name).as_posix())
        create = dict(fixture, action="create", input=inputs)
        run(args.fixture, create)
        run(args.fixture, create, "missing or existing fixture")
        query = dict(read, **fixture)
        wrong = dict(shape, identity="0"*64)
        db = folder/name/"data.mdb"
        before = db.read_bytes()
        run(args.serve, dict(query, spec=wrong), "stale fixture")
        run(args.fixture, dict(fixture, spec=wrong, action="mutate", reps=1), "stale fixture")
        run(args.serve, dict(query, input=inputs), "unexpected serving input")
        run(args.serve, dict(query, jobs=[dict(job, limit=1)]), "unsupported query shape")
        run(args.serve, dict(query, route="ff8192"), "unexpected index")
        must(before == db.read_bytes(), "invalid request opened writable path")
        for iteration in range(2):
            rows = run(args.serve, query)["series"][0]["samples"]
            must(len(rows) == 2 and all(r["top"] == expected for r in rows), "ties or last partial block")
            if not iteration:
                run(args.fixture, dict(fixture, action="mutate", reps=3))
    bad = dict(inputs, fp=binary(folder/"short", raw[:-1]))
    run(args.fixture, dict(spec=params, dir=(folder/"short-input").as_posix(), action="create", input=bad),
        "invalid producer extent")
    run(args.fixture, dict(spec=dict(params, last="pq"), dir=(folder/"wrong-pair").as_posix(),
                           action="create", input=bad), "invalid planes")
    bad = dict(n=n, adc=binary(folder/"base", b"x"*(96*n)), pq=binary(folder/"side", b"y"*(64*n-1)))
    run(args.fixture, dict(spec=dict(params, first="adc", last="pq"), dir=(folder/"broken").as_posix(),
                           action="create", input=bad), "invalid producer extent")
    # No model present. Do not silently use the raw/original column.
    adc = dict(spec=dict(params, first="adc"), dir=(folder/"missing").as_posix())
    run(args.fixture, dict(adc, action="create", input=dict(inputs, adc=bad["adc"])))
    run(args.serve, dict(read, jobs=[dict(job, limit=32)], **adc), "wrong input extent")
    binary(folder/"thresholds", b"\0"*4607)
    run(args.serve, dict(read, jobs=[dict(job, limit=32)], **adc), "wrong input extent")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("fixture", "serve", "root"):
        p.add_argument(key, type=Path)
    cmd = p.parse_args()
    with tempfile.TemporaryDirectory(prefix="compact-", dir=cmd.root) as place:
        exercise(cmd, Path(place))
    print("Both FP widths, ties, tail, update, re-open and negative inputs passed.")
