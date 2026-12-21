#!/usr/bin/env python3
"""Check identities and reflect all valid trials, including timing outliers."""
import json
from analyze_interval import read, require
from analyze_current import stats
from parallel import DBS, LANES


def report():
    raw = read("parallel.jsonl")
    before = {r["db"]: r["before"] for r in raw if "before" in r}
    after = {r["db"]: r["after"] for r in raw if "after" in r}
    require(len(raw) == 340 and len(before) == 7 and before == after)
    controls = [r for r in raw if "pin" in r]
    require(len(controls) == 26 and sum(r["check"]["controls"] for r in controls) == 42)
    for r in controls:
        require(r["pin"] == r["check"]["frontier"])
    out = {}
    for db in DBS:
        out[db] = {}
        for n in LANES:
            part = [r for r in raw if r["db"] == db and r.get("lanes") == n]
            require([r["trial"] for r in part] == list(range(30)))
            data = [r["result"] for r in part]
            time = "query_ms" if n else "read_ms"
            totals = [r["open_ms"] + r[time] for r in data]
            metrics = {"open_plus_query": stats(totals), "query": stats(r[time] for r in data),
                       "over_100": sum(x > 100 for x in totals),
                       "nearest_rank_p95": sorted(totals)[28]}
            if n:
                require(all(r["controls"] == 0 and r["threads"] == n for r in data))
                for key in ("open_ms", "cpu_ms", "scan_ms", "check_ms", "fold_ms", "page_ms",
                            "rss_kib", "ops", "rows", "capacity"):
                    metrics[key] = stats(r[key] for r in data)
            out[db][str(n)] = metrics
    return out


if __name__ == "__main__":
    print(json.dumps(report(), indent=2))
