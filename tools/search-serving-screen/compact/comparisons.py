"""Descriptive crossover and paired engineering controls, not policy tuning."""
import argparse
import csv
from pathlib import Path
import numpy as np
from analyze import summary, write
from layout_lab import record
from prepare_nf import require, sha
from sessions import identity, read


def latency(job):
    samples = job["samples"]
    return np.array([s["us"] for s in samples[1:]], dtype=float)


def paired(lhs, rhs):
    # Reduce repeated exposures to one timing per topic before resampling.
    # This measures variation across these queries, not machine-to-machine
    # or session-to-session variation. Drop topic zero on every pass.
    require(lhs.shape == rhs.shape and lhs.ndim == 2, "wrong pairing")
    a, b = [np.median(t[:,1:], axis=0) for t in (lhs, rhs)]
    random = np.random.default_rng(20261221)
    group = random.integers(len(a), size=(2000, len(a)))
    delta = np.median(b[group] - a[group], axis=1)
    lo, hi = np.percentile(delta, [2.5, 97.5])
    return dict(paired_topics=len(a), b_wins=int((b<a).sum()),
                b_minus_a_us=np.median(b-a), lo=lo, hi=hi)


def costs(s):
    v = [r["us"] for r in s["samples"]]
    return np.array(v).reshape(-1, s["params"]["count"])


def validate(path):
    item = read(path.parent/"evidence.json")
    require(sha(path)==item["results"][path.name], "changed receipt")
    return identity(item["spec"]), read(path)

def abba(batch, name, data):
    route = data["args"]["route"]
    action = "stage" if route == "none" else "sweep"
    jobs = data["receipt"]["series"]
    require(len(jobs)==4 and [r["params"][action] for r in jobs]==[False,True,True,False] and
            len({r["oracle"] for r in jobs})==1, "not ABBA")
    a,b = [np.vstack([costs(jobs[i]) for i in ids]) for ids in ((0,3),(1,2))]
    stat = dict(batch=batch, layout=name, route=route, variant=action, **paired(a,b))
    for label, idx in (("a",(0,3)), ("b",(1,2))):
        summary(stat, label, np.concatenate([latency(jobs[i]) for i in idx]))
        for field in ("records", "copied", "bytes", "listed_buffers", "adc_tiles"):
            stat[label+"_"+field] = np.median([s[field] for i in idx for s in jobs[i]["samples"]])
    for i, job in enumerate(jobs):
        stat[f"pass_{i}"] = np.median(latency(job))
    return stat


def ranges(batch, name, data, reference, against):
    output = []
    for job, ref in zip(data["receipt"]["series"], reference, strict=True):
        n = job["params"]["eligible"]
        require(n == ref["params"]["eligible"], "scope mismatch")
        pairs = paired(costs(ref), costs(job))
        top, truth = (np.array([s["top"] for s in x["samples"][:32]]) for x in (job, ref))
        hits = (top[:,:,None]==truth[:,None,:]).any(axis=2).sum()
        row = dict(batch=batch, layout=name, baseline=against, eligible=n, hits=hits,
                   ordered=int((top==truth).all(axis=1).sum()), **pairs)
        for label, point in (("a", ref), ("b", job)):
            summary(row, label, latency(point))
        row["signal"] = row["b_p50"]<row["a_p50"] and row["b_p95"]<row["a_p95"] and row["hi"]<0
        output.append(row)
    return output

def startup(batch, name, data):
    r = data["receipt"]
    first = r["series"][0]
    params = first["params"]
    row = dict(batch=batch, layout=name, route=data["args"]["route"],
               limit=params["limit"], sweep=params["sweep"], stage=params.get("stage",False),
               open_us=r["open_us"], load_us=r["load_us"], first=first["samples"][0]["us"])
    cost = latency(first)
    row["warm_mean_us"] = np.mean(cost)
    for count in (1,10,100,1000):
        row["est_avg_us_"+str(count)] = (row["open_us"]+row["load_us"]+row["first"]+
                                        (count-1)*row["warm_mean_us"])/count
    return row


def frontier(root):
    receipt = read(root/"audit.json")
    require(all(sha(root/p)==h for p,h in receipt["tables"].items()), "summary changed")
    with (root/"storage.csv").open(newline="") as f:
        layouts = {(r["batch"],r["layout"]): float(r["update_process_write_p50"])
                   for r in csv.DictReader(f)}
    points = []
    with (root/"serving.csv").open(newline="") as f:
        for r in csv.DictReader(f):
            if r["case"] not in ("none","ivf393","ff8192") or int(r["count"])!=152:
                continue
            key = r["batch"], r["layout"]
            metric = dict(write=layouts[key], bytes=int(r["full"]), hits=int(r["quality_top"]),
                          ordered=int(r["quality_order"]), ndcg=float(r["quality_ndcg"]),
                          mrr=float(r["quality_mrr"]), large=int(r["quality_full_large"]))
            identity_fields = ("batch","layout","route","limit","sweep","stage")
            tag = tuple(r[k] for k in identity_fields)
            if tag not in [p["tag"] for p in points]:
                points.append(dict(tag=tag, **{k:r[k] for k in identity_fields}, **metric))
    # Pool only A with A and B with B, never medians of percentiles.
    for p in points:
        del p["tag"]
        path = next(d for d in (root.parent/p["batch"]).glob("*/evidence.json")
                    if identity(read(d)["spec"])==p["layout"])
        _, data = validate(path.parent/(p["route"]+".series.json"))
        def include(params):
            return all(str(params.get(k, False)) == p[k] for k in ("sweep","stage","limit"))
        pick = [latency(s) for s in data["receipt"]["series"] if include(s["params"])]
        summary(p,"us",np.concatenate(pick))
    def vector(p):
        return np.array([p["us_p50"],p["us_p95"],p["bytes"],p["write"],
                         -p["hits"],-p["ndcg"],-p["mrr"],p["large"]])
    for p in points:
        v = vector(p)
        p["nondominated"] = not any(np.all(vector(q)<=v) and np.any(vector(q)<v) for q in points)
    return points


def evaluate(cfg):
    batches = {key.split("/")[0] for key in read(cfg.summary/"audit.json")["evidence"]}
    files = [(batch, path) for batch in sorted(batches)
             for path in sorted((cfg.summary.parent/batch).glob("*/*.series.json"))]
    references = {}
    for _, path in files:
        if path.name=="none-ranges.series.json":
            layout, data = validate(path)
            if layout in ("fp", "fp128"):
                require(layout not in references, "duplicate reference")
                references[layout] = data["receipt"]["series"]
    require(len(references)==2, "both FP32 layouts required")
    paired_jobs, prefixes, starts = [], [], []
    for batch, path in files:
        name, data = validate(path)
        if path.name=="none-ranges.series.json":
            for label, reference in references.items():
                prefixes.extend(ranges(batch,name,data,reference,label))
        elif "-depth" not in path.name:
            if len(data["receipt"]["series"])==4:
                paired_jobs.append(abba(batch,name,data))
            starts.append(startup(batch,name,data))
    points = frontier(cfg.summary)
    cfg.out.mkdir()
    for name, rows in (("paired", paired_jobs), ("ranges",prefixes), ("starts",starts), ("pareto",points)):
        write(cfg.out/(name+".csv"),rows)
    record(cfg.out/"index.json", dict(tables={p.name:sha(p) for p in sorted(cfg.out.glob("*.csv"))},
           input=sha(cfg.summary/"audit.json"), script=sha(Path(__file__))))
    print(len(paired_jobs), len(prefixes), len(starts), len(points))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("summary", type=Path, help="sessions.py output, a sibling of the batches")
    p.add_argument("out", type=Path)
    evaluate(p.parse_args())
