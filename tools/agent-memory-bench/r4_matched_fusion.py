"""Bounded nested rank-only controls over prior native selections; no fitting."""
import argparse
from fractions import Fraction
import json
from pathlib import Path

import numpy as np

from r4_matched_de import distribution, quality, verified
from r4_matched_tails import ARCHIVED
from r4_screen_verify import hybrid, read_collection, read_rows, require, sha


LEXICAL = {
    "arg": "f07680eae6fa062ca0f393edd8f699052a9e5afda25532af43a009d1f96906e7",
    "cran": "3062ec324e5c10e752ab53f0568495f859de7d2b768a4a11d921e876bf84dcbf",
}
CREDIT = [Fraction(1, 60 + i) for i in range(1, 101)]


def lexical(path, name, size, suppressed):
    # The prepared DAAT log has 19 header fields, not six. Classic = variant 0.
    result = {}
    for line in verified(path, LEXICAL[name]).read_text().splitlines():
        fields = line.split()
        i, variant, _, total = map(int, fields[:4])
        if variant != 0:
            continue
        row = [int(x.split(":")[0]) - 1 for x in fields[19:]]
        require(i not in result and len(set(row)) == len(row) == min(total, 100)
                and all(0 <= j < size and j not in suppressed[i] for j in row), "bad BM25 window")
        result[i] = row
    require(result.keys() == set(range(len(suppressed))), "incomplete BM25 windows")
    return result


def merge(policy, groups, cap):
    require(policy in ("best", "rrf") and 0 < cap <= 100, "bad node policy")
    scores = {}
    for branch in groups:
        require(len(branch) == len(set(branch)) <= 100, "bad child window")
        for i, doc in enumerate(branch):
            if policy == "best":
                scores[doc] = max(scores.get(doc, -101), -i-1)
            else:
                scores[doc] = scores.get(doc, 0) + CREDIT[i]
    return sorted(scores, key=lambda x: (-scores[x], x))[:cap]


def windows(sparse, r4, ivf):
    yield "bm25", sparse[:10]
    yield "r4", r4[:10]
    yield "ivf", ivf[:10]
    for outer in ("best", "rrf"):
        two = merge(outer, [sparse, r4], 10)
        if outer == "rrf":
            require(two == hybrid(sparse, r4), "two-way RRF drift")
        yield "pair-" + outer, two
        yield "copy-" + outer, merge(outer, [sparse, r4, r4], 10)
        yield "flat-" + outer, merge(outer, [sparse, r4, ivf], 10)
        for inner in ("best", "rrf"):
            dense = merge(inner, [r4, ivf], 100)
            for cap in (10, 100):
                key = f"dense-{inner}-{cap}-root-{outer}"
                yield key, merge(outer, [sparse, dense[:cap]], 10)


def measure(source, results, name):
    docs, queries, positive, suppressed = read_collection(source, name)
    labels = [{doc: 1 for doc in group} for group in positive]
    sparse = lexical(results / "idf-hyb831gnu" / (name + ".rows"), name, len(docs), suppressed)
    path = verified(results / ("live831-gnu-" + name) / "rows.txt", ARCHIVED[name])
    lists, overlaps = {}, []
    for i, _, _, _, rows in read_rows(path, len(docs), suppressed):
        r4, ivf = (rows[route, 128, "pq"][0] for route in ("r4", "ivf"))
        require(len(r4) == len(ivf) == 100, "truncated dense branch")
        overlaps.append([len(set(r4) & set(ivf)), len(set(r4) & set(sparse[i]))])
        for key, top in windows(sparse[i], r4, ivf):
            require(len(set(top)) == len(top) == 10, "bad final ranking")
            lists.setdefault(key, []).append(top)
    require(len(queries) == len(overlaps), "query coverage")
    baseline = quality(lists["bm25"], labels)
    report = {"dense": sha(path), "bm25": LEXICAL[name], "queries": len(queries),
              "r4_overlap_ivf_bm25": np.mean(overlaps, axis=0).tolist(), "nodes": {}}
    raw = {}
    for key, top in lists.items():
        scores = quality(top, labels)
        delta = scores - baseline
        control = "pair-" + key.split("-")[-1] if key.startswith("copy-") else "bm25"
        changed = sum(row != other for row, other in zip(top, lists[control], strict=True))
        if key == "copy-best":
            require(changed == 0, "duplicate changed best rank")
        report["nodes"][key] = {
            "quality": scores.mean(axis=0).tolist(), "ordered_changes": changed, "vs": control,
            "ndcg_vs_bm25": distribution(delta[:, 0]), "mrr_vs_bm25": distribution(delta[:, 1])}
        raw[key] = np.column_stack((scores, top))
    return report, raw


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("results", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    for corpus in ("cran", "arg"):
        result, raw = measure(args.source, args.results, corpus)
        np.savez(args.out / (corpus + ".npz"), **raw)
        result["runner"] = sha(Path(__file__))
        result["raw"] = sha(args.out / (corpus + ".npz"))
        with (args.out / (corpus + ".json")).open("x") as f:
            json.dump(result, f, allow_nan=False, indent=2)
        print(corpus, result["r4_overlap_ivf_bm25"])
