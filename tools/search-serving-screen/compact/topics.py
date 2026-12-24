"""Private, text-free label projection and paired topic diagnostics."""
import argparse
import csv
import json
from pathlib import Path
import numpy as np
from analyze import write
from audit import analyze, parse, FINAL
from judge_de import labels
from layout_lab import record
from prepare_nf import collection as nf, require, sha
from scifact import collection as sci

TASKS = ("de", "sci", "nf")


def project(cfg):
    held = np.fromfile(cfg.root/"layers/de.held", "<i8").tolist()
    truth = labels(cfg.de, held)
    qids = [json.loads(v)["id"] for v in (cfg.de/"evaluation-query-ids.jsonl").read_bytes().splitlines()]
    result = {"de": dict(ids=[qids[i] for i in held], grades=truth)}
    for fn, tag in [(sci,"sci"), (nf,"nf")]:
        directory = getattr(cfg, tag)
        _, _, truth = fn(directory)
        with (directory/"test.tsv").open(encoding="utf-8") as file:
            ids = sorted({row["query-id"] for row in csv.DictReader(file, delimiter="\t")})
        result[tag] = dict(ids=ids, grades=truth)
    record(cfg.out, result)


def describe(rows, labels_for, topic_ids, tag, comparison, case, ref, test, draws):
    a = test[:,15:18]-ref[:,15:18]
    n = len(a)
    stat = dict(dataset=tag, case=case, comparison=comparison, topics=n,
                order_equal=int((test[:,5:15]==ref[:,5:15]).all(axis=1).sum()),
                hit_loss=int((a[:,0]<0).sum()), hit_gain=int((a[:,0]>0).sum()),
                hit_less_but_ndcg_greater=int(((a[:,0]<0)&(a[:,1]>1e-12)).sum()),
                hit_greater_but_ndcg_less=int(((a[:,0]>0)&(a[:,1]<-1e-12)).sum()))
    for i, metric in enumerate(("hits","ndcg","mrr")):
        v = a[:,i]
        worst = int(np.argmin(v))
        lo, hi = np.percentile(v[draws].mean(axis=1),[2.5,97.5])
        stat.update({metric+"_"+k:x for k,x in {
            "mean": np.mean(v), "lo": lo, "hi": hi, "down": int((v < -1e-12).sum()),
            "up": int((v > 1e-12).sum()), "p05": np.percentile(v,5),
            "worst": v[worst], "topic": topic_ids[worst]}.items()})
    stat["large"] = int((a[:,1]<=-.10+1e-12).sum())
    rows.append(stat)
    for k in np.argsort(a[:,1], kind="stable")[:5]:
        labels_for.append(dict(dataset=tag, case=case, comparison=comparison, ordinal=int(k),
            query=topic_ids[k], routed=test[k,0], shortlisted=test[k,1], retained=test[k,15],
            delta_hits=a[k,0], delta_ndcg=a[k,1], delta_mrr=a[k,2],
            ref=" ".join(map(str,ref[k,5:15].astype(int))), new=" ".join(map(str,test[k,5:15].astype(int)))))


def run(cfg):
    projection = json.loads(cfg.labels.read_bytes())
    summary, examples, totals = [], [], {}
    for task in TASKS:
        folder = cfg.root/(cfg.prefix+task)
        meta = json.loads((folder/"audit.json").read_bytes())
        q, n = meta["q"], meta["n"]
        require(not meta["changed"] and
                all(sha(folder/f)==h for f,h in meta["artifacts"].items()) and
                all(sha(cfg.root/f)==h for f,h in meta["raw"].items()), "audit identity")
        ids = projection[task]["ids"]
        judgments = [{int(k):v for k,v in pairs.items()} for pairs in projection[task]["grades"]]
        require(len(set(ids))==len(ids)==len(judgments)==q, "topic order")
        expanded = f"{task}-gnu-residual.txt" in meta["raw"]
        for arch in ("gnu", "ms"):
            parsed = parse(cfg.root/f"{task}-{arch}.txt",task,n,q)
            if expanded:
                parsed.update(parse(cfg.root/f"{task}-{arch}-residual.txt",task,n,q,True))
            stats, data = analyze(parsed, judgments)
            with np.load(folder/(arch+".npz")) as stored:
                require(len(data)==len(stored.files)==meta["cells"] and
                        all(np.array_equal(v,stored[k]) for k,v in data.items()), "per-topic drift")
            with (folder/(arch+".csv")).open(newline="") as src:
                for row, actual in zip(csv.DictReader(src),stats,strict=True):
                    require(all(row[k]==str(v) for k,v in actual.items()), "table drift")
        totals[task] = len(data)*q
        ref = data["all_0_fp"]
        draws = np.random.default_rng(20261221).integers(q,size=(2000,q))
        for key in sorted(data):
            route, width, codec = key.split("_")
            if codec not in FINAL or width not in ("0","128","256","5000"):
                continue
            rivals = {"fp32": ref}
            if width in ("128","256","5000"):
                rivals["filtered_fp32"] = data[f"{route}_{width}_fp"]
                direct = ("all" if route=="scan" else route)+"_0_"+codec
                if direct in data:
                    rivals["same_direct"] = data[direct]
                if width=="256":
                    rivals["cut_128"] = data[f"{route}_128_{codec}"]
            for mode, other in rivals.items():
                describe(summary,examples,ids,task,mode,key,other,data[key],draws)
    cfg.out.mkdir()
    write(cfg.out/"contrasts.csv", summary)
    write(cfg.out/"tails.csv", examples)
    record(cfg.out/"receipt.json", dict(tens_per_compiler=totals, pairs=len(summary),
           labels=sha(cfg.labels), script=sha(Path(__file__)),
           results={p.name:sha(p) for p in cfg.out.glob("*.csv")}))
    print(totals, len(summary))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    commands = p.add_subparsers(dest="action", required=True)
    for name in ("project","analyze"):
        cmd = commands.add_parser(name)
        cmd.add_argument("root", type=Path)
        cmd.add_argument("out", type=Path)
        if name=="project":
            for task in TASKS:
                cmd.add_argument(task,type=Path)
        else:
            cmd.add_argument("labels",type=Path)
            cmd.add_argument("--prefix",default="audit-")
    args = p.parse_args()
    if args.action=="project":
        project(args)
    else:
        run(args)
