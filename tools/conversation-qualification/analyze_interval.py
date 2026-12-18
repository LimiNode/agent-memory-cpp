#!/usr/bin/env python3
"""Check all interval observations; do not sum unpaired percentiles."""
import argparse
import collections
import json
from analyze_current import stats


def require(value):
    if not value:
        raise ValueError("coverage, identity or numerical mismatch")


def read(path):
    with open(path, encoding="utf-8") as f:
        return [json.loads(row) for row in f]


def analyze(path, n):
    raw = read(path)
    controls = raw[0]["controls"][0]
    require(controls["pin"] and not controls["selected_off_page_detection"] and
            controls["audit_off_page_detection"] and controls["frontiers"] == 8)
    fixtures = {line["db"]: line for line in raw if "before" in line}
    require(len(fixtures) == 5)
    results = {}
    for db, preflight in fixtures.items():
        data = [x for x in raw if x.get("db") == db]
        require(preflight["before"] == data[-1]["after"])
        baseline = [x["baseline"] for x in data if "baseline" in x]
        require(len(baseline) == n and all(r["messages"] == 32 and not r["profile_enabled"] for r in baseline))
        out = {"paired_baseline_ms": stats(r["read_ms"] for r in baseline)}
        for distance in (0, 8, 64):
            samples = [x for x in data if x.get("distance") == distance]
            require([r["trial"] for r in samples] == list(range(n)))
            metrics = collections.defaultdict(list)
            for x, b in zip(samples, baseline):
                prefix, reuse, strict = x["results"]
                require(prefix["frontier"] + distance == b["generation"])
                require(reuse["distance"] == strict["distance"] == prefix["distance"] == distance)
                require(reuse["rows"] <= 2 + 4 * (distance + 32))
                for label in ("build_ms", "build_and_page_ms", "capacity_bytes", "open_ms"):
                    metrics[label].append(prefix[label])
                metrics["open_build_page_ms"].append(prefix["open_ms"] + prefix["build_and_page_ms"])
                for label, item in (("ready", reuse), ("audited", strict)):
                    for key in ("ms", "rows", "decodes"):
                        metrics[label + "_" + key].append(item[key])
                metrics["paired_build_ratio"].append(prefix["build_and_page_ms"] / b["read_ms"])
            out[str(distance)] = {label: stats(values) for label, values in metrics.items()}
        for line in data:
            if "maintenance" not in line:
                continue
            kept = line["maintenance"]
            require([s["frontier"] for s in kept] == list(range(baseline[0]["generation"] + 1,
                                                                baseline[0]["generation"] + 65)))
            for variant, rows in (("edit", 4), ("correction", 6)):
                part = [r for r in kept if r["variant"] == variant]
                require(len(part) == 32 and all(r["rows"] == rows for r in part))
                out[variant] = {k: stats(r[k] for r in part)
                                for k in ("write_ms", "update_ms", "combined_ms", "rows")}
        results[db] = out
    return results


def phases(path, count):
    groups = collections.defaultdict(list)
    for row in read(path):
        groups[row["path"] + "@" + str(row["frontier"])].append(row["result"])
    require(len(groups) == 11)
    result = {}
    for name, group in groups.items():
        require(len(group) == count)
        out = {k: stats(r[k] for r in group) for k in
               ("rewinds", "physical_rows", "frame_decodes", "digest_calls", "read_ms", "open_ms")}
        for key in group[0]["phase_ns"]:
            out[key] = stats(r["phase_ns"][key] / 1e6 for r in group)
        out["unassigned"] = stats((r["transaction_ns"] - sum(r["phase_ns"].values())) / 1e6
                                  for r in group)
        result[name] = out
    return result


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--trials", type=int, default=30)
    p.add_argument("--interval", default="interval.jsonl")
    p.add_argument("--deep")
    p.add_argument("--profiles", type=int, default=20)
    a = p.parse_args()
    print(json.dumps(phases(a.deep, a.profiles) if a.deep else analyze(a.interval, a.trials), indent=2))
