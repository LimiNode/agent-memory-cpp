"""Historical RSLM1: same candidate stream, both scoring protocols, live assignment."""
import argparse
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from binding import check, LOCKS
from history import saved, order, table
from layout_lab import record
from metrics import intersection, measures
from prepare_nf import require, sha
from r4_matched_de import digest, grades, verified, POOL
from r4_matched_oracle import decode_base
from r4_screen_build import load
from r4_screen_layers import rslm1

REPORT = "9dd32c18bd2d94ee643d5c90ab48721b6485133272fdcccdec1bb2a1231ed06c"
MATERIAL = "3c64494f57dfa04f082bdecfee4cabcaadc8bc8beb601c44b9edce759f59f2e9"


def run(root, legacy):
    folder = legacy / "rslm1-faithful-closure-v1"
    result = legacy / "fidelity-heavy-batch-v1/rslm1-quality-v1/result.json"
    old = json.loads(verified(result, REPORT).read_bytes())
    proof = json.loads(verified(folder / "materialization.receipt.json", MATERIAL).read_bytes())
    pq, _, artifact = saved(legacy, "pq")
    for k in ("candidate-flat", "candidate-raw", "candidate-receipt", "documents", "queries",
              "qrel-ids", "qrel-scores", "teacher-ids", "thq4-codes", "thq4-thresholds", "train-vectors"):
        field = ("training" if k=="train-vectors" else k.replace("-", "_")) + "_sha256"
        require(old[field] == pq["source_hashes"][k], "different "+k)
        if field in proof:
            require(old[field] == proof[field], "different materialization")
    ids = np.fromfile(verified(folder / "candidate.ids.i4", proof["candidate_ids_sha256"]), "<i4")
    with np.load(artifact, allow_pickle=False) as data:
        prior = data["candidate_ids"].astype("<u4")
        selected = data["thq_candidate_ids"].reshape(152, 128)
        require(len(ids)==463258 and np.array_equal(np.unique(prior), ids) and
                digest(prior)==POOL["ids_8192"], "unmatched pools")
    loc = np.searchsorted(ids, selected.ravel())
    require(np.array_equal(ids[loc], selected.ravel()), "unknown finalist")
    ref = proof["models"]["1"]
    pieces = []
    for field, role, width in [("symbols.u8", "symbols", 48), ("inner-scale.u16", "inner_scale", 2),
                               ("outer-scale.u16", "outer_scale", 2)]:
        path = verified(folder/("rslm1."+field), ref[role+"_sha256"])
        pieces.append(np.fromfile(path, "u1").reshape(len(ids), width))
    archive = np.column_stack(pieces)
    cfg = json.loads((root / "de.json").read_bytes())
    source = check(cfg, "de", LOCKS)
    books = Path(cfg["books"])
    centers = np.fromfile(verified(books/"base", proof["thq4_centroids_sha256"]), "<f4").reshape(384,4)
    code = table(cfg, "adc", 96)
    current = table(cfg, "rslm1", 52)[ids]
    docs = np.memmap(cfg["fp"], "<f4", "r").reshape(-1,384)
    assigned = np.empty_like(archive)
    step = proof["chunk_size"]
    for start in range(0, len(ids), step):
        batch = ids[start:start+step]
        assigned[start:start+step] = rslm1(docs[batch], decode_base(code[batch], centers))
    summary = dict(source=source, sha=REPORT, material=MATERIAL, size=len(ids), methods={},
                   assigned=digest(assigned), archived=digest(archive), flat=digest(current))
    queries = np.fromfile(cfg["queries"], "<f4").reshape(152, 384)
    fp = np.fromfile(books/"de.teachers","<u4").reshape(152,10)
    held = np.fromfile(books/"de.held","<i8")
    require(digest(fp.astype("<i8"))==POOL["teachers"] and digest(held)==POOL["held"], "wrong teacher")
    labels = [{str(i):g for i,g in row.items()} for row in grades(Path(cfg["fp"]).parents[1],held)]
    identities = list(map(str,held))
    rows = [r for r in old["rows"] if r["arm"]=="rslm1-faithful"]
    require([r["query"] for r in rows] == list(range(152)), "query order")
    rslm = load("rslm-faithful-reference")
    base = decode_base(code[selected.ravel()],centers)
    teacher = order(queries,selected,docs[selected.ravel()])["dot"]
    for tag, payload in (("assignment",assigned),("flat",current),("archived",archive)):
        same = {}
        for k, s in (("all",slice(None)),("symbols",slice(48)),("inner",slice(48,50)),("outer",slice(50,52))):
            same[k] = int(np.all(payload[:,s]==archive[:,s], axis=1).sum())
        summary[tag+"_same"] = same
        part = payload[loc]
        inner,outer = part[:,48:].copy().view("<u2").T
        x = base.astype(np.float64) + rslm.decode_joint1(part[:,:48],inner)
        scale = np.array([rslm.ue7m9_decode(int(s)) for s in outer])
        answers = order(queries,selected,x,1/scale)
        for k,m in (("cosine","cos"),("ip","packed")):
            pred = answers[m]
            original = np.array([r[k+"_top10_ids"] for r in rows])
            v = measures(pred, fp, labels, identities)
            v.update(changed=int(np.any(original!=pred,axis=1).sum()),
                     reference=int(intersection(original,fp).sum()),
                     conditional=int(intersection(pred,teacher).sum()))
            summary["methods"][tag+"."+k] = v
            print(tag, k, v["changed"], v["positions"], v["reference"])
        print(tag, same)
    return summary


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for key in ("root","legacy","out"):
        p.add_argument(key,type=Path)
    with threadpool_limits(1):
        a=p.parse_args()
        record(a.out,run(a.root,a.legacy))
