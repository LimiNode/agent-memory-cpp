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
        # A buffered stdout tail could disappear during MSVC/PDH teardown.
        for reps in (1, 23):
            output = run(args.physical, dict(fixture, reps=reps, widths=[32], disk=args.disk))
            must(len(output["runs"]["scan"]) == reps, "lost physical receipt")
        run(args.serve, dict(query, spec=wrong), "stale fixture")
        run(args.fixture, dict(fixture, spec=wrong, action="mutate", reps=1), "stale fixture")
        run(args.serve, dict(query, input=inputs), "unexpected serving input")
        run(args.serve, dict(query, jobs=[dict(job, limit=1)]), "unsupported query shape")
        run(args.serve, dict(query, jobs=[dict(job, stage=True)]), "unsupported query shape")
        run(args.serve, dict(query, route="ff8192"), "unexpected index")
        must(before == db.read_bytes(), "invalid request opened writable path")
        for iteration in range(2):
            rows = run(args.serve, dict(query, disk=args.disk))["series"][0]["samples"]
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
    # All codes identical; final scores have ties across physical boundaries.
    books = folder/"valid"
    books.mkdir()
    binary(books/"thresholds", struct.pack("<3f", -1, 0, 1)*384)
    expected = sorted(range(32), key=lambda x: (-(x % 13), x))[:10]
    paired = [dict(job, limit=32, stage=s) for s in (False, True)]
    series = run(args.serve, dict(read, jobs=paired, books=books.as_posix(), **adc))["series"]
    for i, batch in enumerate(series):
        for sample in batch["samples"]:
            must(sample["top"] == expected and sample["adc_tiles"] == (1 if i else 4) and
                 sample["copied"] == (96*n if i else 0), "borrowed/staged mismatch")

    # Uneven packed bytes across all three AVX2 chunks, nonuniform query,
    # ties and a partial last block. Compare all positions to scalar L1.
    symbols = [i % 4 for i in range(384)]
    numeric = [(-2, -.5, .5, 2)[s] for s in symbols]
    query = binary(folder/"levels", struct.pack("<384f", *numeric))
    packed = bytes((i*71+j*53) % 256 for i in range(n) for j in range(96))
    distances = [sum(abs(s-((packed[i*96+j//4] >> (2*(j%4))) & 3))
                     for j, s in enumerate(symbols)) for i in range(n)]
    order = sorted(range(n), key=distances.__getitem__)
    ordered = dict(adc, dir=(folder/"ordered").as_posix())
    run(args.fixture, dict(ordered, action="create", input=dict(inputs, adc=binary(folder/"codes", packed))))
    exercise_l1 = dict(read, books=books.as_posix(), **ordered)
    exercise_l1["queries"] = query
    traced = dict(job, limit=128, trace=True, ordinal_l1=True)
    series = run(args.serve, dict(exercise_l1, jobs=[traced]))["series"]
    for r in series[0]["samples"]:
        must(r["shortlist"] == order and not r["lut"] and not r["adc_tiles"], "ordinal L1")
    for opt in (dict(limit=32), dict(eligible=n-1), dict(stage=True), dict(sweep=True)):
        run(args.serve, dict(exercise_l1, jobs=[dict(traced, **opt)]), "unsupported query shape")
    # The untraced INT8 width comparison must not enable an FP32 prefix.
    prefix = dict(job, eligible=43, limit=32, ordinal_l1=True)
    run(args.serve, dict(exercise_l1, jobs=[prefix]), "unsupported query shape")
    identical = struct.pack("<384bf", 1, *([0]*383), 1.)*n
    pair = dict(spec=dict(params, first="adc", last="int8"), dir=(folder/"int8").as_posix())
    run(args.fixture, dict(pair, action="create", input=dict(
        n=n, adc=(folder/"codes").as_posix(), int8=binary(folder/"int8.bin", identical))))
    wide = dict(exercise_l1, jobs=[prefix, dict(prefix, limit=5000)], **pair)
    partial, complete = run(args.serve, wide)["series"]
    expected = sorted([k for k in order if k < 43][:32])[:10]
    for group, target in ((partial, expected), (complete, list(range(10)))):
        must(all(s["top"] == target and not s["adc_tiles"] and "shortlist" not in s
                 for s in group["samples"]), "wrong INT8 range or limit")
    run(args.serve, dict(wide, jobs=[dict(prefix, limit=5001)]), "unsupported query shape")

    # A direct residual query still needs the base rows and the exact
    # reconstruction centers, but no interval thresholds or FP32 column.
    direct = folder/"direct"
    direct.mkdir()
    binary(direct/"base", struct.pack("<1536f", *([1.0]*4+[0.0]*1532)))
    raw_tq = struct.pack("<48sfd", b"", 0.0, 1.0)*n
    planes = dict(n=n, adc=bad["adc"], tq=binary(folder/"tq.side", raw_tq))
    spec = dict(params, first="adc", last="tq", identity=hashlib.sha256(raw_tq).hexdigest())
    paired_db = dict(spec=spec, dir=(folder/"direct-db").as_posix())
    run(args.fixture, dict(paired_db, action="create", input=planes))
    direct_request = dict(read, books=direct.as_posix(), **paired_db)
    output = run(args.serve, direct_request)
    must(not output["models"]["thresholds"] and
         all(x["top"] == list(range(10)) and not x["adc_tiles"]
             for x in output["series"][0]["samples"]), "exhaustive residual")
    run(args.serve, dict(direct_request, jobs=[dict(job, limit=32)]), "wrong input extent")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("fixture", "serve", "physical", "root"):
        p.add_argument(key, type=Path)
    p.add_argument("--disk", default="")
    cmd = p.parse_args()
    with tempfile.TemporaryDirectory(prefix="compact-", dir=cmd.root) as place:
        exercise(cmd, Path(place))
    print("Both FP widths, ties, tail, update, re-open and negative inputs passed.")
