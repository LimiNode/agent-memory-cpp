"""Audit contiguous-range and standalone population results separately."""
import argparse
from pathlib import Path
import numpy as np
from analyze import layout, summary, write
from binding import LOCKS
from layout_lab import fingerprint, record
from population import ARMS, HISTORY
from prepare_nf import require, sha
from sessions import activity, identity, model_cost, read


def full_ranges(base, arms):
    found = {}
    for batch in arms:
        for path in sorted((base/batch).glob("*/none-ranges.series.json")):
            item = read(path.parent/"evidence.json")
            require(item["results"][path.name]==sha(path), "wrong range")
            name = identity(item["spec"])
            if name in ARMS:
                data = read(path)
                require(data["inputs"] == LOCKS["de"], "scope mismatch")
                for group in data["receipt"]["series"]:
                    key = (name, group["params"]["eligible"])
                    top = np.asarray([s["top"] for s in group["samples"][:32]])
                    require(top.shape == (32,10) and np.array_equal(found.setdefault(key, top), top),
                            "prefix order changed")
    return found


def session(item, path, index, prefix, oracle, rows, orders):
    packet = read(path)
    req, result = packet["args"], packet["receipt"]
    spec = item["spec"]
    tag = identity(spec)
    n = spec["rows"]
    route = req["route"]
    require(req["spec"] == spec and spec["identity"] == fingerprint(item["inputs"]) and
            req["q"] == 152 and set(req["index"]) == (
                {"ivf"} if route.startswith("ivf") else {"seeds"} if route.startswith("ff") else set())
            and packet["packed"] == fingerprint(index)
            and item["create"]["initial"] == result["initial"], "bad binding")
    footprint = model_cost(result["models"])
    files = sum(v[0] for k, v in index.items() if
                (route.startswith("ivf") and k.startswith("ivf.")) or
                (route.startswith("ff") and not k.startswith("ivf.")))
    require(footprint["index_file_bytes"] == files, "model bytes")
    for job_idx, (requested, series) in enumerate(zip(req["jobs"], result["series"], strict=True)):
        samples = series["samples"]
        top = np.asarray([s["top"] for s in samples])
        require(series["params"] == requested and top.shape == (152,10) and requested["eligible"]==n and
                requested["limit"]==(128 if spec["first"]=="adc" else 0) and
                requested["sweep"]==(route.startswith("ivf") and job_idx==1) and
                np.min(top)>=0 and np.max(top)<n and np.all(np.diff(np.sort(top, axis=1),axis=1)>0),
                "bad top")
        require(np.array_equal(orders.setdefault((tag,route), top), top), "gather or sweep changed rank")
        if route == "none":
            require(np.array_equal(top[:32], prefix[tag,n]), "prefix and physical mismatch")
        if tag == "fp":
            oracle["top"] = top
        truth = oracle["top"]
        if tag == "fp128":
            require(np.array_equal(top, truth), "different exact baselines")
        hits = (top[:, :, None] == truth[:, None, :]).sum(axis=(1,2))
        cost = [r["us"] for r in samples[1:]]
        cap = {"none": n, "ivf125": n//8, "ivf39": n*393216//1000000, "ff8192": 5000}[route]
        if route.startswith("ivf"):
            require(all(r["visits"]==cap for r in samples), "wrong IVF pool")
        if n == cap and route == "ff8192":
            require(np.array_equal(top, orders[tag,"none"]), "exhaustive routing changed result")
        r = dict(n=n, layout=tag, route=route, sweep=requested["sweep"], pool=cap,
                 opened=result["open_us"], loaded=result["load_us"],
                 first_call_us=samples[0]["us"] if not job_idx else "",
                 job_first=samples[0]["us"], avg_us=float(np.mean(cost)),
                 hits=int(hits.sum()), p05=float(np.percentile(hits,5)), minimum=hits.min(),
                 ordered=int(np.sum((top==truth).all(axis=1))), **footprint,
                 file=result["initial"]["file"], active=result["initial"]["active"])
        r["total"] = files + r["file"] + r["model_bytes"]
        r.update(activity(series))
        for col in ("us","route_us","final_us","adc_or_int8_us","bytes","records","probes","visits"):
            summary(r, col, [s[col] for s in samples[1:]])
        rows.append(r)


def screen(rows):
    by_key = {(r["n"], r["layout"], r["route"], r["sweep"]): r for r in rows}
    require(len(rows) == len(by_key), "repeated jobs")
    for row in rows:
        n = row["n"]
        for label, against in (("exact","fp"), ("wide","fp128"), ("int8","int8"), ("same",row["layout"])):
            reference = by_key[n,against,"none",False]
            row[label+"_faster"] = all(row[k] < reference[k] for k in ("us_p50","us_p95"))
            # Model-load-only diagnostic over measured warm means. Open is
            # noise on different files; first calls aren't paired across jobs.
            gain = reference["avg_us"]-row["avg_us"]
            extra = max(0., row["loaded"]-reference["loaded"])
            row[label+"_load_queries"] = int(extra/gain)+1 if gain>0 else ""
        for pct in (99,95):
            row["passes_"+str(pct)] = row["route"]!="none" and row["hits"]*100>=pct*1520 and all(
                row[k+"_faster"] for k in ("exact","wide","int8","same"))


def audit(cfg):
    raw = read(cfg.root/"identity.json")
    require(fingerprint(raw["history"])==HISTORY and
            fingerprint(raw["current"])==LOCKS["de"], "population identity")
    prefixes = full_ranges(cfg.base, cfg.batches)
    rows, evidence, coverage, layouts = [], {}, {}, []
    for n in raw["sizes"]:
        index = read(cfg.root/("index"+str(n))/"files.json")
        h, = (r for r in raw["history"] if r["n"]==n)
        for k, v in index.items():
            if k in h["files"]:
                require(v[1]==h["files"][k], "order or IVF drift")
        orders, oracle = {}, {}
        cases = {identity(read(path)["spec"]): path for path in cfg.root.glob(str(n)+"-*/evidence.json")}
        require(set(cases)==set(ARMS), "incomplete population")
        for tag in ARMS:
            path = cases[tag]
            item = read(path)
            evidence[path.parent.name] = sha(path)
            layouts.append(dict(layout=tag, **layout(path.parent)))
            routes = ["none"] if tag in ("fp", "fp128", "int8") else ["none","ivf125","ivf39","ff8192"]
            for route in routes:
                group = path.parent/(route+".series.json")
                require(group.name in item["results"] and read(group)["args"]["route"]==route,
                        "unbound session")
                session(item, group, index, prefixes, oracle, rows, orders)
        coverage[n] = len(orders)
    require(len(rows) == len(raw["sizes"])*21, "incomplete jobs")
    screen(rows)
    cfg.out.mkdir()
    write(cfg.out/"profile.csv", rows)
    write(cfg.out/"storage.csv", layouts)
    record(cfg.out/"summary.json", dict(history=HISTORY, queries=len(rows)*152,
           jobs=len(rows), coverage=coverage, evidence=evidence, script=sha(Path(__file__)),
           results={p.name:sha(p) for p in cfg.out.glob("*.csv")}))
    print(len(rows), len(rows)*152, coverage)


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    for name in ("root","base","out"):
        args.add_argument(name, type=Path)
    args.add_argument("batches", nargs="+")
    audit(args.parse_args())
