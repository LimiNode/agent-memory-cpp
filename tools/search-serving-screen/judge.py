"""Join relevance only after ranking. Retain all incomplete queries and raw observations."""
import argparse
import json
import math
from pathlib import Path

import numpy as np

from prepare_nf import collection, require, sha


def read(path):
    return json.loads(path.read_bytes())


def rows(record):
    result = {}
    seen = set()
    populations = {}
    schedule = record["parameters"]
    require(schedule["action"] == "run" and record["activation"] is False, "wrong experiment")
    require(len(record["fields"]) == len(set(record["fields"])), "duplicate column")
    count = schedule.get("count", 323 if record["population"] == 3633 else 32)
    eligible = schedule.get("eligible",record["population"])
    require(type(eligible) is int and 10 <= eligible <= record["population"] and
            ("eligible" in schedule) == (schedule["suite"] in ("scope","filter")),
            "wrong eligibility")
    for batch in record["batches"]:
        name = batch["arm"]
        identity = (name, batch["pass"])
        require(identity not in seen and 0 <= identity[1] < schedule["reps"], "duplicate batch")
        seen.add(identity)
        current = set()
        for raw in batch["samples"]:
            r = dict(zip(record["fields"], raw, strict=True))
            i = r["query"]
            require(type(i) is int and i not in current and 0 <= i < count and
                    math.isfinite(r["total"]) and r["total"] >= 0, "query schedule")
            current.add(i)
            hits = r["hits"]
            ids = [doc for doc, score in hits]
            require(len(set(ids)) == len(ids) <= 10 and
                    all(type(d) is int and 0 <= d < eligible for d in ids)
                    and all(math.isfinite(s) for d, s in hits) and
                    sorted(hits, key=lambda x: (-x[1], x[0])) == hits, "bad output")
            require(name == "bm25" or len(ids) == min(10, r["pool"] if "-" in name else 10),
                    "wrong result size")
            require(type(r["complete"]) is bool, "missing coverage")
            if "-" in name:
                cap = int(name.split("-")[2])
                require(0 <= r["pool"] <= cap <= record["population"] and
                        r["complete"] == (r["pool"] == cap) and r["duplicates"] >= 0 and
                        r["entries"] == r["pool"]+r["duplicates"], "bad candidate coverage")
            else:
                require(r["complete"] and r["pool"] == 0, "incomplete scan")
            identity_key = (name, i)
            signature = [hits, r["pool"], r["complete"]]
            require(populations.setdefault(identity_key, signature) == signature, "unstable rank")
            result.setdefault(name, []).append(r)
        require(len(current) == count, "short run")
    require(result and len(seen) == len(result)*schedule["reps"], "missing pass")
    if "only" in schedule:
        require(len(schedule["only"]) == len(result) and set(schedule["only"]) == result.keys(),
                "incomplete arm set")
    return result


def relevance(ids, judgments):
    def gain(grades):
        return sum((2**g-1)/math.log2(i+2) for i, g in enumerate(grades))
    gold = gain(sorted(judgments.values(), reverse=True)[:10])
    grades = [judgments.get(i, 0) for i in ids]
    return (gain(grades)/gold if gold else 0,
            next((1/i for i, g in enumerate(grades, 1) if g > 0), 0))


def compare(data, baseline):
    for name in data.keys() & baseline.keys():
        ref = {r["query"]: r for r in baseline[name]}
        for row in data[name]:
            expected = ref[row["query"]]
            require(all(row[k] == expected[k] for k in ("hits", "complete", "pool")),
                    f"mismatch {name} query {row['query']}")


def quantiles(xs):
    return np.percentile(xs, [50, 95, 99]).tolist()

def evaluate(record, data, exact, labels=None):
    teachers = {r["query"]: [h[0] for h in r["hits"]] for r in exact}
    result = {}
    for key, items in data.items():
        queries = {v["query"]: v for v in items}
        metric = []
        matches = []
        for i, row in sorted(queries.items()):
            ids = [x[0] for x in row["hits"]]
            matches.append(len(set(ids).intersection(teachers[i])))
            if labels is not None:
                metric.append([*relevance(ids, labels[i]), *relevance(teachers[i], labels[i])])
        batches = [x for x in record["batches"] if x["arm"] == key]
        stats = dict(count=len(queries), samples=len(items), teachers=sum(matches),
                     retention=sum(matches)/(len(matches)*10),
                     incomplete=sum(not v["complete"] for v in queries.values()),
                     short=sum(len(v["hits"]) < 10 for v in queries.values()),
                     throughput=len(items)*1e6/sum(b["wall_us"] for b in batches))
        for name in ("total", "scan", "prepare", "route", "final", "output", "coarse", "refine", "merge"):
            stats[name] = quantiles([v[name] for v in items])
        for name in ("bytes", "records", "owning", "decoded", "allocated_bytes", "allocations",
                     "duplicates", "entries", "reused", "fp_dots", "coarse_dots", "fine_dots", "model"):
            stats[name] = float(np.mean([v[name] for v in items]))
        for name in ("faults", "process_read", "process_write", "thread_cpu_us", "commits"):
            stats[name] = sum(b[name] for b in batches)
        for name in ("working_set", "private", "peak_ws"):
            stats[name] = max(b[name] for b in batches)
        if labels is not None:
            stats["quality"] = {}
            values = np.asarray(metric)
            for column, name in enumerate(("ndcg", "mrr")):
                delta = values[:, column] - values[:, column+2]
                stats["quality"][name] = dict(mean=float(values[:, column].mean()),
                    delta=float(delta.mean()), worse=int((delta < -1e-12).sum()),
                    better=int((delta > 1e-12).sum()), large=int((delta <= -.1+1e-12).sum()),
                    p05=float(np.percentile(delta, 5)), worst=float(delta.min()),
                    query=int(np.argmin(delta)))
            stats["per_query"] = np.column_stack((matches, values)).tolist()
        result[key] = stats
    return result


def summarize(path, baseline, labels):
    report = read(path)
    data = rows(report)
    reference = rows(read(baseline)) if baseline else data
    compare(data, reference)
    for name in data:
        if name.endswith("-ref") or name == "exact_scalar":
            base = "exact" if name == "exact_scalar" else name[:-4]
            compare({base: data[name]}, {base: data[base]})
    summary = evaluate(report, data, reference["exact"], labels)
    return dict(schema=1, source=sha(Path(__file__)), raw=sha(path), reference=sha(baseline or path),
                n=report["population"], parameters=report["parameters"], arms=summary)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--nf", type=Path)
    args = parser.parse_args()
    result = summarize(args.raw, args.baseline, collection(args.nf)[2] if args.nf else None)
    with args.output.open("x", encoding="utf-8") as f:
        print(json.dumps(result, sort_keys=True, allow_nan=False), file=f)
