"""Cross two candidate selections with fixed assignments on their union."""
import argparse
import json
from pathlib import Path
import faiss
import numpy as np
from threadpoolctl import threadpool_limits

from assignment import encode
from binding import check, LOCKS
from fit_target import METHODS
from history import saved, order, table, decode_lsq
from layout_lab import record
from metrics import intersection, measures
from prepare_nf import require,sha
from r4_matched_de import digest, grades, POOL
from r4_matched_oracle import decode_base


def run(root,legacy,out):
    cfg=json.loads((root.parent/"compact21/de.json").read_bytes())
    proof=check(cfg,"de",LOCKS)
    books=Path(cfg["books"])
    path=root/"dev-gnu.ranks"
    require(sha(path)==json.loads((root/"continuity.json").read_bytes())["ranks"],"different ADC trace")
    current=np.fromfile(path,"<u4").reshape(152,2,2048)[:,1,:128]
    _,_,artifact=saved(legacy,"pq")
    with np.load(artifact,allow_pickle=False) as data:
        old=data["thq_candidate_ids"].reshape(152,128)
    both=np.unique(np.concatenate([old,current]))
    x=np.memmap(cfg["fp"],"<f4","r").reshape(-1,384)[both]
    y=decode_base(table(cfg,"adc",96)[both],np.fromfile(books/"base","<f4").reshape(384,4))
    q=np.fromfile(cfg["queries"],"<f4").reshape(-1,384)
    fp=np.fromfile(books/"de.teachers","<u4").reshape(152,10)
    held=np.fromfile(books/"de.held","<i8")
    require(digest(fp.astype("<i8"))==POOL["teachers"] and digest(held)==POOL["held"],"query or teacher")
    labels=[{str(i):g for i,g in row.items()} for row in grades(Path(cfg["fp"]).parents[1],held)]
    identities=list(map(str,held))
    result=dict(source=proof,union=len(both),digest=digest(both),selections=sha(path),
                source_fit=sha(books/"base"),methods={})
    out.mkdir()
    for name,(groups,stages,nominal) in METHODS.items():
        seed=nominal+32 if name=="lsq32" else nominal
        width=groups*stages
        mapped=table(cfg,name,width+4)[both,:width]
        _,_,archive=saved(legacy,name)
        with np.load(archive,allow_pickle=False) as receipt:
            gold=receipt["codes_32" if name=="lsq32" else "codes"].reshape(-1,width)
        assignments={"flat":mapped}
        for tag,effort in (("quick",(1,1,1)),("strong",(16,4,4))):
            codes,actual=encode(name,books,x-y,effort,seed)
            require(actual==seed,"different seed")
            assignments[tag]=codes
        for tag,codes in assignments.items():
            values=decode_lsq(name,books,codes,y)
            pred={}
            info=dict(assignments=digest(codes),mse=float(np.mean((x-values)**2)),seed=seed if tag!="flat" else None)
            for key,ids in (("old",old),("new",current)):
                offset=np.searchsorted(both,ids.ravel())
                ranked=order(q,ids,values[offset])["cos"]
                pred[key]=ranked.astype("<u4")
                scores=measures(ranked,fp,labels,identities)
                present=intersection(fp,ids)
                scores.update(filter_loss=int((10-present).sum()),
                              final_loss=int(present.sum()-scores["positions"]))
                if key=="old":
                    info["matches_old_slots"]=int(np.all(codes[offset]==gold,axis=1).sum())
                info[key]=scores
            info["changed"]=int(np.any(pred["new"]!=pred["old"],axis=1).sum())
            path=out/(name+"-"+tag+".npz")
            with path.open("xb") as file:
                np.savez_compressed(file,**pred)
            info["results"]=sha(path)
            result["methods"][name+"."+tag]=info
            print(name,tag,info["old"]["positions"],info["new"]["positions"],flush=True)
    record(out/"report.json",result)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for key in ("root","legacy","out"):
        p.add_argument(key,type=Path)
    with threadpool_limits(1,user_api="blas"):
        faiss.omp_set_num_threads(3)
        a=p.parse_args()
        run(a.root.resolve(),a.legacy,a.out)
