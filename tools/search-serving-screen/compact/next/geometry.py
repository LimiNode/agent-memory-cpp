"""Post hoc three/four/five-level thermometer control; never a stored codec."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np

from binding import check, LOCKS
from layout_lab import record
from metrics import measures, WIDTHS
from ordinal_reference import int8
from prepare_nf import require, sha


def unary(x, cuts):
    return np.packbits((x[:,:,None]>cuts).reshape(len(x),-1),axis=1,bitorder="little")


def counts(x, q):
    out=np.empty(len(x),dtype="<u2")
    for start in range(0,len(x),16384):
        block=x[start:start+16384]
        out[start:start+len(block)]=np.bitwise_count(block^q).sum(axis=1,dtype="<u2")
    return out


def select(distance):
    # Include the entire shell, then resolve equal distances by source row.
    k=max(WIDTHS)
    edge=np.partition(distance,k-1)[k-1]
    ids=np.flatnonzero(distance<=edge)
    return ids[np.argsort(distance[ids],kind="stable")[:k]]


def fit(source):
    training=np.fromfile(source,"<f4",count=100000*384).reshape(-1,384)
    return {levels:np.ascontiguousarray(
                np.quantile(training,[v/levels for v in range(1,levels)],axis=0).T,dtype="<f4")
            for levels in (3,4,5)}

def run(root, target):
    target.mkdir()
    cfg=json.loads((root/"de.json").read_bytes())
    proof=check(cfg,"de",LOCKS)
    models=fit(cfg["fp"])
    require(hashlib.sha256(models[4]).hexdigest()==sha(Path(cfg["books"])/"thresholds"),
            "four-level fit drift")
    require(sha(root/"topic-ids.json")=="933f390ebf4d7387dcaa0af6c5143d6c7eebdb38f9f4e3c919bcbd56fe969da6",
            "different topics")
    for tag in ("nf","sci","de"):
        info=json.loads((root/"topic-ids.json").read_bytes())[tag]
        cfg=json.loads((root/(tag+".json")).read_bytes())
        lock=check(cfg,tag,LOCKS) if tag!="de" else proof
        n=cfg["n"]
        x=np.memmap(cfg["fp"],"<f4","r").reshape(n,384)
        quant=np.memmap(cfg["int8"],"u1","r").reshape(n,388)
        q=np.fromfile(cfg["queries"],"<f4").reshape(cfg["q"],384)
        with np.load(root/("all-"+tag)/"gnu.npz",allow_pickle=False) as data:
            teacher=data["all_0_fp"][:,5:15].astype("<u4")
            direct=data["all_0_int8"][:,5:15].astype("<u4")
        old=json.loads((root/("thermo2-"+tag+".json")).read_bytes())
        output={"direct":direct}
        meta=dict(inputs=lock,train=proof["payload"]["fp"],thresholds={},results={})
        for levels,cut in models.items():
            require(np.all(np.diff(cut)>0),"unordered thresholds")
            meta["thresholds"][levels]=hashlib.sha256(cut).hexdigest()
            packed=np.empty((n,48*(levels-1)),dtype="u1")
            for i in range(0,n,4096):
                packed[i:i+4096]=unary(x[i:i+4096],cut)
            bits=unary(q,cut)
            answers={w:[] for w in WIDTHS}
            hits={w:[] for w in WIDTHS}
            for i,query in enumerate(q):
                dist=counts(packed,bits[i])
                a=(x[:512,:,None]>cut).sum(axis=2)
                b=(query[:,None]>cut).sum(axis=1)
                require(np.array_equal(dist[:512],np.abs(a-b).sum(axis=1)),"L1 mismatch")
                ids=select(dist)
                if levels<5:
                    expected=old[str(levels)]["queries"][i]["hamming"]["ids"]
                    require(ids[:128].tolist()==expected,"not original geometry")
                scores=int8(quant[ids],query)
                for w in WIDTHS:
                    chosen=ids[:w]
                    answers[w].append(chosen[np.lexsort((chosen,-scores[:w]))[:10]])
                    hits[w].append(np.isin(teacher[i],chosen).sum())
            for w in WIDTHS:
                name=f"{levels}.{w}"
                rank=np.asarray(answers[w],dtype="<u4")
                scores=measures(rank,teacher,info["grades"],info["ids"])
                scores.update(filter_loss=int(teacher.size-sum(hits[w])),
                              final_loss=int(sum(hits[w])-scores["positions"]),
                              direct_order=int(np.all(rank==direct,axis=1).sum()))
                meta["results"][name]=scores
                output[name]=rank
                output["coverage."+name]=np.asarray(hits[w],dtype="u1")
                print(tag,name,scores["positions"],scores["direct_order"],flush=True)
        path=target/(tag+".npz")
        with path.open("xb") as file:
            np.savez_compressed(file,**output)
        meta["predictions"]=sha(path)
        record(target/(tag+".json"),meta)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("parent",type=Path)
    p.add_argument("out",type=Path)
    args=p.parse_args()
    run(args.parent,args.out)
