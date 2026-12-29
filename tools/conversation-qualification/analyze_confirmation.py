#!/usr/bin/env python3
"""100 new trials, separate from the exploration set. Keep all slow opens."""
from parallel import DBS, read, require
from analyze_current import stats
import json


def confirmation():
    raw = read("confirmation.jsonl")
    prior = {r["db"]: r["after"] for r in read("parallel.jsonl") if "after" in r}
    before = {r["db"]: r["before"] for r in raw if "before" in r}
    after = {r["db"]: r["after"] for r in raw if "after" in r}
    require(len(raw) == 604 and len(before) == 2 and before == after)
    require(all(before[db] == prior[db] for db in DBS))
    out = {}
    for db in DBS:
        out[db] = {}
        for n in (0, 4, 8):
            part = [r for r in raw if r["db"] == db and r.get("lanes") == n]
            require([r["trial"] for r in part] == list(range(100)))
            data = [r["result"] for r in part]
            time = "query_ms" if n else "read_ms"
            totals = [r["open_ms"] + r[time] for r in data]
            metrics = {"open_plus_query": stats(totals), "query": stats(r[time] for r in data),
                       "over_100": sum(x > 100 for x in totals),
                       "nearest_rank_p95": sorted(totals)[94], "p99": sorted(totals)[98]}
            if n:
                require(all(r["controls"] == 0 and r["threads"] == n for r in data))
                for key in ("open_ms", "cpu_ms", "scan_ms", "check_ms", "fold_ms", "page_ms",
                            "rss_kib", "ops", "rows", "capacity"):
                    metrics[key] = stats(r[key] for r in data)
            out[db][str(n)] = metrics
    return out


if __name__ == "__main__":
    print(json.dumps(confirmation(), indent=2))
