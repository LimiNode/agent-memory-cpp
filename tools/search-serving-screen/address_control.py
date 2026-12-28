"""Audit sensitivity of transferred address bits to BLAS thread count."""
import argparse
import hashlib
import json
from pathlib import Path
import sys

import numpy as np
from threadpoolctl import threadpool_info, threadpool_limits

from edit_cost import load, read
from prepare_nf import require, sha


def run(args):
    sys.path.insert(0, str(args.bench))
    from r4_transfer_controls import width
    from r4_screen_build import SEEDS

    m = read(args.manifest)
    require(m["n"] == 250000 and m["bits"] == 16 and m["threads"] == 4, "wrong cell")
    docs = np.memmap(m["docs"], "<f4", "r", shape=(m["n"],384))
    require(hashlib.sha256(docs).hexdigest() == m["prefix_sha"], "wrong input")
    models = read(args.width/"materialized/manifest.json")["models"]
    results = []
    for item, seed in zip(m["seeds"], SEEDS, strict=True):
        row, = [r for r in models if r["seed"] == seed and r["width"] == 16]
        path = args.width/"models"/row["file"]
        require(sha(path) == row["sha256"], "substituted model")
        model, _ = width.trainer.read_model(path)
        dense, groups = load(item)
        trials = {}
        for nt in (1, 4, 1, 4):
            with threadpool_limits(limits=nt):
                x = width.scale.infer_batched(docs, model)
            med = np.median(x, axis=0)
            labels = width.addresses_from_logits(x-med)
            require(np.array_equal(trials.setdefault(nt, (x, med, labels))[0], x),
                    "nonrepeatable logits")
        a, b = trials[1], trials[4]
        keys = np.unique(b[2])
        require(len(keys) == len(groups) and np.array_equal(keys[dense], b[2]),
                "four-thread assignment changed")
        changes = []
        for i in np.flatnonzero(a[2] != b[2]):
            ax, bx = a[0][i]-a[1], b[0][i]-b[1]
            changes.append(dict(row=int(i), one=int(a[2][i]), four=int(b[2][i]),
                                margins=[[int(j),float(ax[j]),float(bx[j])]
                                         for j in np.flatnonzero((ax >= 0) != (bx >= 0))]))
        results.append(dict(seed=seed, model=sha(path), changes=changes,
                            occupied=[len(np.unique(v[2])) for v in (a,b)],
                            max_abs=[float(np.max(abs(x-y))) for x,y in zip(a[:2],b[:2])],
                            fingerprints=[hashlib.sha256(v[2].astype("<u4")).hexdigest()
                                          for v in (a, b)]))
    return dict(manifest=sha(args.manifest), libraries=[{k:b[k] for k in
                ("internal_api", "version", "prefix")} for b in threadpool_info()],
                trials=[1,4,1,4], results=results)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("bench","width","manifest","out"):
        p.add_argument(key, type=Path)
    args = p.parse_args()
    result = run(args)
    with args.out.open("x", encoding="utf-8") as f:
        print(json.dumps(result, indent=2, allow_nan=False), file=f)
