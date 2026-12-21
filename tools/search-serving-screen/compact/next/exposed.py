"""Post hoc cross-check on #852's exposed corpora, never new holdouts.

Change only the THQ base and the necessary reassignments. Retain the DE
residual books, original query set, original evaluation population and
the #852 standalone subquantizer policy. Report both the original and a
rebuilt ADC128 selection, and full reconstruction.
"""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

import faiss
import numpy as np
from threadpoolctl import threadpool_limits

from binding import check, LOCKS
from fit_target import METHODS, thq, source
from history import reconstruction
from layout_lab import record
from metrics import read, measures, intersection
from prepare_nf import require,sha
from r4_matched_de import digest
from r4_screen_build import load
from r4_screen_layers import dump,lsq,rslm1
from target_eval import top,take


def rebuild(work, cfg, mode, train, exe):
    raw = Path(cfg["books"])
    tables = work/"models"
    tables.mkdir()
    x = np.fromfile(cfg["fp"],"<f4").reshape(-1,384)
    t = np.fromfile(raw/"thresholds","<f4").reshape(384,3)
    c = np.fromfile(raw/"base","<f4").reshape(384,4)
    if mode=="local":
        t = np.quantile(x[train],[.25,.5,.75],axis=0).T.astype("<f4")
        require(np.all(np.diff(t)>0), "collapsed threshold")
    if mode!="source":
        # Keep t fixed in the centers-only arm.
        c = load("audit-thq-tq1-pq-residual-gate").fit_centroids(x[train],t)
    ordinal,base = thq(x,t,c)
    dump(tables/"thresholds",t)
    dump(tables/"base",c)
    dump(tables/"pq.book",np.fromfile(raw/"pq.book","<f4"))
    dump(work/"adc",ordinal)
    dump(work/"rslm1",rslm1(x,base))
    for k,(g,w,_) in METHODS.items():
        book = np.fromfile(raw/(k+".book"),"<f4").reshape(g,w,256,-1)
        dump(tables/(k+".book"),book)
        dump(work/k,lsq(x,base,book))
    subprocess.run([exe,tables,cfg["fp"],work/"adc",str(len(x)),work/"pq",work/"int8"],
                   check=True,capture_output=True)
    data = dict(cfg,books=tables.as_posix())
    hashes = {}
    for key in ("adc","lsq32","plsq4","plsq6","rslm1","int8","pq"):
        data[key]=(work/key).as_posix()
        hashes[key]=sha(work/key)
        if mode=="source" or key=="int8":
            require(hashes[key]==sha(Path(cfg[key])), "transfer drift "+key)
    record(work/"check.json",data)
    return data,dict(base=digest(c),t=digest(t),hashes=hashes)


def run(args,tag):
    root=args.root
    cfg=json.loads((root/(tag+".json")).read_bytes())
    proof=check(cfg,tag,LOCKS)
    source(Path(cfg["books"]))
    n = cfg["n"]
    train = np.sort(np.random.default_rng(20261221).choice(n,n//2,replace=False))
    mask = np.zeros(n,dtype=bool)
    mask[train]=True
    topics=json.loads((root/"topic-ids.json").read_bytes())[tag]
    labels, ids=topics["grades"],topics["ids"]
    q=np.fromfile(cfg["queries"],"<f4").reshape(-1,384).astype(np.float64)
    with np.load(root/("all-"+tag)/"gnu.npz",allow_pickle=False) as z:
        old={k:z[k][:,5:15].astype("<u4") for k in z.files}
    fp=old["all_0_fp"]
    original = json.loads((root/f"thermo2-{tag}.json").read_bytes())["4"]["queries"]
    previous = np.asarray([t["adc"]["ids"] for t in original])
    require(previous.shape==(len(fp),128), "wrong old selection")
    gold={}
    result=dict(source=proof, teacher=digest(fp), old_pool=digest(previous),
                train_teacher=int(mask[fp].sum()), topics=len(q), train=digest(train.astype("<u4")),
                seed=20261221, fit_rows=len(train), methods={}, profiles={})
    for mode in ("source","centers","local"):
        with tempfile.TemporaryDirectory(dir=args.out) as temp:
            path=Path(temp).resolve()
            data,stats=rebuild(path,cfg,mode,train,args.build/"encode.exe")
            subprocess.run([args.build/"holdout.exe",path/"check.json",path/"check-gnu.txt",
                            path/"check-gnu.ranks"],check=True,capture_output=True)
            ranks,native=read(path,"check","gnu")
            current = ranks[:,1,:128]
            require(np.array_equal(native["all",0,"fp"][:,2:],fp),"different teacher")
            if mode!="local":
                require(np.array_equal(current,previous),"unexpected reselection")
            stats.update(overlap=int(intersection(current,previous).sum()),
                         pool=digest(current), present=int(intersection(fp,current).sum()))
            result["profiles"][mode]=stats
            for key,vec,stored in reconstruction(data,np.arange(n)):
                if key=="base":
                    continue
                x=vec.astype(np.float64)
                scores=(q@x.T)/(stored if stored is not None else np.linalg.norm(x,axis=1))
                for policy,pool in (("all",None),("locked",previous),("refilter",current)):
                    ans=top(scores) if pool is None else top(take(scores,pool),pool)
                    metric=measures(ans,fp,labels,ids)
                    if mode=="source" and policy=="locked":
                        metric.update(changed_vs_native=int(np.any(ans!=old[f"scan_128_{key}"],axis=1).sum()))
                    if key=="pq" and policy=="refilter":
                        metric.update(changed_vs_live=int(np.any(ans!=native["adc",128,"pq"][:,2:],axis=1).sum()))
                    name=f"{mode}.{key}.{policy}"
                    result["methods"][name]=metric
                    gold[name]=ans.astype("<u4")
                print(tag,mode,key,metric["positions"],metric.get("changed_vs_live","-"),flush=True)
    with (args.out/(tag+".npz")).open("xb") as file:
        np.savez_compressed(file,**gold)
    result["predictions"]=sha(args.out/(tag+".npz"))
    record(args.out/(tag+".json"),result)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for key in ("root","build","out"):
        p.add_argument(key,type=Path)
    opt=p.parse_args()
    opt.out.mkdir()
    with threadpool_limits(1,user_api="blas"):
        faiss.omp_set_num_threads(4)
        for tag in ("nf","sci"):
            run(opt,tag)
