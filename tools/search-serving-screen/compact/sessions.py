"""Audit serving receipts offline; no DB, model, text or embeddings needed."""
import argparse
import csv
import json
from pathlib import Path
import numpy as np
from analyze import layout, summary, write
from binding import LOCKS
from layout_lab import fingerprint, record
from prepare_nf import require, sha
from profile_lab import expected, SHAPES


def activity(series):
    busy = ""
    if "host" in series:
        ticks = series["host"]
        idle, total = ticks["idle_ticks"], ticks["total_ticks"]
        if total and 0 <= idle <= total:
            busy = 1-idle/total
    elapsed_us = sum(s["us"] for s in series["samples"])
    return dict(host_busy=busy, thread_ratio=sum(
        s["thread_cpu_us"] for s in series["samples"])/elapsed_us)


def model_cost(models):
    # The binary inputs have one count per cell. In memory there is
    # additionally a terminal offset, plus the generated prefix directories.
    physical = resident = 0
    for head in [models["ivf"], *models["heads"]]:
        if not head["cells"]:
            require(not any(head.values()), "model without cells")
            continue
        resident += sum(v for k, v in head.items() if k.endswith("_bytes"))
        physical += head["posting_bytes"]-4 + head["means_bytes"]
        for prefix in ("ff_side", "bank"):
            extra = head[prefix+"_bytes"] - 4*(1+head["cells"])
            require(extra >= 0, "route prefix")
            physical += extra
    return dict(model_bytes=models["codec"]+models["thresholds"],
                index_file_bytes=physical, index_tables=resident)


def read(path):
    return json.loads(path.read_bytes())


def identity(spec):
    key = spec["first"], spec["last"], spec["a"], spec["b"] if spec["split"] else None
    return next(k for k, v in SHAPES.items() if v == key)


def inspect(item, path, source, gold, label, rows, orders):
    evidence = read(path)
    args = evidence["args"]
    r = evidence["receipt"]
    spec = item["spec"]
    tag = args["route"]
    require(evidence["inputs"] == LOCKS[source] and evidence["oracle"] == gold["sha"] and
            spec == args["spec"] and spec["identity"] == fingerprint(item["inputs"]) and
            r["initial"] == item["create"]["initial"] and
            set(args) == {"books", "dir", "disk", "index", "jobs", "pressure",
                          "q", "queries", "route", "spec"}, "fixture or model drift")
    sizes = model_cost(r["models"])
    file = r["initial"]["file"]
    session = dict(batch=label, layout=identity(spec), page=spec["page"],
                   case=path.name.split(".")[0], route=tag, first=spec["first"],
                   last=spec["last"], ws_limit=args["pressure"], active=r["initial"]["active"],
                   file=file, **sizes, full=file+sizes["model_bytes"]+sizes["index_file_bytes"],
                   open_us=r["open_us"], load_us=r["load_us"], post_load=r["load"]["private"],
                   open_drive=r["open_drive_bytes"], load_drive=r["load_drive_bytes"],
                   post_valid=r["after"]["mapped_valid"], post_pages=r["after"]["mapped_pages"])
    for i, (job, turn) in enumerate(zip(args["jobs"], r["series"], strict=True)):
        samples = turn["samples"]
        n, limit, count = job["eligible"], job["limit"], job["count"]
        require(job == turn["params"] and len(samples) == count*job["reps"] > 1, "missing sample")
        top = np.asarray([s["top"] for s in samples])
        require(top.shape == (len(samples), 10) and (np.diff(np.sort(top, axis=1), axis=1)>0).all()
                and top.min()>=0 and top.max()<n and
                np.array_equal(top, np.tile(top[:count], (job["reps"], 1))), "invalid list")
        oracle = expected(spec, tag, limit)
        if n == spec["rows"]:
            require(turn["oracle"] == oracle and np.array_equal(top[:count], gold["ids"][oracle][:count, 5:15]),
                    "reference mismatch")
        else:
            require("oracle" not in turn and tag == "none", "mismatched scope")
        # Also compare every shared prefix across layouts, plans and compilers.
        prefix = orders.setdefault((oracle, n), top[:count])
        shared = min(count, len(prefix))
        require(np.array_equal(top[:shared], prefix[:shared]), "different layout results")
        if count > shared:
            orders[oracle, n] = top[:count]
        staged = job.get("stage", False)
        if staged:
            require(all(s["copied"] >= n*96 and s["adc_tiles"] == (n+511)//512 for s in samples),
                    "staging extent")
        stats = dict(**session, job=i, eligible=n, limit=limit, sweep=job["sweep"], stage=staged,
                     oracle=oracle if n == spec["rows"] else "", count=count, reps=job["reps"],
                     first_call_us=samples[0]["us"] if i == 0 else "", job_first_us=samples[0]["us"],
                     drive_read=turn["drive_read"], drive_ops=turn["drive_ops"],
                     peak_private=max(s["private"] for s in samples),
                     peak_ws=turn["process"]["peak_ws"], faults=turn["process"]["faults"],
                     read=turn["process"]["process_read"], serve_sha=item["tools"]["serve"])
        require(all(0<s["us"] and np.isfinite(s["us"]) and s["records"]>0 for s in samples), "sample")
        stats.update(activity(turn))
        # Always drop one job-start observation (including the first call).
        for field in ("us", "prep_us", "route_us", "adc_or_int8_us", "final_us",
                      "bytes", "records", "copied", "filter_records", "filter_bytes",
                      "probes", "visits", "lut", "listed_buffers", "working_set", "faults"):
            summary(stats, field, [x[field] for x in samples[1:]])
        for key in ("adc_tiles", "adc_views"):
            stats[key] = samples[0].get(key, "")
        if stats["oracle"]:
            # Always join the complete quality population, not a repeatedly timed subset.
            stats.update(gold["stats"][oracle])
        else:
            stats.update(dict.fromkeys(next(iter(gold["stats"].values())), ""))
        rows.append(stats)


def collect(cfg):
    roots = []
    actual = []
    orders = {}
    evidence = {}
    audit = cfg.audit or cfg.root/("audit-"+cfg.source)
    index = read(audit/"audit.json")
    require(not index["changed"] and
            all(sha(audit/k) == v for k, v in index["artifacts"].items()), "oracle drift")
    with (audit/"gnu.csv").open(newline="") as src:
        stats = {f"{v['route']}_{v['limit']}_{v['codec']}":
                 {"quality_"+k: v[k] for k in ("queries", "top", "routed", "kept",
                     "order", "ndcg", "mrr", "full_large", "local_large")}
                 for v in csv.DictReader(src)}
    with np.load(audit/"gnu.npz") as f:
        gold = dict(sha=index["artifacts"]["gnu.npz"], stats=stats, ids=dict(f))
    require(len(set(cfg.batches)) == len(cfg.batches), "duplicate batch")
    for label in cfg.batches:
        dirs = sorted((cfg.root/label).iterdir())
        require(dirs and all(d.is_dir() for d in dirs), "incomplete run")
        for d in dirs:
            item = read(d/"evidence.json")
            require(item["spec"]["rows"] == index["n"] and
                    set(item["results"]) == {p.name for p in d.glob("*.json") if p.name != "evidence.json"},
                    "incomplete fixture")
            roots.append(dict(batch=label, layout=identity(item["spec"]), **layout(d)))
            sessions = sorted(d.glob("*.series.json"))
            require(sessions, "missing session")
            evidence[label+"/"+d.name] = sha(d/"evidence.json")
            for path in sessions:
                inspect(item, path, cfg.source, gold, label, actual, orders)
    cfg.out.mkdir(exist_ok=False)
    write(cfg.out/"storage.csv", roots)
    write(cfg.out/"serving.csv", actual)
    sizes = dict(fixtures=len(roots), jobs=len(actual),
                 observations=sum(r["us_n"]+1 for r in actual),
                 matched=sum(r["us_n"]+1 for r in actual if r["oracle"]),
                 writes=sum(r["writers"] for r in roots))
    record(cfg.out/"audit.json", dict(**sizes, evidence=evidence, script=sha(Path(__file__)),
           oracle=gold["sha"], inputs=LOCKS[cfg.source], tables={k:sha(cfg.out/k)
               for k in ("storage.csv", "serving.csv")}))
    print(sizes)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("root", type=Path)
    p.add_argument("source", choices=LOCKS)
    p.add_argument("out", type=Path)
    p.add_argument("batches", nargs="+")
    p.add_argument("--audit", type=Path, help="override for audit.py --residual")
    collect(p.parse_args())
