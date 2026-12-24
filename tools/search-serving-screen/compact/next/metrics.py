"""Audit scores separately from selection. Higher teacher overlap is not an nDCG."""
import argparse
import json
from pathlib import Path

import numpy as np

from layout_lab import record
from prepare_nf import sha, require

WIDTHS = (128,512,1024,2048)
ROUTES = ("l1","adc")
FINALS = ("fp","half","int8","pq")


def judged(top, labels):
    def one(row, qrels):
        scores = np.asarray([qrels.get(str(k),0) for k in row])
        ideal = sorted(qrels.values(),reverse=True)[:10]
        def dcg(x):
            return sum((2.**g-1)/np.log2(2+j) for j,g in enumerate(x))
        match = np.flatnonzero(scores>0)
        return dcg(scores)/dcg(ideal), (1/(1+match[0]) if len(match) else 0)
    return np.array([one(row,qrels) for row,qrels in zip(top,labels,strict=True)])


def intersection(a,b):
    return np.sum(np.any(a[:,:,None]==b[:,None,:],axis=2),axis=1)


def paired(delta):
    samples = np.random.default_rng(20261221).choice(delta,(5000,len(delta)),replace=True)
    return [float(v) for v in np.quantile(samples.mean(axis=1),[.025,.975])]


def measures(top, fp, labels, identities):
    hits = intersection(top,fp)
    worst = int(hits.argmin())
    result = dict(positions=int(hits.sum()), recall=float(hits.mean()/10),
                  fp_order=int((top==fp).all(axis=1).sum()), identical_sets=int((hits==10).sum()),
                  worst_hits=int(hits[worst]), first_worst_id=identities[worst],
                  p05_hits=float(np.quantile(hits,.05)),
                  hit_hist=np.bincount(hits,minlength=11).tolist())
    if labels is not None:
        quality = judged(top,labels)
        dif = quality-judged(fp,labels)
        for k,name in enumerate(("ndcg10","mrr10")):
            v = dif[:,k]
            result[name] = dict(mean=float(quality[:,k].mean()), delta=float(v.mean()),
                                ci95=paired(v), down=int((v<0).sum()), up=int((v>0).sum()),
                                tail_loss_010=int((v<=-.10).sum()), worst=float(v.min()),
                                first_worst_id=identities[int(v.argmin())])
    return result


def read(root,name,tool):
    cfg = json.loads((root/(name+".json")).read_bytes())
    count,n = cfg["q"],cfg["n"]
    tag = name+"-"+tool
    ranks = np.fromfile(root/(tag+".ranks"), "<u4").reshape(count,2,2048)
    require(ranks.max()<n and np.all(np.diff(np.sort(ranks,axis=2),axis=2)>0), "invalid pool")
    keys = [("all",0,k) for k in FINALS[:-1]]
    keys += [(r,w,f) for r in ROUTES for w in WIDTHS for f in FINALS]
    rows = {k:np.full((count,12),-1,dtype=np.int32) for k in keys}
    with (root/(tag+".txt")).open() as fp:
        for line in fp:
            qi,r,w,f,*values = line.split()
            index = int(qi)
            block = rows[r,int(w),f]
            require(0<=index<count and block[index,0]<0 and len(values)==12,"duplicate or bad row")
            block[index] = list(map(int,values))
    for (r,w,f),b in rows.items():
        top = b[:,2:]
        require(b.min()>=0 and b[:,:2].max()<=1 and top.max()<n and
                np.all(np.diff(np.sort(top,axis=1),axis=1)>0),"short or malformed ranking")
        if w:
            pool=ranks[:,ROUTES.index(r),:w]
            require(np.all(intersection(top,pool)==10),"escaped pool")
            require(np.array_equal(b[:,0],rows[r,w,"fp"][:,0]),"inconsistent boundary tie")
    return ranks,rows


def summarize(root,name,tool):
    ranks,rows = read(root,name,tool)
    selection=json.loads((root/name/"selection.json").read_bytes())
    ids,labels=selection["ids"],selection.get("qrels")
    fp=rows["all",0,"fp"][:,2:]
    require(len(ids)==len(fp)==len(set(ids)), "topic identity")
    results={}
    for (r,w,f),b in rows.items():
        key = f"{r}.{w}.{f}"
        top=b[:,2:]
        m=measures(top,fp,labels,ids)
        m.update(pool_ties=int(b[:,0].sum()),top_ties=int(b[:,1].sum()))
        if w:
            pool=ranks[:,ROUTES.index(r),:w]
            present=intersection(fp,pool)
            selected=intersection(top,fp)
            require(np.all(selected<=present),"non-nested losses")
            m.update(filter_loss=int((10-present).sum()),final_loss=int((present-selected).sum()))
            if f=="fp":
                require(np.array_equal(present,selected),"FP32 order changed on reranking")
            if f!="pq":
                direct=rows["all",0,f][:,2:]
                match=(top==direct).all(axis=1)
                m.update(direct_order=int(match.sum()),
                         direct_overlap=float(intersection(top,direct).mean()/10),
                         direct_missed=int((10-intersection(direct,pool)).sum()),
                         direct_failures=[ids[i] for i in np.flatnonzero(~match)])
        results[key]=m
    inputs={ext:sha(root/(name+"-"+tool+ext)) for ext in (".ranks",".txt")}
    return dict(count=len(ids),methods=results,inputs=inputs)


def audit(args):
    a,b=[read(args.root,args.name,t) for t in ("gnu","ms")]
    diff={f"{r}.{w}.{f}":int(np.any(v!=b[1][r,w,f],axis=1).sum())
          for (r,w,f),v in a[1].items()}
    report = dict(gnu=summarize(args.root,args.name,"gnu"),
                  ms=summarize(args.root,args.name,"ms"),
                  changed_slots=int((a[0]!=b[0]).sum()),changed_queries=diff)
    record(args.out,report)
    print("ranks",report["changed_slots"],"answers or ties",sum(diff.values()))
    for key,m in report["gnu"]["methods"].items():
        print(key,round(m["recall"],5),m.get("direct_order","-"),
              m.get("filter_loss","-"),m.get("final_loss","-"),
              round(m.get("ndcg10",{}).get("mean",0),5))


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("name",choices=("german","fiqa"))
    p.add_argument("root",type=Path)
    p.add_argument("out",type=Path)
    audit(p.parse_args())
