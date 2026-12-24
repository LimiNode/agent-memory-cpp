"""Separate book float drift from stochastic reassignment on the old DE pool."""
import argparse
import json
from pathlib import Path

import faiss
import numpy as np
from threadpoolctl import threadpool_limits

from assignment import encode
from fit_target import METHODS,source
from history import saved,order,table,decode_lsq
from layout_lab import record
from prepare_nf import require,sha
from r4_matched_de import digest,verified,CORPUS,BASE,QUERY
from r4_matched_oracle import decode_base


def run(args):
    codec=args.codec
    fit=json.loads((args.output/(codec+".json")).read_bytes())
    cfg=json.loads((args.root/"de.json").read_bytes())
    model=Path(cfg["books"])
    source(model)
    ref=model/(codec+".book")
    current=args.output if fit["fresh"]!=fit["reference"] else model
    new=current/ref.name
    require(sha(new)==fit["fresh"] and sha(ref)==fit["reference"],"book mismatch")
    old=np.fromfile(ref,"<f4")
    fresh=np.fromfile(new,"<f4")
    require(len(fresh)==len(old)==fit["total"] and
            int((fresh.view("<u4")==old.view("<u4")).sum())==fit["equal"] and
            float(np.max(np.abs(fresh-old)))==fit["max_abs"],"source comparison")
    _,rows,path=saved(args.legacy,codec)
    with np.load(path,allow_pickle=False) as history:
        ids=history["selected_ids"]
        groups,stages,seed=fit["knobs"]
        codes=history["codes_32" if codec=="lsq32" else "codes"].reshape(-1,stages*groups)
        union,first,slots=np.unique(ids.ravel(),return_index=True,return_inverse=True)
        gold=codes[first]
        require(len(union)==18362 and np.array_equal(gold[slots],codes),"saved assignment")
    queries=np.fromfile(verified(Path(cfg["queries"]),QUERY),"<f4").reshape(152,384)
    docs=np.memmap(verified(Path(cfg["fp"]),CORPUS),"<f4","r").reshape(-1,384)[union]
    verified(Path(cfg["adc"]),BASE)
    base=decode_base(table(cfg,"adc",96)[union],np.fromfile(model/"base","<f4").reshape(384,4))
    reassigned,actual=encode(codec,current,docs-base,seed=seed)
    require(actual==seed and gold.shape==reassigned.shape,"effort")
    control=decode_lsq(codec,model,gold,base)
    predictions={}
    details={}
    for name,candidate in (("saved",gold),("assigned",reassigned)):
        v=decode_lsq(codec,current,candidate,base)
        top=order(queries,ids,v[slots])["cos"].astype("<u4")
        predictions[name]=top
        details[name]=dict(same_vector=int(np.all(v==control,axis=1).sum()),
            max_abs=float(np.max(np.abs(v-control))),
            order=int(np.all(top==[r["top10_ids"] for r in rows],axis=1).sum()))
    result=dict(codec=codec,fit=sha(args.output/(codec+".json")),omp=faiss.omp_get_max_threads(),
                faiss=faiss.__version__,docids=digest(union),gold=digest(gold),assigned=digest(reassigned),
                same_codes=int(np.all(gold==reassigned,axis=1).sum()),profiles=details,
                runner=sha(Path(__file__)))
    dest=args.output/(codec+"-drift.npz")
    with dest.open("xb") as file:
        np.savez(file,**predictions)
    result["predictions"]=sha(dest)
    record(dest.with_suffix(".json"),result)
    print(codec,result["same_codes"],details,flush=True)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for key in ("root","legacy","output"):
        p.add_argument(key,type=Path)
    p.add_argument("codec",choices=METHODS)
    with threadpool_limits(1,user_api="blas"):
        faiss.omp_set_num_threads(4)
        run(p.parse_args())
