"""Descriptive Pareto slices of the two frozen DE final-stage reports."""

import argparse
import hashlib
import json
from pathlib import Path


PINS = ("a31c66235544a1f3c2cf7b6bf4d94f2b124d23a588eaec4db8c5163126533091",
        "418987f87508f75c7b6faebf4fbdb368dd4291ae078e12b0e042230fc05a781c")
# Measured resident layouts, not alternative materializations of a family.
WIDTH = dict(fp=1536, pq=160, tq=156, lsq32=132, lsq48=148, plsq4=132, plsq6=148,
             direct384=384, historical392=392, int8=388, ip8=388, rslm1=148,
             rslm1cos=148, thq=96)


def pareto(points):
    def dominates(a, b):
        return a != b and all(x <= y for x, y in zip(a, b, strict=True))
    return sorted(k for k, point in points.items()
                  if not any(dominates(p, point) for p in points.values()))


def compare(gnu, msvc):
    rows = []
    for path, digest in zip((gnu, msvc), PINS, strict=True):
        data = path.read_bytes()
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f"unmatched source: {path}")
        rows.append(json.loads(data)["arms"])
    if any(row.keys() != WIDTH.keys() for row in rows):
        raise ValueError("unexpected finalists")
    result = {}
    for key, a in rows[0].items():
        b = rows[1][key]
        for field in ("teacher", "quality", "ndcg_vs_matched", "mrr_vs_matched"):
            if a[field] != b[field]:
                raise ValueError("compiler disagreement: " + field)
        result[key] = dict(bytes=WIDTH[key], lost=1520-a["teacher"],
                           ndcg=-a["quality"][0], mrr=-a["quality"][1],
                           tail=a["ndcg_vs_matched"]["loss_at_least_0.1"],
                           gnu=a["combined_us"][1], msvc=b["combined_us"][1])
    for axes in (("bytes", "lost"), ("bytes", "ndcg", "mrr"), ("bytes", "tail"),
                 ("gnu", "msvc", "lost"), ("gnu", "msvc", "ndcg", "tail")):
        print(axes, pareto({k: tuple(row[f] for f in axes) for k, row in result.items()}))
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("gnu", type=Path)
    parser.add_argument("msvc", type=Path)
    args = parser.parse_args()
    if pareto(dict(a=(1, 3), b=(1, 3), c=(2, 1), d=(2, 2))) != ["a", "b", "c"]:
        raise RuntimeError("ties or strict dominance broken")
    compare(args.gnu, args.msvc)
