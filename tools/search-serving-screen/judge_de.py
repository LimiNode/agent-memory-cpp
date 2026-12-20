"""Join DE qrels by original stable ID, never by a prefix-local relabelling."""
import argparse
import json
from pathlib import Path

import numpy as np

from judge import read, rows, relevance
from prepare_nf import require, sha
from prepare_screen import check_order


PIN = {"evaluation-query-ids.jsonl": "1a90547e872da84cd29d9eb02940813ae0471d914d5060ff100ad010f016d385",
       "evaluation-document-ids.jsonl": "4496b62e6243a90d1b64cc97c7eb12239b397f71ddcf743ad18fa82b3dcf832c",
       "evaluation-qrels.tsv": "5b3d22a491558ae0955a7a968c4fec9974ddc463cb5f83fc67334cbfc87ab071"}


def labels(root, order):
    for name, digest in PIN.items():
        require(sha(root/name) == digest, "judgment input mismatch")
    qids = [json.loads(row)["id"] for row in (root/"evaluation-query-ids.jsonl").read_bytes().splitlines()]
    result = {qids[i]: {} for i in order}
    docs = set()
    for line in (root/"evaluation-qrels.tsv").read_text(encoding="utf-8").splitlines():
        q, _, doc, grade = line.split()
        if q in result and int(grade) > 0:
            docs.add(doc)
            result[q][doc] = int(grade)
    ordinal = {}
    with (root/"evaluation-document-ids.jsonl").open(encoding="utf-8") as f:
        for i, line in enumerate(f):
            key = json.loads(line)["id"]
            if key in docs:
                ordinal[key] = i
    require(len(ordinal) == len(docs) and len(order) == len(result) and
            len(order) in (32,152), "unresolved labels")
    return [{ordinal[k]: v for k, v in rel.items()} for rel in result.values()]


def assess(root, files, out):
    manifest = read(Path(read(files[0])["parameters"]["input"])/"manifest.json")
    check_order(manifest["ordinals"])
    judgments = labels(root,manifest["ordinals"])
    report = dict(pins=PIN, source=sha(Path(__file__)), inputs={}, sizes={})
    for f in files:
        r = read(f)
        m = read(Path(r["parameters"]["input"])/"manifest.json")
        n = r["population"]
        require(m["n"] == n and m["ordinals"] == manifest["ordinals"], "different query schedule")
        local = [{k: v for k, v in j.items() if k < n} for j in judgments]
        report["inputs"][f.name] = sha(f)
        output = report["sizes"].setdefault(n, dict(positive=sum(bool(x) for x in local), arms={}))
        for name, samples in rows(r).items():
            top = {s["query"]: [h[0] for h in s["hits"]] for s in samples}
            require(len(top) == 32, "incomplete DE run")
            score = np.array([relevance(top[i], q) for i, q in enumerate(local)])
            if name in output["arms"]:
                require(output["arms"][name]["rows"] == score.tolist(), "quality drift")
            else:
                output["arms"][name] = dict(all32=score.mean(axis=0).tolist(), rows=score.tolist())
    for group in report["sizes"].values():
        ref = np.asarray(group["arms"]["exact"]["rows"])
        for arm in group["arms"].values():
            delta = np.asarray(arm["rows"])-ref
            arm["worse"] = (delta < -1e-12).sum(axis=0).tolist()
            arm["large"] = (delta <= -.1+1e-12).sum(axis=0).tolist()
            arm["worst"] = delta.min(axis=0).tolist()
    with out.open("x", encoding="utf-8") as stream:
        print(json.dumps(report, sort_keys=True, allow_nan=False), file=stream)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("root", type=Path)
    p.add_argument("output", type=Path)
    p.add_argument("inputs", nargs="+", type=Path)
    args = p.parse_args()
    assess(args.root,args.inputs,args.output)
