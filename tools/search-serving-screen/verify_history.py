"""Independently remerge historical orders, check exact teachers and all ID prefixes."""
import argparse
import hashlib
import json
from pathlib import Path
import sys

import numpy as np

from judge import read, rows
from prepare_nf import require, sha
from prepare_screen import checked, HOLD, LIVE


def verify(args):
    sys.path.insert(0, str(args.bench))
    from r4_prefix_pressure import fusion

    exact = read(args.primary)
    raw = read(args.conform)
    layout = read(Path(raw["parameters"]["input"])/"manifest.json")
    require(raw["population"] == exact["population"] == layout["n"] == 1000000 and
            raw["parameters"]["input"] == exact["parameters"]["input"], "wrong population")
    teachers = {r["query"]: r for r in rows(exact)["exact"]}
    result = dict(primary=sha(args.primary), conform=sha(args.conform), source=sha(Path(__file__)),
                  inputs=LIVE, cases={}, candidates=HOLD)
    tables, orders = [], {16:[], 32:[]}
    for seed, pins in sorted(LIVE.items()):
        root = args.run/seed
        with np.load(checked(root/"postings.npz", pins["postings.npz"])) as source:
            tables.append(dict(source))
        for k in orders:
            name = f"ff{k}.order"
            orders[k].append(fusion.pareto.read_orders(checked(root/name, pins[name])))

    tested = rows(raw)
    require(set(tested) == set(raw["pools"]) ==
            {f"ff{k}-{d}-5000{suffix}" for k in orders for d in (8192,16384)
             for suffix in ("","-ref")}, "missing comparison")
    with np.load(checked(args.run/"candidates.npz", HOLD)) as frozen:
        require(layout["ordinals"] == frozen["held"][:32].tolist(), "wrong query order")
        actual = np.asarray([[i for i, _ in r["hits"]] for r in (teachers[i] for i in range(32))])
        target = frozen["teachers"][:32]
        result["teacher_id_changes"] = int(np.count_nonzero(actual != target))
        result["teacher_overlap"] = sum(len(set(x).intersection(y)) for x,y in
                                        zip(actual, target, strict=True))
        require(result["teacher_overlap"] == 320, "historical teacher changed")
        for k, heads in orders.items():
            for d in (8192, 16384):
                name = f"ff{k}-{d}-5000"
                streams, counts = [], []
                for i in range(32):
                    ids, _, _ = fusion.fuse(tables, [h[d][i] for h in heads], 5000)
                    if k == 32:
                        lo, hi = frozen[f"offsets_{d}"][i:i+2]
                        require(np.array_equal(ids, frozen[f"ids_{d}"][lo:hi]), "old pool drift")
                    counts.append(len(ids))
                    streams.append(ids[:5000])
                matrix = np.asarray(streams, dtype="<i4")
                for arm in (name, name+"-ref"):
                    require(np.array_equal(matrix, raw["pools"][arm]), "wrong prefix " + arm)
                result["cases"][name] = dict(whole_posting=sum(counts), prefix=matrix.size,
                                              digest=hashlib.sha256(matrix).hexdigest())
    return result


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("bench","run","primary","conform","out"):
        p.add_argument(key, type=Path)
    args = p.parse_args()
    result = verify(args)
    with args.out.open("x", encoding="utf-8") as f:
        print(json.dumps(result, indent=2, allow_nan=False), file=f)
