"""Cross-run sensitivity. Do not select or average away the slower run."""
import argparse
import csv
from pathlib import Path
import numpy as np
from analyze import write
from comparisons import validate
from layout_lab import record
from prepare_nf import require, sha
from sessions import identity, read


NAMES = {"fp", "fp128", "half", "int8", "int128", "exact", "exact128",
         "adc-int8", "adc-wide-int8", "split", "base128"}
SERIES = (("measured", "contrasts", {"cf-scans", "cf-hybrid", "cf-pq"}),
          ("sensitivity", "controls", {"s-sensitivity"}))


def bound(root, runs, comparison, selected):
    source = root/runs/"audit.json"
    audits = read(source)
    table = read(root/comparison/"index.json")
    require(table["input"] == sha(source) and all(sha(root/comparison/p) == h
            for p, h in table["tables"].items()), "changed comparison")
    matched = {}
    for folder, expected in audits["evidence"].items():
        if folder.split("/")[0] not in selected:
            continue
        path = root/folder/"evidence.json"
        require(sha(path) == expected, "changed trial")
        receipt = read(path)
        key = identity(receipt["spec"])
        if key in NAMES:
            require(receipt["spec"]["page"] == 4096 and key not in matched, "wrong fixture")
            matched[key] = path.parent
    require(set(matched) == NAMES, "missing layout")
    return matched

def same_work(key, a, b):
    sources = []
    for path in (a, b):
        evidence = read(path/"evidence.json")
        sources.append({s for s in evidence["results"] if s.endswith(".series.json")})
    require(sources[0] == sources[1] and "none-ranges.series.json" in sources[0], "series mismatch")
    checked = 0
    for series in sorted(sources[0]):
        left, right = (validate(path/series)[1] for path in (a, b))
        require(all(left["args"][k] == right["args"][k] for k in ("spec", "route", "jobs", "pressure"))
                and all(left[k] == right[k] for k in ("inputs", "oracle")), "different requests")
        for l, r in zip(left["receipt"]["series"], right["receipt"]["series"], strict=True):
            require(l["params"] == r["params"], "mismatched populations")
            for x, y in zip(l["samples"], r["samples"], strict=True):
                require(all(x[k] == y[k] for k in ("top", "records", "bytes", "probes", "visits")),
                        (key, series, "order or exposure changed"))
                checked += 1
    return checked


def rows(root, label, keys):
    result = {}
    for _, comparison, allowed in SERIES:
        with (root/comparison/(label+".csv")).open(newline="") as src:
            for row in csv.DictReader(src):
                if row["batch"] in allowed and row["layout"] in NAMES:
                    key = tuple(row[k] for k in keys)
                    cell = result.setdefault(key, {})
                    require(comparison not in cell, "repeated cell")
                    cell[comparison] = row
    for key, cell in sorted(result.items()):
        yield dict(zip(keys, key, strict=True)), cell["contrasts"], cell["controls"]

def crossover(root):
    pairs = {}
    for spec, a, b in rows(root, "ranges", ("layout", "eligible", "baseline")):
        if spec["layout"] not in ("fp", "fp128"):
            pairs.setdefault((spec["layout"], int(spec["eligible"])), {})[spec["baseline"]] = (a, b)
    grid = []
    for (name, n), points in sorted(pairs.items()):
        hits = {(int(r["hits"]), int(r["ordered"])) for pair in points.values() for r in pair}
        require(set(points) == {"fp", "fp128"} and len(hits) == 1, "reference disagreement")
        members, ordered = hits.pop()
        stat = dict(layout=name, eligible=n, hits_of_320=members, orders_of_32=ordered)
        for i, series in enumerate(("first", "repeat")):
            controls = [p[i] for p in points.values()]
            for k in ("p50", "p95", "p99"):
                stat[series+"_"+k+"_worst_ratio"] = max(float(r["b_"+k])/float(r["a_"+k])
                                                         for r in controls)
            stat[series] = all(r["signal"] == "True" for r in controls)
        stat["agree"] = stat["first"] and stat["repeat"]
        stat["incl_p99"] = stat["agree"] and max(stat[t+"_p99_worst_ratio"]
                                                 for t in ("first", "repeat")) < 1.
        grid.append(stat)
    cutoffs = []
    for name in sorted(NAMES-{"fp", "fp128"}):
        subset = [r for r in grid if r["layout"] == name]
        require(len(subset) == 20, "incomplete sizes")
        row = dict(layout=name)
        for metric in ("first", "repeat", "agree", "incl_p99"):
            row[metric+"_earliest"] = next((r["eligible"] for r in subset if r[metric]), "")
            row[metric+"_suffix"] = next((r["eligible"] for i, r in enumerate(subset)
                                          if all(x[metric] for x in subset[i:])), "")
        cutoffs.append(row)
    return grid, cutoffs


def frontier(root):
    labels = ("layout", "route", "limit", "sweep", "stage")
    metrics = ("us_p50", "us_p95", "us_p99", "write")
    points = []
    for item, a, b in rows(root, "pareto", labels):
        for k in ("bytes", "hits", "ordered", "ndcg", "mrr", "large", "us_n"):
            require(a[k] == b[k], (k, "changed result"))
            item[k] = a[k]
        for k in metrics:
            x, y = float(a[k]), float(b[k])
            item["first_"+k], item["repeat_"+k], item["max_"+k] = x, y, max(x, y)
        points.append(item)

    def coordinates(point):
        return np.array([*[point["max_"+k] for k in metrics],
                         float(point["bytes"]), -float(point["hits"]), -float(point["ordered"]),
                         -float(point["ndcg"]), -float(point["mrr"]), float(point["large"])])

    for p in points:
        v = coordinates(p)
        p["nondominated_max"] = not any(np.all(coordinates(q) <= v) and np.any(coordinates(q) < v)
                                         for q in points)
    return points

def evaluate(root, output):
    a, b = [bound(root, *batch) for batch in SERIES]
    checked = {k: same_work(k, a[k], b[k]) for k in sorted(NAMES)}
    grid, cutoffs = crossover(root)
    points = frontier(root)
    output.mkdir(exist_ok=False)
    for name, items in (("sizes", grid), ("crossovers", cutoffs), ("frontier", points)):
        write(output/(name+".csv"), items)
    record(output/"index.json", dict(checked=checked, comparisons={
        name: sha(root/name/"index.json") for _, name, _ in SERIES},
        tables={p.name: sha(p) for p in output.glob("*.csv")}, script=sha(Path(__file__))))
    print(sum(checked.values()), "matched observations;", len(points), "shared plans")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("root", type=Path)
    p.add_argument("out", type=Path)
    args = p.parse_args()
    evaluate(args.root, args.out)
