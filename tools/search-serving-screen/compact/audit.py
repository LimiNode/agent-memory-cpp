"""Audit compact quality independently of timing; no production cut-offs."""
import argparse
import csv
import json
from pathlib import Path

import numpy as np

from judge_de import labels
from prepare_nf import collection as nf, require, sha
from scifact import collection as sci

GRID = (32, 64, 128, 256, 512, 1024, 2048, 5000)
FINAL = ("fp", "half", "int8", "tq", "pq", "lsq32", "plsq4", "plsq6", "rslm1", "tqip")
CONTROL = ("all", 0, "fp")


def expected(name, n):
    routes = {"scan": n}
    if name == "de":
        routes.update(ff8192=5000, ff16384=5000, ff16=5000, ivf5k=5000, ivf393=393216)
    else:
        routes["ivf1k"] = 1024
    cells = {("all", 0, codec): n for codec in FINAL[:3]}
    cells["int8", 128, "fp"] = n
    for route, pool in routes.items():
        for limit in GRID:
            for codec in (*FINAL, "adc"):
                cells[route, min(limit, pool), codec] = pool
        if route != "scan":
            for codec in FINAL:
                cells[route, 0, codec] = pool
    return cells


def parse(path, name, n, q, residual=False):
    grid = ({("all", 0, k): n for k in FINAL[3:-1]} if residual else expected(name, n))
    result = {key: np.full((q, 15), -1, "<i4") for key in grid}
    for line in path.read_text().splitlines():
        p = line.split()
        require(len(p) == 20 and 0 <= float(p[4]) < 1e10, "raw extent/time")
        i, key = int(p[0]), (p[1], int(p[2]), p[3])
        require(0 <= i < q and key in grid and result[key][i, 0] == -1, "duplicate/unknown case")
        r, a, pool, probes, visits, *ids = map(int, p[5:])
        require(0 <= a <= r <= 10 and pool == grid[key] and min(ids) >= 0 and
                max(ids) < n and len(set(ids)) == 10, "bad list")
        if key[0] in ("all", "scan", "int8"):
            require(probes == visits == 0 and r == 10, "scan accounting")
        else:
            require(0 < probes and pool <= visits <= n*3 and
                    (not key[0].startswith("ivf") or (visits == pool and probes <= 2048)),
                    "posting accounting")
        result[key][i] = (r, a, pool, probes, visits, *ids)
    for (route, limit, codec), table in result.items():
        require(np.min(table) >= 0, "incomplete rows")
        if residual:
            require(np.all(table[:, :2]==10), "unfiltered inputs")
            continue
        matched = result[route, limit, "fp"]
        require(np.array_equal(matched[:, :5], table[:, :5]), "mixed candidates")
        if route != "int8" and not limit:
            require(np.array_equal(table[:, 0], table[:, 1]), "unexpected ADC loss")
        if route not in ("all", "int8", "scan"):
            require(np.array_equal(matched[:, [0, 2, 3, 4]],
                                   result[route, 0, "fp"][:, [0, 2, 3, 4]]), "route changed")
    return result

def quality(lists, judgments):
    rel = np.array([[y.get(k, 0) for k in row]
                    for row, y in zip(lists.tolist(), judgments, strict=True)])
    dcg = (np.exp2(rel)-1)/np.log2(np.arange(2, 12))
    ideal = np.array([sum((2.**g-1)/np.log2(i+2) for i, g in
                          enumerate(sorted(y.values(), reverse=True)[:10])) for y in judgments])
    require(np.min(ideal) > 0, "missing judgment")
    return np.column_stack((dcg.sum(axis=1)/ideal, ((rel>0)/np.arange(1, 11)).max(axis=1)))


def tail(delta, prefix):
    return {prefix+k: v for k, v in dict(
        worse=int((delta < -1e-12).sum()), large=int((delta <= -.1+1e-12).sum()),
        wins=int((delta > 1e-12).sum()), ties=int((np.abs(delta) <= 1e-12).sum()),
        p05=float(np.percentile(delta, 5)), worst=float(delta.min()),
        worst_topic=int(delta.argmin())).items()}


def analyze(tables, judgments):
    exact = tables[CONTROL][:, 5:]
    grades = {k: quality(v[:, 5:], judgments) for k, v in tables.items()}
    stats, by_topic = [], {}
    for key, t in tables.items():
        route, limit, codec = key
        local = (route, limit, "fp")
        hit = (t[:, 5:, None] == exact[:, None, :]).sum(axis=(1, 2))
        require((hit <= t[:, 1]).all(), "recovered a dropped document")
        if codec == "fp":
            require((hit == t[:, 1]).all(), "same FP32 not used throughout")
        delta = grades[key] - grades[CONTROL]
        matched = grades[key] - grades[local]
        ndcg, rr = grades[key].mean(axis=0)
        loss = t[:, 1]-hit
        stats.append(dict(route=route, limit=limit, codec=codec, queries=len(t), pool=int(t[0, 2]),
                          probes=float(t[:, 3].mean()), visits=float(t[:, 4].mean()),
                          routed=int(t[:, 0].sum()), kept=int(t[:, 1].sum()), top=int(hit.sum()),
                          order=int((t[:, 5:] == exact).all(axis=1).sum()),
                          same_local=int((t[:, 5:] == tables[local][:, 5:]).all(axis=1).sum()),
                          ndcg=float(ndcg), mrr=float(rr), p05=float(np.percentile(grades[key][:, 0], 5)),
                          **tail(delta[:, 0], "full_"), **tail(matched[:, 0], "local_"),
                          **tail(delta[:, 1], "rr_"), **tail(matched[:, 1], "local_rr_"),
                          losses=" ".join(map(str, np.bincount(loss, minlength=11)))))
        tag = f"{route}_{limit}_{codec}"
        by_topic[tag] = np.column_stack((t, hit, grades[key], delta, matched))
    return stats, by_topic


def run(cfg):
    name, src = cfg.name, cfg.root
    q, n = {"sci": (300, 5183), "de": (152, 1000000), "nf": (323, 3633)}[name]
    files = [src/f"{name}-{a}.txt" for a in ("gnu", "ms")]
    g, m = [parse(p, name, n, q) for p in files]
    if cfg.residual:
        for arch, data in [("gnu",g), ("ms",m)]:
            p = src/f"{name}-{arch}-residual.txt"
            files.append(p)
            data.update(parse(p, name, n, q, residual=True))
    mismatch = {k: (v != m[k]).any(axis=1).sum() for k, v in g.items()}
    print("cells", len(g), "cross-platform changed lists:", sum(mismatch.values()))
    if name == "de":
        held = np.fromfile(src/"layers/de.held", "<i8")
        j = labels(cfg.judgments, held.tolist())
        old = np.fromfile(src/"layers/de.teachers", "<u4").reshape(q, 10)
        print("previous fp:", np.sum(np.all(old == g[CONTROL][:, 5:], axis=1)), "ordered")
    else:
        _, _, j = (sci if name == "sci" else nf)(cfg.judgments)
    cfg.out.mkdir()
    for arch, data in [("gnu", g), ("ms", m)]:
        stats, rows = analyze(data, j)
        with (cfg.out/(arch+".csv")).open("x", newline="") as out:
            writer = csv.DictWriter(out, list(stats[0]))
            writer.writeheader()
            writer.writerows(stats)
        np.savez_compressed(cfg.out/(arch+".npz"), **rows)
        for r in stats:
            if arch == "gnu" and (r["route"] == "all" or (r["route"] == "scan" and r["limit"] == 128)):
                print(r["route"], r["codec"], r["top"], round(r["ndcg"], 6), r["full_large"])
    print("topics", q, "ordered tens per compiler", len(g)*q)
    receipt = dict(raw={p.name: sha(p) for p in files}, script=sha(Path(__file__)), n=n, q=q,
                   cells=len(g), changed={"_".join(map(str, k)): int(v) for k, v in mismatch.items() if v},
                   artifacts={p.name: sha(p) for p in cfg.out.iterdir()})
    with (cfg.out/"audit.json").open("x") as f:
        json.dump(receipt, f, indent=2)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("name", choices=("sci", "de", "nf"))
    parser.add_argument("--residual", action="store_true")
    for k in ("root", "judgments", "out"):
        parser.add_argument(k, type=Path)
    run(parser.parse_args())
