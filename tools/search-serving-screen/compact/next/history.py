"""Cross the historical and current *same query* denominators; no refits."""
import argparse
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from binding import LOCKS, check
from fit_target import METHODS, source
from layout_lab import record
from metrics import intersection, measures
from r4_matched_de import digest, grades, verified, POOL
from r4_matched_oracle import decode_base, float_column
from r4_screen_build import load, require, sha


ARCHIVE = {
    "lsq32": ("canonical-lsq-25k-strong-v1/seed-20260925/lsq.result.json",
              "4aa62b334f5c0cc23d069a918a7a26aaa4369117bee598797885b17099cd8fae", "faiss_lsq32"),
    "plsq4": ("fidelity-closure-payload-v1/plsq8x4x8-full/result.json",
              "0f7ffbd76e871f7a1e78ce7acf83281ceab2149a32c2bdf61041b495516ee9ec", "faiss_plsq_8x4x8"),
    "plsq6": ("fidelity-closure-payload-v1/plsq8x6x8-full/result.json",
              "50ece673d4a96affdaa387c320485e678962c7bec6af346505e6bf68347256ff", "faiss_plsq_8x6x8"),
    "pq": ("strong-pq-replay-v1/pq8.result.json",
           "eca6d9f782b61ecdd837eafdc0555b57ae7a2aa4a5ae71e54fe0a69eeaeeb50e", "tq1_pq8_k128")
}


def table(cfg,name,width):
    return np.memmap(cfg[name],"u1","r").reshape(cfg["n"],width)


def decode_lsq(name,model,side,base):
    parts,stages,_ = METHODS[name]
    book = np.fromfile(model/(name+".book"),"<f4").reshape(parts,stages,256,-1)
    result = base.astype(np.float64).reshape(len(base),parts,-1)
    for i in range(parts):
        for j in range(stages):
            result[:,i] += book[i,j,side[:,i*stages+j]]
    return result.reshape(len(base),384)


def reconstruction(cfg,ids):
    model = Path(cfg["books"])
    centers = np.fromfile(model/"base","<f4").reshape(384,4)
    base = decode_base(table(cfg,"adc",96)[ids],centers)
    yield "base",base,None
    for key,(parts,stages,_) in METHODS.items():
        w=parts*stages
        side = table(cfg,key,w+4)[ids]
        yield key,decode_lsq(key,model,side,base),float_column(side,w)
    rslm = load("rslm-faithful-reference")
    side=table(cfg,"rslm1",52)[ids]
    inner,outer = side[:,48:].copy().view("<u2").T
    v=base.astype(np.float64)+rslm.decode_joint1(side[:,:48],inner)
    scale=np.array([rslm.ue7m9_decode(int(s)) for s in outer])
    yield "rslm1",v,1/scale
    side=table(cfg,"pq",64)[ids]
    tq=load("run-thq-turboquant-reference")
    signs=np.unpackbits(side[:,:48],axis=1,bitorder="little")
    direction=tq.inverse_rotate(np.where(signs,.7978846,-.7978846)).astype(np.float64)
    v=base+direction*float_column(side,48)[:,None]
    yield "tq",v,None
    book=np.fromfile(model/"pq.book","<f4").reshape(8,256,48)
    yield "pq",v+book[np.arange(8),side[:,52:60]].reshape(-1,384),float_column(side,60)


def order(q,ids,values,stored=None):
    dot = np.einsum("ijk,ik->ij",values.reshape(*ids.shape,384),q,dtype=np.float64)
    norm=np.linalg.norm(values.astype(np.float64),axis=1).reshape(ids.shape)
    native=norm if stored is None else stored.reshape(ids.shape)
    def top(scores):
        require(np.all(np.isfinite(scores)), "non-finite scores")
        return np.take_along_axis(ids, np.lexsort((ids,-scores),axis=1)[:,:10],axis=1)
    return dict(packed=top(dot/native),cos=top(dot/norm),dot=top(dot))


def saved(root,key):
    info,lock,arm=ARCHIVE[key]
    path=verified(root/info,lock)
    r=json.loads(path.read_bytes())
    selection=[row for row in r["rows"] if row["arm"]==arm]
    require([row["query"] for row in selection]==list(range(152)), "query order")
    if key=="pq":
        codes=verified(path.parent/"pq8.artifact.npz",r["artifact_sha256"])
    elif key=="lsq32":
        codes=verified(path.parent/"lsq.codes.npz",r["artifact_hashes"]["codes"])
    else:
        codes=verified(path.parent/"codes.npz",r["codes_sha256"])
    return r,selection,codes


def native(root):
    result={}
    for filename in ["de-gnu.txt","de-gnu-residual.txt"]:
        for line in (root/filename).read_text().splitlines():
            qi,route,width,kind,*values=line.split()
            if (route,width) not in [("all","0"),("scan","128")]:
                continue
            rows=result.setdefault((route,kind),[])
            require(int(qi)==len(rows),"answer order")
            rows.append([int(x) for x in values[-10:]])
    return {k:np.asarray(v) for k,v in result.items()}


def run(args):
    cfg=json.loads((args.root/"de.json").read_bytes())
    proof=check(cfg,"de",LOCKS)
    model=Path(cfg["books"])
    source(model)
    fp=np.fromfile(model/"de.teachers","<u4").reshape(152,10)
    held=np.fromfile(model/"de.held","<i8")
    require(digest(fp.astype("<i8"))==POOL["teachers"] and digest(held)==POOL["held"],"query or teacher")
    labels=[{str(i):g for i,g in row.items()} for row in grades(Path(cfg["fp"]).parents[1],held)]
    identities=list(map(str,held))
    q=np.fromfile(cfg["queries"],"<f4").reshape(152,384)
    historical,rows,archive=saved(args.legacy,"pq")
    with np.load(archive,allow_pickle=False) as data:
        old=data["thq_candidate_ids"].reshape(152,128)
        prior=data["candidate_ids"].astype("<u4")
        offsets=data["offsets"]
        require(digest(prior)==POOL["ids_8192"] and digest(offsets)==POOL["offsets_8192"] and
                np.array_equal(old,[r["thq4_top128_ids"] for r in rows]),"different A8192")
    current=np.fromfile(args.ranks,"<u4").reshape(152,2,2048)[:,1,:128]
    live=native(args.root)
    require(np.array_equal(live["all","fp"],fp),"full teacher changed")
    result=dict(ranks=sha(args.ranks),inputs=proof,
                common_slots=int(intersection(old,current).sum()),ordered=int((old==current).all(axis=1).sum()),
                historical_lengths=np.diff(offsets).tolist(),methods={})
    top={}
    def add(tag,ids,pool):
        ref=fp if pool is None else ids if tag==pool+".fp" else top[pool+".fp"]
        v=measures(ids,fp,labels,identities)
        v["conditional"]=float(intersection(ids,ref).mean()/10)
        v["digest"]=digest(ids.astype("<u4"))
        top[tag]=ids
        result["methods"][tag]=v

    add("full.fp",fp,None)
    for pool,ids in (("old",old),("new",current)):
        take=ids.ravel()
        docs=np.memmap(cfg["fp"],"<f4","r").reshape(-1,384)[take]
        teacher=order(q,ids,docs)["dot"]
        require(np.array_equal(intersection(fp,ids),intersection(fp,teacher)), "conditional teacher")
        add(pool+".fp",teacher,pool)
        for key,v,norm in reconstruction(cfg,take):
            ranked=order(q,ids,v,norm)
            for k,answer in ranked.items():
                add(f"{pool}.{key}.{k}",answer,pool)
            if pool=="new" and key!="base":
                add("scan."+key,live["scan",key],pool)
                add("full."+key,live["all",key],None)
                result["methods"]["scan."+key]["oracle_changed"]=int(np.sum(
                    np.any(live["scan",key]!=ranked["packed"],axis=1)))
    old_base=decode_base(table(cfg,"adc",96)[old.ravel()],
                         np.fromfile(model/"base","<f4").reshape(384,4))
    for key in ARCHIVE:
        receipt,rows,code_path=saved(args.legacy,key)
        hashes=receipt["source_hashes"]
        for field,column in [("queries","queries"),("documents","fp"),("thq4-codes","adc")]:
            require(hashes[field]==proof["payload"][column],"unmatched source "+field)
        answer=np.asarray([r["top10_ids"] for r in rows])
        add("saved."+key,answer,"old")
        summary=result["methods"]["saved."+key]
        require(abs(summary["recall"]-np.mean([r["teacher_overlap"] for r in rows]))<1e-10,
                "different teacher recall")
        summary["receipt_ndcg"]=float(np.mean([r["qrels_ndcg10"] for r in rows]))
        summary["rescored_changed"]=int(np.sum(np.any(top["old."+key+".packed"]!=answer,axis=1)))
        with np.load(code_path,allow_pickle=False) as data:
            if key=="pq":
                uniq=data["unique_ids"]
                require(np.array_equal(uniq,np.unique(old)), "unexpected union")
                side=table(cfg,"pq",64)[uniq]
                summary["pq_rows_equal"]=int(np.sum((side[:,52:60]==data["pq_codes"]).all(axis=1)))
                pred=data["base"]+data["tq_decoded"]+data["pq_centroids"][
                    np.arange(8),data["pq_codes"]].reshape(-1,384)
                idx=np.searchsorted(uniq,old.ravel())
                exact=order(q,old,pred[idx],data["corrected_norms"][idx])["packed"]
            else:
                require(np.array_equal(data["selected_ids"],old), "different historical selections")
                suffix="_32" if key=="lsq32" else ""
                codes=data["codes"+suffix].reshape(len(old_base),-1)
                w=codes.shape[1]
                flat=table(cfg,key,w+4)[old.ravel(),:w]
                summary["historical_slots"]=len(codes)
                summary["same_codes"]=int(np.sum(np.all(codes==flat,axis=1)))
                decoded=decode_lsq(key,model,codes,old_base)
                exact=order(q,old,decoded,data["final_norms"+suffix])["packed"]
            summary["archive_decode_changed"]=int(np.any(answer!=exact,axis=1).sum())
            print(key,summary["recall"],summary["rescored_changed"],summary["archive_decode_changed"])
    for k in ("old","new","scan","full"):
        print(k,{tag:round(x["recall"],5) for tag,x in result["methods"].items()
                 if tag.startswith(k+".") and not tag.endswith((".cos",".dot"))})
    record(args.out,result)
    if args.witness:
        with args.witness.open("xb") as file:
            np.savez_compressed(file,old=old.astype("<u4"),new=current.astype("<u4"),
                                indices=held.astype("<i8"),
                                **{k:v.astype("<u4") for k,v in top.items()})


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for key in ("root","legacy","ranks","out"):
        p.add_argument(key,type=Path)
    p.add_argument("--witness",type=Path)
    with threadpool_limits(1):
        run(p.parse_args())
