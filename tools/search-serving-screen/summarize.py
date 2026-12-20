"""Recheck the screening matrix, then emit tables from saved query-level records."""
import argparse
import csv
import hashlib
import json
from pathlib import Path, PureWindowsPath

import numpy as np

from judge import read, rows, compare, evaluate
from judge_de import PIN as DE_JUDGMENTS
from prepare_nf import DIGESTS, E5, require, sha
from prepare_screen import DE, NF, NF_Q


BASE = (100,1000,5000,10000,50000,100000,250000,500000,1000000)
SIZES = tuple(sorted((*BASE,1500,2000,2500,3000,3500,4000,20000)))
WORK = ("query","coarse_dots","fine_dots","fp_dots","reused","probes","entries",
        "duplicates","model")


def table(out, name, data):
    with (out / (name+".csv")).open("x", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=data[0].keys(), lineterminator="\n")
        writer.writeheader()
        writer.writerows(data)


def matrix(n):
    for group in ("de", "r2", "ivfc", "depth", "side", "budgetann", "budgetivf", "budgetunpacked"):
        if group == "ivfc" and (n not in BASE or n < 1000):
            continue
        if group == "depth" and n < 50000:
            continue
        if group == "side" and n < 250000:
            continue
        if group in ("budgetann", "budgetivf") and n < 500000:
            continue
        if group == "budgetunpacked" and n != 1000000:
            continue
        for mode in ("ram", "view"):
            yield f"{group}-{mode}-{n}", mode, group
    if n in BASE:
        yield f"de-own-{n}", "own", "scan"
        yield f"de-writer-{n}", "writer", "de"
    if n == 100:
        yield "de-writer-100-live", "writer", "long"
    if n in (100, 1000):
        yield f"de-covered-{n}", "writer", "long"

    if n in (10000,50000):
        for geom in ("p256b1","p256b16","p4096b1"):
            yield f"geo-compact-{geom}-{n}", "geometry", geom
        yield f"plain-4096b16-{n}", "geometry", "p4096b16"
        yield f"resident-lsq-p4096b16-{n}", "ram", "packed-lsq"
        yield f"geo-lsq-p4096b16-{n}", "view", "packed-lsq"
    if n >= 500000:
        for label in ("paired", "capped"):
            yield f"{label}-{n}", "pressure", label
    if n == 1000000:
        yield "historic-1m", "view", "conform"


def row(n, stem, mode, group, name, data, stats, quality, raw, exact):
    totals = stats["total"]
    # Fine work on a resident codebook is separate. If representatives
    # are read from FP32 rows, actual evaluations are in fp_dots already.
    packed = n == 1000000 and name.startswith(("ff16-", "ff32-"))
    samples = [r["fp_dots"] + r["coarse_dots"] + (r["fine_dots"] if packed else 0)
               for r in data]
    s = stats
    expected = {r["query"]: [h[0] for h in r["hits"]] for r in exact}
    actual = {r["query"]: [h[0] for h in r["hits"]] for r in data}
    changed = sum(a != b for i, ids in actual.items()
                  for a,b in zip(ids + [None]*(10-len(ids)),expected[i],strict=True))
    batches = [b for b in raw["batches"] if b["arm"] == name]
    has_disk = bool(raw["parameters"].get("disk"))
    return dict(n=n, cell=stem, mode=mode, group=group, arm=name, queries=s["count"],
                samples=s["samples"], hits=s["teachers"], changed_slots=changed,
                incomplete=s["incomplete"],
                short=s["short"], min_pool=min(r["pool"] for r in data),
                ndcg=quality[0], mrr=quality[1], large_loss=quality[2], worst_ndcg=quality[3],
                p50=totals[0], p95=totals[1], p99=totals[2], qps=s["throughput"],
                **{k:s[k][0] for k in ("prepare","route","coarse","refine","merge",
                                       "scan","final","output")},
                max_dot_evals=max(samples),
                slowest_pass_cpu_us_per_call=max(b["thread_cpu_us"]/len(b["samples"])
                                                 for b in batches),
                max_mapped=max(r["bytes"] for r in data) if raw["parameters"]["database"] else "",
                mean_probes=float(np.mean([r["probes"] for r in data])),
                max_payload=max(r["model"]+r["bytes"]+r["entries"]*4 for r in data),
                writer_overlap=sum(r["writer_commits"] > 0 for r in data),
                drive_bytes=sum(b["disk_read_bytes"] for b in batches) if has_disk else "",
                drive_reads=sum(b["disk_reads"] for b in batches) if has_disk else "",
                open_us=raw["open_us"], route_load_us=raw["route_load_us"],
                **{k:s[k] for k in ("model","bytes","records","decoded","owning","fp_dots",
                    "coarse_dots","fine_dots","reused","duplicates","entries","allocations",
                    "allocated_bytes","faults","process_read","process_write","thread_cpu_us",
                    "working_set","private","peak_ws","commits")})

def quality_of(labels, name):
    v = labels["arms"][name]
    return [*v["all32"],v["large"][0],v["worst"][0]]


def comparisons(data):
    """Keep the first scheduled cell for each arm, never the fastest repeat."""
    seen = set()
    for value in data:
        if value["mode"] not in ("ram","view") or value["group"] in ("packed-lsq","conform"):
            continue
        if value["incomplete"] or value["short"] or value["queries"] != 32:
            continue
        if value["group"] == "de" and "-" not in value["arm"]:
            continue  # prefer dedicated repeated scan runs
        key = value["n"],value["mode"],value["arm"]
        if key not in seen:
            seen.add(key)
            yield value


def strategy(data):
    """Fixed-budget screen, no filling or extrapolation."""
    groups = {}
    for value in comparisons(data):
        groups.setdefault((value["n"],value["mode"]),[]).append(value)
    for (n,mode), items in sorted(groups.items()):
        for target in (95,98,99,100):
            for family, predicate in [
                ("exact",lambda k:k=="exact"),
                ("compact",lambda k:"-" not in k and k!="exact"),
                ("ivf",lambda k:k.startswith("ivf-")),
                ("ff",lambda k:k.startswith("ff")),
                ("bank",lambda k:k.startswith("bank8-"))]:
                candidates = [v for v in items if predicate(v["arm"]) and
                              v["hits"]*100 >= target*320]
                best = min(candidates, key=lambda x:x["p50"]) if candidates else None
                yield dict(n=n,mode=mode,target=target,family=family,
                           tested=sum(predicate(v["arm"]) for v in items),
                           **{key:best[key] if best else "" for key in
                              ("cell","arm","hits","p50","p95","p99","bytes","model","ndcg","mrr")})


def record(directory, name, pins):
    file = directory/(name+".json")
    pins[file.relative_to(directory).as_posix()] = sha(file)
    return read(file)


def check_judgments(arms):
    """Recompute summaries from the retained topic rows, not from external qrels."""
    truth = np.asarray(arms["exact"]["per_query"])[:, 1:3]
    for arm, info in arms.items():
        values = np.asarray(info["per_query"])
        require(values.shape == (len(truth), 5) and
                np.array_equal(values[:, 3:5], truth) and
                np.all((0 <= values[:, 1:]) & (values[:, 1:] <= 1)),
                f"unpaired topic judgments: {arm}")
        for i, key in enumerate(("ndcg", "mrr")):
            ranked = values[:, i+1]
            delta = ranked - truth[:, i]
            expected = dict(mean=ranked.mean(), delta=delta.mean(),
                            worse=(delta < -1e-12).sum(), better=(delta > 1e-12).sum(),
                            large=(delta <= -.1+1e-12).sum(), p05=np.percentile(delta, 5),
                            worst=delta.min(), query=delta.argmin())
            require(info["quality"][key] == expected, f"changed {key} summary: {arm}")


def write_matrix(directory, out, summary):
    judgments = record(directory, "de-all", summary)
    repeat = record(directory, "de-all-recheck", summary)
    require(len(judgments["inputs"]) == 55 and judgments["pins"] == DE_JUDGMENTS and
            {**judgments, "source":repeat["source"]} == repeat, "DE recheck disagrees")
    combined = []
    for n in SIZES:
        labels = judgments["sizes"][str(n)]
        truth = np.asarray(labels["arms"]["exact"]["rows"])
        for arm, quality in labels["arms"].items():
            per_topic = np.asarray(quality["rows"])
            delta = per_topic - truth
            require(per_topic.shape == (32,2) and
                    np.all((per_topic >= 0) & (per_topic <= 1)) and
                    quality["all32"] == per_topic.mean(axis=0).tolist() and
                    quality["worst"] == delta.min(axis=0).tolist() and
                    quality["worse"] == (delta < -1e-12).sum(axis=0).tolist() and
                    quality["large"] == (delta <= -.1+1e-12).sum(axis=0).tolist(),
                    f"changed prefix judgments: {n} {arm}")
        all_rows, overlap = {}, set()
        for stem, mode, group in matrix(n):
            raw = record(directory, stem, summary)
            p = raw["parameters"]
            require(raw["population"] == n and Path(p["input"]).name == f"de{n}" and
                    (mode == "ram") == (not p["database"]), "wrong matrix input")
            values = rows(raw)
            compare(values, all_rows)
            if mode != "ram" and group != "conform":
                require(values.keys() <= all_rows.keys(), f"missing RAM arm {stem}")
            if group == "conform":
                for key in values:
                    if key.endswith("-ref"):
                        compare({key[:-4]:values[key]}, {key[:-4]:values[key[:-4]]})
            if mode == "ram":
                all_rows.update(values)
            stats = evaluate(raw, values, all_rows["exact"])
            for name, entries in values.items():
                q = quality_of(labels,name.removesuffix("-ref")) if mode != "pressure" else [""]*4
                entry = row(n, stem, mode, group, name, entries, stats[name], q, raw, all_rows["exact"])
                if mode == "writer" and entry["writer_overlap"]:
                    overlap.add(name)
                combined.append(entry)
        if n in BASE:
            require(overlap == {v["arm"] for v in combined if v["n"] == n and v["mode"] == "writer"},
                    f"no concurrent commit at {n}")
    for name, digest in judgments["inputs"].items():
        require(summary[name] == digest, "judged a different input")
    table(out,"screen",combined)
    table(out,"strategy",list(strategy(combined)))
    return combined

def check_transfer(raw, data, arms):
    """Rebuild the NFCorpus measures and per-query overlap, without relabelling."""
    require(data.keys() == arms.keys(), "wrong quality summary")
    check_judgments(arms)
    stats = evaluate(raw, data, data["exact"])
    for arm, entries in data.items():
        value = arms[arm]
        require(all(value[k] == v for k,v in stats[arm].items()),
                f"different transfer measurements: {arm}")
        pairs = distributions("nf", arm, entries, data["exact"], value)
        require(sum(1 for _ in pairs) == 323, "short transfer judgments")


def transfer(directory, out, summary):
    results = []
    baseline = {}
    for stem, mode in (("nf-ram2","ram"), ("nf-view2","view"), ("nf-grid-ram","prior-ram"),
                       ("nf-grid-view","prior-view"), ("nf-msview","ms"), ("nf-ownpin","pinned"),
                       ("nf-ram-ref","reference-ram"), ("nf-view-ref","reference-view"),
                       ("nf-compact","compact")):
        raw = record(directory,stem,summary)
        data = rows(raw)
        compare(data, baseline)
        if not baseline:
            baseline.update(data)
        source = record(directory,stem+"-stats",summary)
        require(summary[stem+".json"] == source["raw"], "wrong quality summary")
        check_transfer(raw, data, source["arms"])
        for arm, entries in data.items():
            value = source["arms"][arm]
            q = value["quality"]
            results.append(row(3633, stem, mode, "nf", arm, entries, value,
                               [q["ndcg"]["mean"], q["mrr"]["mean"], q["ndcg"]["large"],
                                q["ndcg"]["worst"]], raw, baseline["exact"]))
    table(out,"transfer",results)
    for platform in ("recheck-gnu-pin", "recheck-gnu-view", "recheck-ms-view",
                     "final-gnu-scope", "final-ms-view", "final-gnu-pin"):
        recheck = rows(record(directory,platform,summary))
        require(recheck.keys() == baseline.keys(), "incomplete cross-build grid")
        compare(recheck, baseline)
    for label, raw, expected in (("independent","recheck-ms-view",13566),
                                 ("compact","nf-compact",2907)):
        audit = record(directory,"recheck-"+label,summary)
        require(audit["matched"] == summary[raw+".json"] and audit["checked"] == expected,
                "wrong transfer oracle")
    nf = record(directory,"nf-e5/inputs",summary)
    require(nf["inputs"] == DIGESTS and nf["model"] == E5 and
            nf["files"] == {"queries.f32":NF_Q,"docs.f32":NF}, "wrong NFCorpus embedding")
    final = record(directory,"oracle-final-ms",summary)
    require(final["matched"] == summary["final-ms-view.json"] and final["checked"] == 13566,
            "wrong final transfer oracle")
    require(record(directory,"overlap",summary)["queries"] == nf["files"]["queries.f32"],
            "wrong overlap check")


def validate_touch(raw, reference, name):
    entries = rows(raw)
    require(entries.keys() <= reference.keys() and len(entries) == 1, "cold reference")
    compare(entries,reference)
    arm, = entries
    expected = next(v for v in reference[arm] if v["query"] == 0)
    require(all(v[k] == expected[k] for v in entries[arm] for k in WORK),
            "first access changed the work")
    cfg = raw["parameters"]
    require(raw["borrowed_build"] == 1 and not cfg.get("owning") and
            PureWindowsPath(cfg["database"]).name == name and
            PureWindowsPath(cfg["output"]).name == name+".json",
            "reused or mislabeled destination")
    require(not cfg["readahead"] and raw["fields"][4] == "total" and
            [b["pass"] for b in raw["batches"]] == [0,1] and
            cfg["warm"] == 0 and cfg["count"] == 1 and cfg["reps"] == 2 and
            cfg["page"] == 4096 and cfg["block"] == 1 and cfg["disk"] and
            cfg["prime"] in (0,raw["population"]//2), "wrong cold setup")
    require(("pre_touch" in raw) == bool(cfg["prime"]), "missing or extra prime")
    if cfg["prime"]:
        if arm.startswith("thq") or arm.endswith("-thq"):
            block, width = 128, 96
        elif arm.startswith("int8"):
            block, width = 32, 388
        else:
            block, width = 1, 1536
        identity = 101 if cfg.get("lsq") else 69
        blocks = (cfg["prime"] + block - 1) // block
        require(raw["pre_touch"]["rows"] == cfg["prime"] and
                raw["pre_touch"]["bytes"] == identity + blocks*(4 + block*width),
                "wrong partial-residency range")
    return cfg


def touch(directory, out, summary):
    samples = []
    baseline = rows(read(directory/"de-ram-10000.json"))
    for stem in ("touch-off10","touch-on10","touch-half10"):
        compare(rows(record(directory,stem,summary)),baseline)
    arms = {"exact","int8","thq128","thq256","ivf-65536-528","bank8-65536-528",
            "ff16-64-528","ff32-64-528"}
    for arm in sorted(arms):
        for prime in (0,5000):
            for trial in range(1,4):
                name = f"touch-10000-{arm}-{prime}-r{trial}"
                raw = record(directory,name,summary)
                cfg = validate_touch(raw,baseline,name)
                require(cfg["only"] == [arm] and cfg["prime"] == prime and
                        raw["population"] == 10000, "misnamed trial")
                samples.extend(touch_rows(raw,name))
    table(out,"touch",samples)


def touch_rows(raw, name):
    cfg = raw["parameters"]
    for batch in raw["batches"]:
        r = dict(zip(raw["fields"], batch["samples"][0], strict=True))
        yield dict(cell=name, arm=batch["arm"], prime=cfg["prime"],
                   repeat=batch["pass"], us=r["total"],
                   **{k:r[k] for k in ("prepare","route","scan","final","output",
                                       "records","bytes","model","pool")},
                   reads=batch["disk_reads"], disk_bytes=batch["disk_read_bytes"],
                   faults=batch["faults"], open_us=raw["open_us"],
                   route_load_us=raw["route_load_us"], open_bytes=raw["disk_open_bytes"],
                   index_bytes=raw["disk_index_bytes"], prime_bytes=raw["disk_warm_bytes"])

def costs(directory, out, summary):
    data = []
    for n in SIZES:
        m = record(directory, f"de{n}/manifest", summary)
        b = record(directory, f"de-build-{n}", summary)
        f = record(directory, f"de-build-{n}.footprint", summary)
        require(f["build"] == summary[f"de-build-{n}.json"], "wrong import")
        edit = record(directory, f"edit-{n}", summary) if n in BASE else None
        if edit:
            require(edit["manifest"] == summary[f"de{n}/manifest.json"], "wrong edit")
        mapped = read(directory/f"de-view-{n}.json")
        h = mapped.get("heads", [])
        data.append(dict(n=n, ivf_fit_s=m["ivf"]["fit_s"], route_bits=m["bits"],
                         ff_layout_s=sum(s["load_or_fit_s"] for s in m["seeds"]) if n < 1000000 else "",
                         ff_import_s=sum(s["load_or_fit_s"] for s in m["seeds"]) if n == 1000000 else "",
                         fp32_control_s=sum(s["control_s"] for s in m["seeds"]) if n == 1000000 else "",
                         k8_fit_and_write_s=sum(s["k8_total_s"] for s in m["seeds"]),
                         k8_fit_s=sum(s["k8_fit_s"] for s in m["seeds"]),
                         **{k:sum(item[k] for item in h) if h else "" for k in
                            ("posting_bytes","means_bytes","ff_side_bytes","bank_bytes")},
                         ivf_bytes=sum(mapped["ivf"][k] for k in ("posting_bytes","means_bytes"))
                                   if "ivf" in mapped else "",
                         import_us=b["ingest_us"], file_bytes=b["file_bytes"],
                         **{col:f["tables"].get("col"+str(i),{}).get("active_bytes","")
                            for i,col in enumerate(("fp","int8","thq","lsq"))},
                         **{k:edit[k][0] if edit else "" for k in ("ivf_us","bank_us","ff_us")}))
    table(out,"costs",data)
    require(record(directory,"address-control",summary)["manifest"] ==
            summary["de250000/manifest.json"], "wrong address control")
    geometry = []
    for build in ["nf-init", *(f"de-build-{n}" for n in SIZES),
                  *(f"build-{tag}-{n}" for n in (10000,50000)
                    for tag in ("p256b1","p256b16","p4096b16","plain-4096b16"))]:
        r = record(directory,build,summary)
        stat = record(directory,build+".footprint",summary)
        require(stat["build"] == summary[build+".json"] and stat["page"] == r["parameters"]["page"]
                and stat["file_bytes"] == r["file_bytes"], "wrong storage audit")
        for i,col in enumerate(r["columns"]):
            part = stat["tables"][f"col{i}"]
            require(part["rows"] == (r["population"]+col["block"]-1)//col["block"] and
                    part["active_bytes"] == stat["page"]*sum(part[k] for k in
                                                               ("branch","leaves","overflow")),
                    "wrong page counts")
            geometry.append(dict(build=build, n=r["population"], column=("fp","int8","thq","lsq")[i],
                                 file_bytes=stat["file_bytes"], page=stat["page"], **col, **part))
    table(out,"geometry",geometry)

def budgets(data):
    """Common upper bounds, not claims that two primitives cost the same."""
    comparable = list(comparisons(data))
    for n in (50000,100000,250000,500000,1000000):
        for unit, bins in (("max_dot_evals", (8192,32768,131072,262144,524288,1048576,2097152)),
                           ("max_payload", (8<<20,32<<20,128<<20,512<<20,1024<<20,2048<<20))):
            for cap in bins:
                for family in ("ivf","ff16","ff32","bank8"):
                    # Restrict work envelopes to direct FP32-final routes to
                    # avoid treating an ADC tile as a vector dot product.
                    eligible = [r for r in comparable if r["mode"] == "view" and r["n"] == n and
                                r["arm"].startswith(family+"-") and
                                not r["arm"].endswith("-thq") and r[unit] <= cap]
                    best = max(eligible,key=lambda v:(v["hits"],-v["p50"])) if eligible else None
                    yield dict(n=n,unit=unit,limit=cap,family=family,
                               **{k:best[k] if best else "" for k in
                                  ("cell","arm","hits","max_dot_evals","max_payload","p50")})


def paired_summary(name, arms, draws=10000):
    """Descriptive query-paired intervals, not a significance or release gate."""
    count = next(iter(arms.values()))["count"]
    idx = np.random.default_rng(20261220).integers(count, size=(draws,count), dtype=np.int32)
    for arm, info in arms.items():
        values = np.asarray(info["per_query"])
        require(values.shape == (count,5), "unpaired metrics")
        for i, metric in enumerate(("ndcg","mrr"), 1):
            delta = values[:,i] - values[:,i+2]
            lo, hi = np.percentile(delta[idx].mean(axis=1),[2.5,97.5])
            yield dict(population=name, arm=arm, metric=metric, n=count,
                       mean=values[:,i].mean(), delta=delta.mean(), lo=lo, hi=hi,
                       better=int((delta>1e-12).sum()), worse=int((delta< -1e-12).sum()),
                       large_drop=int((delta <= -.1+1e-12).sum()), worst=delta.min(),
                       worst_query=int(delta.argmin()), p05=np.percentile(delta,5),
                       teacher_losses=int(10*count-values[:,0].sum()),
                       queries_with_loss=int((values[:,0]<10).sum()),
                       worst_teacher_loss=int(10-values[:,0].min()))


def distributions(collection, arm, values, exact, quality):
    """Partition delta by actual rank movement, not an absolute recall bucket."""
    truth = {r["query"]:[e[0] for e in r["hits"]] for r in exact}
    ranked = {r["query"]:[e[0] for e in r["hits"]] for r in values}
    for i, metrics in enumerate(quality["per_query"]):
        hits,ndcg,mrr,ref_gain,ref_rr = metrics
        expected, actual = truth[i], ranked[i]
        lost = len(set(expected)-set(actual))
        require(hits == len(expected)-lost, "teacher count mismatch")
        kind = "membership" if lost else ("order" if expected != actual else "same")
        require(kind != "same" or (ndcg == ref_gain and mrr == ref_rr), "unstable judgments")
        yield dict(collection=collection,arm=arm,query=i,change=kind,lost=lost,
                   ndcg=ndcg,delta_ndcg=ndcg-ref_gain,mrr=mrr,delta_mrr=mrr-ref_rr)


def routes(directory, out, pins):
    history = record(directory, "remerged", pins)
    require(history["primary"] == pins["de-ram-1000000.json"] and
            history["conform"] == pins["historic-1m.json"], "unmatched historical check")
    ref = read(directory/"historic-1m.json")
    original = rows(ref)
    teacher = rows(read(directory/"de-ram-1000000.json"))["exact"]
    cases = history["cases"]
    require(len(cases) == 4, "incomplete historical comparison")
    results = []
    for name in ("fine-view", "fine-tail", "fine-tiles"):
        r = record(directory,name,pins)
        values = rows(r)
        compare(values,original)
        require(cases.keys() == values.keys() == r["pools"].keys(), "missing optimized arm")
        stats = evaluate(r,values,teacher)
        for key, pool in r["pools"].items():
            ids = np.asarray(pool, dtype="<i4")
            require(ids.shape == (32,5000) and pool == ref["pools"][key] and
                    pool == ref["pools"][key+"-ref"] and
                    hashlib.sha256(ids).hexdigest() == cases[key]["digest"], "changed prefix")
            results.append(row(1000000,name,"view","tail",key,values[key],stats[key],
                               [""]*4,r,teacher))
    table(out,"simd",results)


def paired_latency(mode, n, data, topics=range(32)):
    """Five repeated calls per topic, not five independent observations."""
    def times(name):
        samples = data[name]
        series = {i:[] for i in topics}
        for s in samples:
            if s["query"] in series:
                series[s["query"]].append(s["total"])
        require(all(len(s) == 5 for s in series.values()), "incomplete scoped times")
        return np.asarray(list(series.values()))
    exact = times("exact")
    draws = np.random.default_rng(20261220).integers(len(topics),size=(10000,len(topics)),dtype=np.int32)
    for arm in ("int8x128","thq128","thq256"):
        candidate = times(arm)
        delta = np.median(candidate,axis=1)-np.median(exact,axis=1)
        lo,hi = np.percentile(np.median(delta[draws],axis=1),[2.5,97.5])
        yield dict(mode=mode,n=n,arm=arm,paired_us=np.median(delta),lo=lo,hi=hi,
                   topic_wins=int((delta < 0).sum()),
                   pass_wins=int((np.median(candidate,axis=0)<np.median(exact,axis=0)).sum()),
                   exact_p50=np.median(exact),candidate_p50=np.median(candidate),
                   exact_p95=np.percentile(exact,95),candidate_p95=np.percentile(candidate,95),
                   exact_p99=np.percentile(exact,99),candidate_p99=np.percentile(candidate,99))


def scoped(directory, out, pins):
    result = []
    crossings = []
    for n in (300,750,1000,1250,1500,2000,3000,5000,10000,12500,15000,17500,20000):
        audit = record(directory, f"scope-check-{n}", pins)
        require(audit["eligible"] == n and audit["checked"] == 224, "missing scope check")
        for mode in (("ram","view","filter") if n == 300 else ("ram","view")):
            name = f"scope-{mode}-{n}"
            raw = record(directory,name,pins)
            require(raw["parameters"]["eligible"] == n and
                    audit["inputs"][name+".json"] == pins[name+".json"], "wrong eligible scope")
            current = rows(raw)
            if mode != "filter":
                crossings.extend(paired_latency(mode,n,current))
            if mode == "ram":
                control = current
            else:
                compare(current,control)
            stats = evaluate(raw,current,control["exact"])
            for arm, values in current.items():
                result.append(row(n,name,mode,"scope",arm,values,stats[arm],
                                  [""]*4,raw,control["exact"]))
    table(out,"eligible",result)
    table(out,"eligible-crossing",crossings)


EXTENDED = (750,1000,1250,1500,12500,15000,17500,20000)


def followup(directory, out, pins):
    """Check the original 32 by identity; compare latency and overlap on the other 120."""
    results = []
    topics = range(32,152)
    held = read(directory/"confirmed-main.request.json")["held_queries"]
    for n in EXTENDED:
        for mode in ("ram","view"):
            name = f"extend-{mode}-{n}"
            raw = record(directory,name,pins)
            earlier = read(directory/f"scope-{mode}-{n}.json")
            expected = dict(earlier["parameters"], warm=152, count=152, held_queries=held,
                            output=raw["parameters"]["output"],
                            only=["exact","int8x128","thq128","thq256"])
            require(raw["parameters"] == expected and expected["eligible"] == n and
                    raw["population"] == 1000000 and expected["suite"] == "scope" and
                    expected["page"] == 4096 and expected["block"] == 1 and
                    bool(expected["database"]) == (mode == "view") and raw["backend"] == "avx2" and
                    raw["borrowed_build"] == 1 and not expected.get("owning"),
                    f"different threshold trial {name}")
            data = rows(raw)
            for k in data:
                require([b["pass"] for b in raw["batches"] if b["arm"] == k] == list(range(5)),
                        "incorrect pass order")
            original = rows(earlier)
            require(data.keys() <= original.keys(), "missing original scope reference")
            compare({k:[r for r in v if r["query"] < topics.start] for k,v in data.items()},original)
            if mode == "ram":
                control = data
            else:
                compare(data,control)
                for k,v in data.items():
                    require(all(a[f] == b[f] for a,b in zip(v,control[k],strict=True) for f in WORK),
                            f"different work in range: {k}")

            def selected(key):
                return {s["query"]:{v[0] for v in s["hits"]}
                        for s in data[key] if s["query"] in topics}
            truth = selected("exact")
            for r in paired_latency(mode,n,data,topics):
                chosen = selected(r["arm"])
                losses = [len(truth[i]-chosen[i]) for i in topics]
                count = 10*len(topics)-sum(losses)
                r.update(retained=count, affected=sum(v>0 for v in losses), worst=max(losses),
                         passed=int(r["hi"] < 0 and r["pass_wins"] == 5 and
                                    r["candidate_p95"] < r["exact_p95"] and
                                    100*count >= 99*10*len(topics)))
                results.append(r)
    table(out,"eligible-validation",results)


def measured_envelopes(confirmed_rows):
    """Fixed ceilings across the 152-topic schedule. Prefer the newer layout by design."""
    latest = {}
    for value in confirmed_rows:
        arm = value["arm"]
        if arm not in latest or value["group"] in ("bitmap", "tiles"):
            latest[arm] = value
    require(len(latest) == 28 and all(r["queries"] == 152 and r["samples"] == 760 and
                                    not r["short"] and not r["incomplete"] for r in latest.values()),
            "missing confirmation")
    for measure, ceilings in (("slowest_pass_cpu_us_per_call",(30000,50000,80000,120000,250000,600000)),
                              ("max_mapped",(8e6,50e6,100e6,200e6,400e6,1600e6)),
                              ("max_payload",(32e6,100e6,200e6,400e6,1600e6,2600e6))):
        for ceiling in ceilings:
            for family in ("exact","compact","ivf","ff16","ff32","bank8"):
                options = [r for k,r in latest.items()
                           if (k.split("-")[0] if "-" in k or k == "exact" else "compact") == family
                           and r[measure] <= ceiling]
                choice = max(options,key=lambda r:(r["hits"],-r["p95"])) if options else None
                yield dict(measure=measure,ceiling=int(ceiling),family=family,
                           **{k:choice[k] if choice else "" for k in (
                               "cell","arm","hits","p50","p95","p99","slowest_pass_cpu_us_per_call",
                               "max_mapped","max_payload","ndcg","mrr","large_loss")})


def confirmed(directory, out, pins):
    original = record(directory, "de-152-checked", pins)
    audit = record(directory, "de-152-plus", pins)
    held = audit["arms"]
    check_judgments(held)
    require(len(held) == 28 and len(original["arms"]) == 24 and
            all(held[k] == v for k,v in original["arms"].items()), "changed initial confirmation")
    results = []
    seen = set()
    for cell in ("confirmed-main","confirmed-ivf","confirmed-depth"):
        raw = record(directory,cell,pins)
        p = raw["parameters"]
        require(p["warm"] == p["count"] == 152 and p["reps"] == 5 and
                p["database"] and raw["population"] == 1000000, "wrong confirmation")
        records = rows(raw)
        if cell == "confirmed-main":
            exact = records["exact"]
            primary = records
        elif cell == "confirmed-ivf":
            ivf = records
        checks = evaluate(raw,records,exact)
        for name, entries in records.items():
            arm = held[name]
            require(name not in seen and all(arm[k] == v for k,v in checks[name].items()),
                    "different confirmation measurements")
            seen.add(name)
            q = arm["quality"]
            results.append(row(1000000,cell,"view","confirm",name,entries,arm,
                               [q["ndcg"]["mean"], q["mrr"]["mean"], q["ndcg"]["large"],
                                q["ndcg"]["worst"]], raw, exact))
    require(seen == held.keys() and set(audit["inputs"]) >=
            {"confirmed-main.json","confirmed-ivf.json"}, "missing evaluated arms")
    for path, digest in audit["inputs"].items():
        require(pins[path] == digest, "wrong confirmation input")
    for kind, baseline in (("tiles",{k:v for k,v in primary.items() if k.startswith("ff")}),
                           ("bitmap",ivf)):
        cell = "confirmed-"+kind
        raw = record(directory,cell,pins)
        values = rows(raw)
        require(values.keys() == baseline.keys() and raw["parameters"]["reps"] == 5 and
                raw["parameters"]["warm"] == raw["parameters"]["count"] == 152,
                "incomplete optimized comparison")
        compare(values,baseline)
        work = (*WORK, "records", "bytes", "owning", "decoded")
        for key, items in values.items():
            require(all(r[k] == ref[k] for r, ref in zip(items,baseline[key],strict=True)
                        for k in work), f"different optimized work: {key}")
        stats = evaluate(raw,values,exact)
        for name, entries in values.items():
            q = held[name]["quality"]
            results.append(row(1000000,cell,"view",kind,name,entries,stats[name],
                               [q["ndcg"]["mean"], q["mrr"]["mean"], q["ndcg"]["large"],
                                q["ndcg"]["worst"]], raw, exact))
    table(out,"confirmation",results)
    table(out,"envelopes",list(measured_envelopes(results)))
    return held


def resident(directory, out, pins, held):
    """Same binary and schedule, fresh in-process columns vs managed read."""
    before = read(directory/"de1000000/manifest.json")
    after = record(directory, "independent-build/manifest", pins)
    require(len(before["hashes"]) == 16 and before["threads"] == 4 and
            before["script"] == "55434c059782b6b3cffecf1688ac7e149efb0dd409455f13195d890781919614" and
            after["script"] == sha(Path(__file__).with_name("prepare_screen.py")) and
            all(a[k] == b[k] for a,b in zip(before["seeds"],after["seeds"],strict=True)
                for k in ("fine","scale","coarse","cells")) and
            all(after[k] == before[k] for k in ("bits","threads","n","prefix_sha","hashes",
                                                "codes","docs_sha","thresholds","query_sha","ordinals")),
            "changed regenerated million inputs")
    exact = rows(read(directory/"confirmed-main.json"))["exact"]
    records = []
    for group in ("main","tiles","depth","bitmap"):
        view = "confirmed-" + group
        ram = "resident-" + group
        a, b = read(directory/(view+".json")), record(directory,ram,pins)
        request = b["parameters"]
        require(request == dict(a["parameters"], database="", output=request["output"]) and
                b["population"] == a["population"] == 1000000,
                "resident/mapped request drift")
        left, right = rows(a), rows(b)
        require(left.keys() == right.keys(), "resident arm drift")
        compare(left,right)
        for arm in left:
            require(all(x[k] == y[k] for x,y in zip(left[arm],right[arm],strict=True) for k in WORK),
                    f"mismatched work: {arm}")
        for cell,mode,raw,data in ((view,"view",a,left),(ram,"ram",b,right)):
            values = evaluate(raw,data,exact)
            for name,entries in data.items():
                q = held[name]["quality"]
                records.append(row(1000000,cell,mode,group,name,entries,values[name],
                                   [q["ndcg"]["mean"],q["mrr"]["mean"],q["ndcg"]["large"],
                                    q["ndcg"]["worst"]],raw,exact))
    require(len(records) == 66, "incomplete paired series")
    table(out,"paired-resident",records)


def check_gathers(directory, out, pins):
    audit = record(directory, "block-audit", pins)
    require(audit["source"] == sha(Path(__file__).with_name("verify_blocks.py"))
            and audit["math"] == sha(Path(__file__).with_name("verify_nf.py"))
            and set(audit["inputs"]) == {"confirmed-bitmap.json","confirmed-tiles.json",
                                         "fine-tiles.json","de1000000/manifest.json"}
            and all(pins[k] == v for k,v in audit["inputs"].items()),
            "different block audit")
    all_rows = []
    for kind, group in (("ivf","bitmap"),("ff","tiles")):
        controls = rows(read(directory/f"confirmed-{group}.json"))
        unique = set()
        for r in audit[kind]:
            key = f'ivf-65536-{r["cap"]}-thq' if kind == "ivf" else "ff32-8192-5000-thq"
            i = r["query"]
            require((key,i) not in unique and 0 <= i < (152 if kind == "ivf" else 32),
                    "incomplete block audit")
            unique.add((key,i))
            matching = [v for v in controls[key] if v["query"] == i]
            require(len(matching) == 5 and all(v["records"] == 129 + r["blocks"]
                    and v["fp_dots"] == 128 and v["probes"] == r.get("probes",v["probes"])
                    for v in matching), "mismatched block count")
            packed = r["hypothetical_packed_blocks"]
            payload = r["hypothetical_code_bytes"]
            require(1 <= packed <= 7813 and packed*12292 - payload in (0,6144),
                    "invalid alternate block payload")
            all_rows.append(dict(arm=key,query=i,blocks=r["blocks"],packed=packed,
                                 hypothetical_code_bytes=payload))
        require(len(unique) == (1368 if kind == "ivf" else 32), "short audit")
    table(out,"gather-blocks",all_rows)


def check_managed_revision(directory, pins):
    """Compatibility only: same managed range API on a newer set of headers."""
    for kind in ("gnu", "ms"):
        for case, control, population, size in (
                ("nf", "nf-ram2", 3633, 42),
                ("scope", "scope-ram-300", 1000000, 7),
                ("compact", "r2-ram-1000000", 1000000, 7)):
            name = f"combined-{kind}-{case}"
            raw = record(directory, name, pins)
            req = raw["parameters"]
            ref = read(directory/(control+".json"))
            expected_db = "nf4096" if case == "nf" else "de-db-1000000"
            require(raw["population"] == ref["population"] == population and
                    raw["borrowed_build"] == 1 and not req.get("owning") and
                    Path(req["database"]).name == expected_db and req["reps"] == 1 and
                    req["warm"] == (4 if case == "nf" else 0) and
                    all(req.get(k) == ref["parameters"].get(k)
                        for k in ("input","suite","block","page","eligible","lsq","count")),
                    f"different managed control {name}")
            data, ram = rows(raw), rows(ref)
            require(data.keys() == ram.keys() and len(data) == size, f"incomplete grid {name}")
            compare(data, ram)
            for arm, results in data.items():
                by_query = {r["query"]: r for r in ram[arm]}
                require(all(r[k] == by_query[r["query"]][k] for r in results for k in WORK),
                        f"work changed: {name} {arm}")
            receipt = read(directory/(name+".receipt.json"))
            require(receipt["matched"] == pins[control+".json"] and
                    receipt["runner"] == sha(Path(__file__).with_name("run.py")) and
                    read(directory/(name+".stats.json"))["reference"] == pins[control+".json"],
                    f"unbound comparison {name}")


def check_receipts(directory, pins):
    """Use original binding for instrumented cells. Older raw runs lack an exe receipt."""
    bound = {}
    nf = set()
    raw_files = {p.name.removesuffix(".receipt.json") for p in directory.glob("*.receipt.json")}
    for file in sorted(pins):
        if "/" in file:
            continue
        name = file.removesuffix(".json")
        if name not in raw_files:
            require(not (name.startswith(("confirmed-", "combined-", "final-", "extend-",
                                          "recheck-gnu-", "recheck-ms-",
                                          "fine-", "scope-view-", "scope-ram-", "scope-filter-"))
                         or name.endswith("-1000000") and name != "edit-1000000"
                         or name in {"historic-1m","transfer-primary","transfer-depth","transfer-ivf",
                                     "resident-main","resident-depth","resident-tiles","resident-bitmap"}),
                    f"missing receipt {name}")
            continue
        observed = record(directory, name+".receipt", pins)
        request = record(directory, name+".request", pins)
        raw = read(directory/file)
        require(observed["raw"] == pins[file] and request == raw["parameters"]
                and Path(request["output"]).name == file, f"wrong run {name}")
        if raw["population"] == 3633:
            nf.add(observed["manifest"])
        else:
            require(observed["manifest"] == pins[f'de{raw["population"]}/manifest.json'],
                    f"wrong population {name}")
        require(("held_queries" in request) == ("held_queries" in observed)
                and ("held_queries" not in request or observed["held_queries"] ==
                     "abe14a8790bd488fc91b01b4b1d6ab664db1d2f2d69e67147ed8439f54c73191"),
                "wrong held queries")
        if "test_b_queries" in request:
            require(observed["test_b_queries"] == read(directory/"test-b/overlap.json")["queries"],
                    "wrong test-b digest")
        if request["action"] == "run":
            stats = record(directory,name+".stats",pins)
            require(stats["raw"] == pins[file] and stats["parameters"] == request
                    and stats["reference"] in pins.values() and
                    ("matched" not in observed or observed["matched"] in pins.values()),
                    f"unbound reference {name}")
        bound[name] = observed["exe"]
    require(nf == {"6128d620d49774da9cff4daafd903d702985ef65b08d8bf745b46cb3d899ee0c"},
            "NFCorpus recheck population changed")
    for tag in ("main","tiles","depth","bitmap"):
        ram = "resident-" + tag
        view = "confirmed-" + tag
        observed = read(directory/(ram+".receipt.json"))
        require(bound[ram] == bound[view] and observed["matched"] == pins[view+".json"]
                and observed["runner"] == sha(Path(__file__).with_name("run.py"))
                and read(directory/(ram+".stats.json"))["reference"] == pins["confirmed-main.json"],
                "wrong matched executable or control")
    for mode in ("ram","view"):
        for n in EXTENDED:
            cell = f"extend-{mode}-{n}"
            reference = pins[f"extend-ram-{n}.json"]
            receipt = read(directory/(cell+".receipt.json"))
            require(bound[cell] == bound["extend-ram-750"] and
                    receipt["runner"] == sha(Path(__file__).with_name("run.py")) and
                    read(directory/(cell+".stats.json"))["reference"] == reference and
                    receipt.get("matched") == (reference if mode == "view" else None),
                    f"unbound scope follow-up: {cell}")
    for cells in (("combined-gnu-nf","combined-gnu-scope","combined-gnu-compact"),
                  ("combined-ms-nf","combined-ms-scope","combined-ms-compact"),
                  ("confirmed-main","confirmed-ivf","fine-view","de-ram-1000000"),
                  ("confirmed-tiles","fine-tiles"),
                  ("transfer-primary","transfer-depth","transfer-ivf"),
                  ("confirmed-bitmap","confirmed-depth","final-gnu-scope","scope-view-300")):
        require(len({bound[n] for n in cells}) == 1, "binary changed within comparison")
    return dict(bound_cells=len(bound), nf_manifest=nf.pop(), executables=sorted(set(bound.values())))


def touch_million(directory, out, pins):
    samples = []
    sources = set()
    executable = read(directory/"final-gnu-scope.receipt.json")["exe"]
    cases = {"exact":"de","int8":"de","thq128":"de","ff32-8192-5000":"depth",
             "int8x128":"r2","thq256":"de","ff32-16384-5000":"depth",
             "ff32-8192-5000-thq":"budgetann","ivf-65536-393216-thq":"ivfc"}
    for arm, group in cases.items():
        ref = f"{group}-ram-1000000.json"
        baseline = rows(read(directory/ref))
        for prime in (0,500000):
            for trial in range(1,4):
                name = f"touchM-{arm}-{prime}-r{trial}"
                raw = record(directory,name,pins)
                audit = record(directory,name+".first",pins)
                sources.add(audit["copied_from"])
                cfg = validate_touch(raw,baseline,name)
                require(audit["reference"] == pins[ref] and audit["raw"] == pins[name+".json"]
                        and audit["build"] == pins["de-build-1000000.json"] and
                        audit["exe"] == executable and
                        audit["source"] == sha(Path(__file__).with_name("first_touch.py")) and
                        cfg["only"] == [arm] and cfg["prime"] == prime and
                        raw["population"] == 1000000, "wrong million-row trial")
                samples.extend(touch_rows(raw,name))
    require(sources == {"244b7e27d1db3e09cb79ca6b840c8f81ed091179e54e16bc8fccc9f50dd50a9b"},
            "different first-touch source")
    table(out,"touch-million",samples)


def rank_changes(results):
    """Track *which* teachers disappeared, not just how many."""
    for i, exact in enumerate(results["exact"]):
        truth = [j for j,_ in exact]
        retained = {}
        for arm in sorted(results):
            ids = [j for j,_ in results[arm][i]]
            positions = [pos+1 for pos,j in enumerate(truth) if j not in ids]
            retained[arm] = set(truth).intersection(ids)
            yield dict(arm=arm,query=i,lost=len(positions),
                       lost_ranks=" ".join(map(str,positions)),
                       winner_changed=int(not ids or truth[0] != ids[0]),
                       winner_missing=int(truth[0] not in ids),
                       displaced=sum(k >= len(ids) or ids[k] != j for k,j in enumerate(truth)))
        # Restricting the population cannot demote a retained teacher
        # under an identical deterministic score and tie order.
        direct = retained["ff32-8192-5000"]
        filtered = retained["ff32-8192-5000-thq"]
        require(direct & retained["thq128"] <= filtered <= direct,
                "inconsistent direct and ADC route")
        for a,b in (("thq128","thq256"), ("int8","int8x128"), ("lsq","lsq128")):
            require(retained[a] <= retained[b], "lost an already selected teacher")


def german_transfer(directory,out,pins):
    from verify_transfer import check, overlap, sensitivity
    audit = record(directory,"transfer-audit",pins)
    manifest = record(directory,"test-b/inputs",pins)
    checked = record(directory,"test-b/overlap",pins)
    previous = read(directory/"overlap.json")
    tool = Path(__file__).parent
    require(audit["activation"] is False and audit["docs"] == DE and manifest["model"] == E5 and
            audit["source"] == sha(tool/"verify_transfer.py") and
            audit["math"] == sha(tool/"verify_nf.py") and checked["source"] == sha(tool/"check_overlap.py")
            and manifest["source"] == sha(tool/"prepare_nf.py"), "different transfer audit")
    require(audit["queries"] == "2d2f9bb83fea9060a5f4c8775aede76ab1023fbd2e54ce93f3046bcbba20a97d"
            and all(s["query"] == i and 10 <= s["fringe"] <= 1000000 and
                    0 <= s["lost"] <= s["changed"] <= 10 for i,s in enumerate(audit["oracle"])),
            "wrong exhaustive comparison")
    require(checked["queries"] == audit["queries"] == manifest["files"]["queries.f32"] and
            audit["n"] == len(audit["oracle"]) == 709 and
            set(checked["previous"]) == set(previous["previous"]) | {"nf"},
            "different test-b topics")
    for key,info in checked["previous"].items():
        old = previous["queries"] if key == "nf" else previous["previous"][key]["sha256"]
        require(info["sha256"] == old and not info["identical_vectors"]
                and not info["identical_texts"], "invalid overlap audit")
    inputs, results, short, _ = check(directory)
    arms,pairs = overlap(results)
    require(audit["arms"] == arms and audit["pairs"] == pairs and audit["incomplete"] == short
            and audit["inputs"] == inputs, "wrong held-out audit")
    for name,digest in inputs.items():
        pins[name] = digest
    subset = list(sensitivity(audit["dev_cosine"],arms))
    require(len(audit["dev_cosine"]) == 709 and subset == audit["sensitivity"]
            and {r["n"] for r in subset} == {678,699}, "wrong similarity controls")
    table(out,"test-b-sensitivity",subset)
    table(out,"test-b",[
        dict(arm=k,topics=709,incomplete=short[k], retained=a["retained"],
             ordered=a["ordered"],any_loss=a["any_loss"],multiple=a["multiple"],
             worst=a["worst"],worst_query=a["worst_query"],lo=a["interval"][0],hi=a["interval"][1])
        for k,a in sorted(arms.items())])
    table(out,"test-b-loss",list(rank_changes(results)))


def report(directory, out):
    out.mkdir(exist_ok=False)
    pins = {}
    data = write_matrix(directory, out, pins)
    table(out,"budgets",list(budgets(data)))
    transfer(directory, out, pins)
    touch(directory, out, pins)
    costs(directory, out, pins)
    routes(directory, out, pins)
    scoped(directory, out, pins)
    nf = read(directory/"nf-view2-stats.json")["arms"]
    nf.update(read(directory/"nf-compact-stats.json")["arms"])
    de = confirmed(directory, out, pins)
    resident(directory, out, pins, de)
    followup(directory, out, pins)
    touch_million(directory, out, pins)
    check_gathers(directory, out, pins)
    check_managed_revision(directory, pins)
    german_transfer(directory,out,pins)
    table(out,"quality",[*paired_summary("nf",nf), *paired_summary("de",de)])
    splits = []
    for label, indices in (("screen",slice(32)), ("remaining",slice(32,None))):
        subset = {name:dict(count=len(arm["per_query"][indices]),
                            per_query=arm["per_query"][indices]) for name,arm in de.items()}
        for delta in paired_summary(label,subset):
            if label == "remaining":
                delta["worst_query"] += 32
            splits.append(delta)
    table(out,"confirmation-split",splits)
    changes = []
    for collection, arms, runs in (
            ("nf",nf,("nf-view2","nf-compact")),
            ("de",de,("confirmed-main","confirmed-ivf","confirmed-depth"))):
        merged = {}
        for key in runs:
            run = rows(read(directory/(key+".json")))
            compare(run,merged)
            merged.update(run)
        require(merged.keys() == arms.keys(), "different quality arms")
        for name, info in sorted(arms.items()):
            changes.extend(distributions(collection,name,merged[name],merged["exact"],info))
    table(out,"per-query",changes)
    checks = check_receipts(directory, pins)
    receipt = dict(source=sha(Path(__file__)), inputs=pins, activation=False,
                   bindings=checks,
                   modules={p.name:sha(p) for p in sorted(Path(__file__).parent.glob("*.py"))},
                   outputs={p.name:sha(p) for p in sorted(out.glob("*.csv"))},
                   screen_cells=len(data), samples=sum(r["samples"] for r in data))
    with (out/"receipt.json").open("x", encoding="utf-8", newline="\n") as f:
        print(json.dumps(receipt, sort_keys=True, indent=2, allow_nan=False), file=f)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("directory",type=Path)
    p.add_argument("out",type=Path)
    args = p.parse_args()
    report(args.directory, args.out)
