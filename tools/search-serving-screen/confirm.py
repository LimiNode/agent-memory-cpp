"""Confirm screened DE configurations on all 152 previously exposed queries."""
import argparse
import json
from pathlib import Path

import numpy as np

from judge import compare, read, rows, evaluate
from judge_de import labels
from prepare_nf import sha, require
from prepare_screen import HOLD, checked


def confirm(args):
    with np.load(checked(args.run/"candidates.npz", HOLD)) as frozen:
        teacher = frozen["teachers"]
        qrels = labels(args.source, frozen["held"])
    records = [read(p) for p in args.raw]
    tables = [rows(r) for r in records]
    exact = tables[0]["exact"]
    ordered = {r["query"]:[i for i,_ in r["hits"]] for r in exact}
    require(len(ordered) == len(qrels) == 152, "incomplete confirmation")
    current = np.asarray([ordered[i] for i in range(152)])
    overlap = sum(len(set(x).intersection(y)) for x,y in zip(current,teacher,strict=True))
    result = dict(activation=False, source=sha(Path(__file__)), candidates=HOLD,
                  teacher_overlap=overlap, changed_slots=int((current != teacher).sum()),
                  positive=sum(bool(v) for v in qrels), inputs={}, arms={})
    # Never substitute previously frozen top-10 IDs for the actual live teacher.
    for path,record,table in zip(args.raw,records,tables,strict=True):
        cfg = record["parameters"]
        require(record["population"] == 1000000 and cfg["count"] == 152 and
                cfg["input"] == records[0]["parameters"]["input"] and
                cfg["held_queries"] == records[0]["parameters"]["held_queries"], "mismatched split")
        require(not result["arms"].keys() & table.keys(), "duplicate arm")
        result["inputs"][path.name] = sha(path)
        result["arms"].update(evaluate(record,table,exact,qrels))
    primary = {}
    for path in args.prefix:
        result["inputs"][path.name] = sha(path)
        tested = rows(read(path))
        compare(tested, primary)
        primary.update(tested)
    extended = {name:data for t in tables for name,data in t.items()}
    require(extended.keys() <= primary.keys(), "unseen arm in confirmation")
    compare(primary,extended)
    return result


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("run","source","out"):
        p.add_argument(key, type=Path)
    p.add_argument("--raw",type=Path,nargs="+",required=True)
    p.add_argument("--prefix",type=Path,nargs="+",required=True)
    args = p.parse_args()
    result = confirm(args)
    with args.out.open("x", encoding="utf-8") as f:
        print(json.dumps(result, sort_keys=True, allow_nan=False), file=f)
