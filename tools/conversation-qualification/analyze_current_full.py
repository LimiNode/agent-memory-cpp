#!/usr/bin/env python3
"""Verify coverage before reporting percentiles. No third-party modules."""
import argparse
import collections
import json
import math
from pathlib import Path
from statistics import median

from run_current_full import COLD, SCALE, RACES, WARMUPS, WALKS, NORMAL, LARGE, WIDTHS, require


def summary(values):
    v = sorted(values)
    require(v and all(math.isfinite(x) and x >= 0 for x in v), "missing or invalid observations")
    return dict(n=len(v), median=median(v), p95=v[int(.95 * (len(v) - 1))],
                p99=v[int(.99 * (len(v) - 1))], worst=v[-1])


def cases(path):
    rows = [json.loads(line) for line in path.read_text().splitlines()]
    name = rows[0]["suite"]
    require(name == path.stem, name)
    body = rows[1:]
    if name != "controls" and not name.startswith("seed"):
        require(body[0]["before"] == body[-1]["after"] and body[0]["before"], "fixture drift")
        body = body[1:-1]
    require(body and all(r["exit"] == (70 + int(r["cmd"][-1]) if r["stage"] == "boundary" else 0)
                         for r in body), "unexpected exit")
    return name, body


def groups(rows, keys):
    result = collections.defaultdict(list)
    for r in rows:
        result[tuple(r[k] for k in keys)].append(r)
    return result


def success(r, roots, edits, lanes, cold):
    count = roots * (edits + 1)
    require(r["status"] == "Partial" and r["generation"] == count + 1 and
            r["messages"] == 32 and r["continuation"] and r["attempts"] == 1, r)
    require(r["pages"] == roots // 32 and r["seen"] == roots and
            len(r["page_ns"]) == r["pages"] and r["cache_bytes"] > 0, "walk")
    require(r["hits"] == r["pages"] - int(cold) and r["max_next_rows"] == 2 and
            r["walk_rows"] == 2 * r["pages"] + (2 * count if cold else 0), "page work")
    require(r["walk_decoded"] == (count if cold else 0) and
            r["walk_batch_verified"] == (count if lanes and cold else 0), "wrong lane fallback")


def timings(body, large):
    buckets = groups(body, ("roots", "edits", "lanes"))
    trials = SCALE if large else COLD
    require(set(buckets) == {(n, e, w) for n, e in (LARGE if large else NORMAL) for w in WIDTHS},
            "timing coverage")
    for (n, e, w), records in sorted(buckets.items()):
        cold = [v for v in records if v["stage"] == "cold"]
        warm = [v for v in records if v["stage"] == "warm"]
        memory = [v for v in records if v["stage"] == "memory"]
        require(sorted(r["trial"] for r in cold) == list(range(trials)) and
                len(warm) == len(memory) == 1 and len(records) == trials + 2, "trials")
        require(all(len(r["data"]) == 1 for r in cold), "cold process count")
        c = [r["data"][0] for r in cold]
        full = warm[0]["data"]
        require([r["trial"] for r in full] == list(range(-WARMUPS, WALKS)), "warm trials")
        for r in c:
            success(r, n, e, w, True)
        for i, r in enumerate(full):
            success(r, n, e, w, i == 0)
        warm = full[WARMUPS:]
        samples = memory[0]["memory"]
        require(samples and memory[0]["data"][0]["messages"] == 32, "no memory samples")
        yield dict(roots=n, edits=e, lanes=w, refusals=0, cache_bytes=c[0]["cache_bytes"],
                   open_ms=summary(r["open_ms"] for r in c),
                   read_ms=summary(r["read_ms"] for r in c),
                   first_ms=summary(r["open_ms"] + r["read_ms"] for r in c),
                   first_cpu_ms=summary(r["open_cpu_ms"] + r["read_cpu_ms"] for r in c),
                   first_walk_ms=summary(r["open_ms"] + r["walk_ms"] for r in c),
                   warm_walk_ms=summary(r["walk_ms"] for r in warm),
                   warm_page_ms=summary(t / 1e6 for r in warm for t in r["page_ns"]),
                   walk_cpu_ms=summary(r["walk_cpu_ms"] for r in c),
                   frame_bytes=c[0]["decoded_bytes"], physical_rows=c[0]["rows"],
                   physical_bytes=c[0]["bytes"], peak_logical=c[0]["peak_logical_bytes"],
                   max_rss_kib=max(r["rss_high_kib"] for r in c),
                   sampled_anon_kib=max(r["RssAnon"] for r in samples),
                   sampled_file_kib=max(r["RssFile"] for r in samples),
                   samples=len(samples), max_sample_gap_ms=max(
                       ((b["ns"] - a["ns"]) / 1e6 for a, b in zip(samples, samples[1:])), default=0))


def races(body):
    buckets = groups(body, ("roots", "edits", "lanes", "cache"))
    require(set(buckets) == {(n, e, w, c) for n, e in NORMAL for w in WIDTHS for c in (0, 64)}, "races")
    for (n, e, w, c), block in sorted(buckets.items()):
        for writer in (0, 1):
            trials = [r for r in block if r["data"][0]["writer"] == writer]
            require(sorted(r["trial"] for r in trials) == list(range(RACES)), "race trials")
            runs = [r["data"][0] for r in trials]
            count = n * (e + 1)
            reads = []
            overlaps = 0
            for r in runs:
                require(len(r["readers"]) == 4 and r["frontier"] == count + 1, "race shape")
                for q in r["readers"]:
                    old = q["generation"] == count + 1
                    size = q["generation"] - 1
                    require(old or (writer and size == count + 1), "reader frontier")
                    if q["hit"]:
                        require(c and q["rows"] == 2 and not q["batch_verified"], "wrong hit")
                    else:
                        require(q["rows"] == 2 + 2 * size and q["batch_verified"] == (size if w else 0),
                                "wrong first fold")
                    reads.append(q)
                    overlaps += int(writer and old and q["start"] <= r["writer_end"] < q["end"])
            yield dict(roots=n, lanes=w, cache=c, writer=writer,
                       wall_ms=summary(r["wall_ms"] for r in runs),
                       cpu_ms=summary(r["cpu_ms"] for r in runs),
                       writer_ms=summary(r["writer_end"] - r["writer_start"] for r in runs) if writer else None,
                       read_ms=summary(q["end"] - q["start"] for q in reads),
                       max_rss_kib=max(r["rss_high_kib"] for r in runs),
                       hits=sum(q["hit"] for q in reads), readers=len(reads), old_pin_spanning_ack=overlaps)


def limits(body, large):
    for n, e in (LARGE if large else NORMAL):
        runs = [r for r in body if r["roots"] == n]
        count = n * (e + 1)
        retry = [r for r in runs if r["stage"] == "retry"]
        samples = [r for r in runs if r["stage"] == "limit"]
        require(len(retry) == (0 if large else 10) and len(samples) == (5 if large else 28),
                "budget coverage")
        observations = []
        for r in retry:
            pages = r["data"]
            require(len(pages) == 13 and [p["attempt"] for p in pages] == list(range(13)), "attempt count")
            for i, p in enumerate(pages):
                refused = i < 11 or (i == 12 and not r["cache"])
                require(p["generation"] == count + 1 and p["continuation"] and
                        p["status"] == ("BudgetExhausted" if refused else "Partial") and
                        p["messages"] == (0 if refused else 32) and
                        p["rows"] == (8196 if refused else 2 if i == 12 else 2 * count + 2), "retry")
        for r in samples:
            p, = r["data"]
            default = r["profile"] == "default"
            refused = r["budget"] < count or (large and (default or (r["profile"] != "scale" and n == 131072)))
            require((p["status"], p["messages"]) == (("BudgetExhausted", 0) if refused else ("Partial", 32)),
                    (n, r["cmd"], p))
            if refused:
                require(not p["cache_bytes"] and not p["hits"] and p["seen"] == 0, "partial cache published")
            else:
                hit = r["cache"] == (256 if large else 64)
                require(p["seen"] == 64 and p["pages"] == 2 and p["hits"] == int(hit) and
                        p["max_next_rows"] == (2 if hit else 2 * count + 2), "second page")
            observations.append(p["status"])
        yield dict(roots=n, paths=len(samples), retry_paths=len(retry),
                   refusals=observations.count("BudgetExhausted"), delivered=observations.count("Partial"))


def controls(body):
    faults = [r for r in body if r["stage"] == "fault"]
    require(len(faults) == 20 and all(r["data"][0]["hot_hit_skipped_damage"] and
            r["data"][0]["after_eviction_refusals"] == 2 and r["data"][0]["reopen_refused"]
            for r in faults), "damage evidence")
    require({(r["lanes"], d["missing"], d["generation_row"]) for r in faults for d in r["data"]} ==
            {(w, m, g) for w in WIDTHS for m in (0, 1) for g in (0, 1)}, "missing fault arm")
    require([r["exit"] for r in body if r["stage"] == "boundary"] == [71, 72, 73], "missing crash")
    recovered = [r["data"][0] for r in body if r["stage"] == "recover"]
    require([d["recovered_frontier"] for d in recovered] == [100, 101, 101] and all(
            d["retry_generation"] == 101 and d["gap_refused"] and not d["duplicate"] for d in recovered),
            "recovery evidence")
    cp, = [r["data"][0] for r in body if r["stage"] == "checkpoint"]
    require(cp["proofs"] == 96 and not cp["proof_scrubs_unread_data"] and cp["audit_off_page_detection"],
            "tree proof")
    yield dict(damage=len(faults), checkpoint=cp, recoveries=recovered)


def verify(body, large):
    for n, e in (LARGE if large else NORMAL):
        runs = [r for r in body if r["stage"] == "parity" and r["roots"] == n]
        require(sorted(r["lanes"] for r in runs) == list(WIDTHS), "parity coverage")
        require(all(r["data"] == [dict(pages=n // 32, verified=n,
                    rows=2 * n * (e + 1) + 2 * (n // 32))] for r in runs), "parity work")
        yield dict(roots=n, pages=n // 32, paths=len(runs))


def maintain(body):
    require({r["roots"] for r in body} == {2048, 32768}, "maintenance fixtures")
    for r in body:
        require([v["index"] for v in r["data"]] == list(range(64)), "maintenance trial count")
        for (kind,), values in groups(r["data"], ("variant",)).items():
            require(len(values) == 32 and kind in ("edit", "correction"), "write kind")
            yield dict(roots=r["roots"], operation=kind, rows=summary(x["rows"] for x in values),
                       commit_ms=summary(x["write_ms"] for x in values),
                       update_ms=summary(x["update_ms"] for x in values),
                       combined_ms=summary(x["combined_ms"] for x in values))


def analyze(name, rows):
    mode = name.split("-")[0]
    if mode in ("controls", "races", "maintain"):
        return {"controls": controls, "races": races, "maintain": maintain}[mode](rows)
    return {"time": timings, "verify": verify, "limits": limits}[mode](rows, name.endswith("-large"))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("logs", nargs="+", type=Path)
    for path in p.parse_args().logs:
        name, rows = cases(path)
        for result in analyze(name, rows):
            print(json.dumps(dict(suite=name, **result), allow_nan=False, separators=(",", ":")))
