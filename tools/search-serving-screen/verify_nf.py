"""Independent NFCorpus ranking check; no access to the runner's selected candidate lists."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import math
import re

import numpy as np

from judge import read, rows
from prepare_nf import collection, require, sha


def dot(matrix, q):
    # Explicit FP32 order, not a BLAS dot / reassociation.
    prod = (matrix*q).reshape(-1, 48, 8)
    lanes = np.add.accumulate(prod, axis=1)[:, -1]
    return np.add.accumulate(lanes, axis=1)[:, -1]


def adc(docs, q, thresholds):
    costs = []
    for lo, hi in zip([-np.inf, *thresholds.T], [*thresholds.T, np.inf], strict=True):
        distance = np.maximum(0, np.maximum(lo-q, q-hi))
        costs.append(distance*distance)
    values = np.asarray(costs, dtype=np.float32)[docs, np.arange(384)]
    groups = values.reshape(-1, 96, 4)
    words = ((groups[:, :, 0]+groups[:, :, 1])+groups[:, :, 2])+groups[:, :, 3]
    acc = np.add.accumulate(words.reshape(-1, 24, 4), axis=1)[:, -1]
    return -((acc[:, 0]+acc[:, 1])+(acc[:, 2]+acc[:, 3]))


def quant(docs, q):
    scale = np.abs(docs).max(axis=1)/np.float32(127)
    z = np.rint(docs/scale[:, None])
    inv = 1/np.sqrt((z*z).sum(axis=1))
    v = np.add.accumulate((z*q).reshape(-1, 24, 16), axis=1)[:, -1]
    for width in (8, 4, 2, 1):
        v = v[:, :width]+v[:, width:]
    return v[:, 0]*inv*(1/np.sqrt(dot(q, q)[0]))


def index(texts):
    idx = defaultdict(list)
    total = 0
    for i, t in enumerate(texts):
        words = re.findall(r"\w+", t.casefold())
        total += len(words)
        for word, freq in Counter(words).items():
            idx[word].append((i, freq, len(words)))
    return {k: np.array(v).T for k, v in idx.items()}, total


def lexical(text, n, idx, total):
    scores = np.zeros(n, dtype=np.float64)
    for term in re.findall(r"\w+", text.casefold()):
        if term not in idx:
            continue
        row, tf, length = idx[term]
        weight = np.float32(math.log1p((n-len(tf)+.5)/(len(tf)+.5)))
        tf = tf.astype(np.float32)
        ratio = length.astype(np.float32)/(np.float32(total)/np.float32(n))
        scores[row] += weight*((tf*2.2)/(tf+1.2*(.25+.75*ratio)))
    return scores


def table(item):
    data = {k: np.fromfile(item[k], "<u4") for k in ("order", "counts")}
    data["starts"] = np.r_[0, data["counts"][:-1].astype(np.int64).cumsum()]
    data["means"] = np.fromfile(item["mean"], "<f4").reshape(-1, 384)
    if "bank" in item:
        data["bank"] = np.fromfile(item["bank"], "<f4").reshape(-1, 384)
    return data


def order(scores, ids):
    return ids[np.lexsort((ids, -scores[ids]))]

def fused(tables, family, depth, q, exact, target):
    cells = []
    for seed, t in enumerate(tables):
        coarse = dot(t["means"], q)
        ids = np.arange(len(coarse))
        if family == "bank8":
            rows = np.r_[0, np.minimum(t["counts"], 8)[:-1].astype(np.int64).cumsum()]
            coarse = np.maximum.reduceat(dot(t["bank"], q), rows)
        frontier = order(coarse, ids)[:depth]
        for c in frontier:
            offset = t["starts"][c]
            count = t["counts"][c]
            score = coarse[c]
            if family.startswith("ff"):
                used = min(count, int(family[2:]))
                score = exact[t["order"][offset:offset+used]].max()
            cells.append((-float(score), seed, int(c)))
    selected = {}
    for _, seed, c in sorted(cells):
        t = tables[seed]
        offset = t["starts"][c]
        selected.update(dict.fromkeys(t["order"][offset:offset+t["counts"][c]].tolist()))
        if len(selected) >= target:
            break
    return np.array(list(selected)[:target], dtype=np.int64)


def verify(args):
    record = read(args.run)
    profile = read(args.input / "manifest.json")
    by_name = rows(record)
    by_query = {name: {r["query"]: r for r in results} for name, results in by_name.items()}
    texts, queries, _ = collection(args.nf)
    idx, total = index(texts)
    n = len(texts)
    expected = {"grid":42, "compact":9}.get(record["parameters"]["suite"])
    require(profile["nf"] and n == record["population"] and len(by_name) == expected, "wrong grid")
    docs = np.fromfile(profile["docs"], "<f4").reshape(n, 384)
    vectors = np.fromfile(profile["queries"], "<f4").reshape(len(queries), 384)
    thresholds = np.quantile(docs, [.25, .50, .75], axis=0).T.astype("<f4")
    codes = sum((docs > v).astype(np.int8) for v in thresholds.T)
    ivf, heads = [table(profile["ivf"])], list(map(table, profile["seeds"]))
    all_ids = np.arange(n)
    checked = 0
    for i, (q, text) in enumerate(zip(vectors, queries, strict=True)):
        exact = dot(docs, q)
        approx = adc(codes, q, thresholds)
        signed = quant(docs, q)
        bm25 = lexical(text, n, idx, total)
        ranked = order(exact, all_ids)
        lexical_order = order(bm25, np.flatnonzero(bm25 > 0))
        votes = np.zeros(n)
        for group in (ranked, lexical_order):
            for rank, doc in enumerate(group[:128], 1):
                votes[doc] += 1/(60+rank)
        pools = {}
        for key in by_query:
            scores = exact
            if key == "exact":
                ids = ranked
            elif key == "int8":
                ids, scores = order(signed, all_ids), signed
            elif key.startswith("int8x"):
                ids = order(exact, order(signed, all_ids)[:int(key[5:])])
            elif key == "thq128x8":
                ids, scores = order(signed, order(approx, all_ids)[:128]), signed
            elif key == "bm25":
                ids, scores = lexical_order, bm25
            elif key == "rrf":
                ids, scores = order(votes, all_ids), votes
            elif key.startswith("thq"):
                ids = order(exact, order(approx, all_ids)[:int(key[3:])])
            else:
                arm, dep, cap, *tail = key.split("-")
                if (arm, dep) not in pools:
                    pools[arm, dep] = fused(ivf if arm == "ivf" else heads, arm, int(dep), q, exact, 1024)
                pool = pools[arm, dep][:int(cap)]
                require(len(pool) == by_query[key][i]["pool"], "coverage")
                if tail:
                    pool = order(approx, pool)[:128]
                ids = order(exact, pool)
            observed = by_query[key][i]["hits"]
            require([v[0] for v in observed] == ids[:10].tolist(), f"membership/order: {key} {i}")
            require(np.allclose([v[1] for v in observed], scores[ids[:10]], rtol=2e-6, atol=1e-8),
                    f"score: {key} {i}")
            checked += 1
    print(json.dumps(dict(checked=checked, matched=sha(args.run), oracle=sha(Path(__file__)))))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("run", "input", "nf"):
        parser.add_argument(key, type=Path)
    verify(parser.parse_args())
