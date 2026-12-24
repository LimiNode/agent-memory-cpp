"""Independently check the eligible-prefix experiment inside the full database."""
import argparse
import json
from pathlib import Path

import numpy as np

from judge import compare, read, rows
from prepare_nf import require, sha
from verify_nf import adc, dot, order, quant


def verify(args):
    record = read(args.view)
    spec = record["parameters"]
    n = spec["eligible"]
    profile = read(args.input / "manifest.json")
    require(256 <= n <= 999936 and spec["suite"] == "scope" and spec["database"] and spec["block"] == 1 and
            Path(spec["input"]) == args.input and record["population"] == profile["n"] == 1000000,
            "wrong profile")
    docs = np.fromfile(profile["docs"], "<f4", count=n*384).reshape(n,384)
    vectors = np.fromfile(profile["queries"], "<f4").reshape(32,384)
    limits = np.fromfile(profile["thresholds"], "<f4").reshape(384,3)
    codes = sum((docs > v).astype(np.int8) for v in limits.T)
    data = rows(record)
    inputs = {args.view.name:sha(args.view)}
    for control in (args.ram, args.filter):
        if not control:
            continue
        raw = read(control)
        cfg = raw["parameters"]
        require(cfg["eligible"] == n and cfg["input"] == spec["input"], "different population")
        checked = rows(raw)
        compare(checked, data)
        if control == args.filter:
            require(cfg["suite"] == "filter" and checked.keys() == {"exact"} and
                    all(x["records"] == 1000001 and x["fp_dots"] == n for x in checked["exact"]),
                    "wrong full walk")
        else:
            require(not cfg["database"] and checked.keys() == data.keys(), "missing RAM arm")
        inputs[control.name] = sha(control)
    index = np.arange(n)
    observed = {k:{x["query"]:x for x in v} for k,v in data.items()}
    for i, q in enumerate(vectors):
        exact, signed, approx = dot(docs,q), quant(docs,q), adc(codes,q,limits)
        s, a = order(signed,index), order(approx,index)
        targets = {"exact": (exact,index), "int8": (signed,index),
                   "int8x128": (exact,s[:128]), "int8x256": (exact,s[:256]),
                   "thq128": (exact,a[:128]), "thq256": (exact,a[:256]),
                   "thq128x8": (signed,a[:128])}
        require(data.keys() == targets.keys(), "missing scoped arm")
        for arm,(scores,pool) in targets.items():
            ranked = order(scores,pool)[:10]
            r = observed[arm][i]
            require([v[0] for v in r["hits"]] == ranked.tolist() and
                    np.allclose([v[1] for v in r["hits"]],scores[ranked],rtol=2e-6,atol=1e-8),
                    f"wrong scoped rank: {arm} {i}")
            # Charge a whole touched block even where some rows are ineligible.
            # Fixture metadata is 96 B plus its five-byte key.
            fp = len(pool) if scores is exact else 0
            blocks = (n+127)//128 if arm.startswith("thq") else 0
            groups = (n+31)//32 if arm.startswith("int8") else 0
            if arm == "thq128x8":
                groups += len(np.unique(pool//32))
            require(r["fp_dots"] == fp and r["records"] == 1+fp+groups+blocks and
                    r["bytes"] == 101+fp*1540+groups*(32*388+4)+blocks*(128*96+4),
                    f"wrong scoped work: {arm}")
    print(json.dumps(dict(checked=len(vectors)*len(data), inputs=inputs, eligible=n,
                          source=sha(Path(__file__)), math=sha(Path(__file__).with_name("verify_nf.py")))))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("input","ram","view"):
        p.add_argument(key, type=Path)
    p.add_argument("--filter", type=Path)
    verify(p.parse_args())
