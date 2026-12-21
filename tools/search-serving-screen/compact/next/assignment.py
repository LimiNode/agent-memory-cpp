"""Separate book content, assignment effort, PRNG seed and batch shape."""
import argparse
import json
from pathlib import Path

import faiss
import numpy as np
from threadpoolctl import threadpool_limits

from binding import check, LOCKS
from fit_target import METHODS
from history import saved, order, table, decode_lsq
from layout_lab import record
from metrics import measures
from prepare_nf import require
from r4_matched_de import digest, grades, POOL
from r4_matched_oracle import decode_base


def encoder(name, root, effort, seed):
    groups,stages,_ = METHODS[name]
    books = np.fromfile(root/(name+".book"),"<f4").reshape(groups,stages,256,-1)
    if groups==1:
        q = faiss.LocalSearchQuantizer(384,stages,8)
        inner = [q]
    else:
        q = faiss.ProductLocalSearchQuantizer(384,groups,stages,8)
        inner = [faiss.downcast_AdditiveQuantizer(q.subquantizer(i)) for i in range(groups)]
    for model,book in zip(inner,books,strict=True):
        faiss.copy_array_to_vector(book.ravel(),model.codebooks)
        require(np.array_equal(faiss.vector_to_array(model.codebook_offsets),
                               np.arange(stages+1)*256),"book offsets")
        model.is_trained = True
        model.encode_ils_iters,model.icm_iters,model.nperts=effort
        if seed is not None:
            model.random_seed=seed
    q.is_trained=True
    return q,inner[0].random_seed


def encode(name, root, residual, effort=(16,4,4), seed=None, chunk=65536):
    q,actual=encoder(name,root,effort,seed)
    x=np.ascontiguousarray(residual,dtype="<f4")
    codes=np.concatenate([q.compute_codes(x[i:i+chunk]) for i in range(0,len(x),chunk)])
    return codes,actual


def test(args):
    cfg=json.loads((args.root/"de.json").read_bytes())
    proof=check(cfg,"de",LOCKS)
    model=Path(cfg["books"])
    held=np.fromfile(model/"de.held","<i8")
    teacher=np.fromfile(model/"de.teachers","<u4").reshape(-1,10)
    require(digest(teacher.astype("<i8"))==POOL["teachers"] and digest(held)==POOL["held"],"query or teacher")
    labels=[{str(i):g for i,g in row.items()} for row in grades(Path(cfg["fp"]).parents[1],held)]
    identities=list(map(str,held))
    queries=np.fromfile(cfg["queries"],"<f4").reshape(152,384)
    args.out.mkdir()
    for key,(groups,stages,seed) in METHODS.items():
        _,_,archive=saved(args.legacy,key)
        with np.load(archive,allow_pickle=False) as data:
            ids=data["selected_ids"]
            expected=data["codes_32" if key=="lsq32" else "codes"].reshape(-1,stages*groups)
        union,first,slots=np.unique(ids.ravel(),return_index=True,return_inverse=True)
        require(len(union)==18362 and np.array_equal(expected[first][slots],expected), "per-query codes")
        x=np.memmap(cfg["fp"],"<f4","r").reshape(-1,384)[union]
        base=decode_base(table(cfg,"adc",96)[union],np.fromfile(model/"base","<f4").reshape(384,4))
        flat=table(cfg,key,groups*stages+4)[union,:groups*stages]
        gold=expected[first]
        result={}
        def evaluate(tag,codes):
            reconstructed=decode_lsq(key,model,codes,base)
            pred=order(queries,ids,reconstructed[slots])["cos"]
            metrics=measures(pred,teacher,labels,identities)
            metrics.update(codes=digest(codes),matches_gold=int(np.all(codes==gold,axis=1).sum()),
                           matches_flat=int(np.all(codes==flat,axis=1).sum()),
                           mse=float(np.mean((x-reconstructed)**2)))
            result[tag]=metrics
        evaluate("gold",gold)
        evaluate("flat",flat)
        for tag,effort,s,chunk in [
                ("quick",(1,1,1),None,65536), ("quick4k",(1,1,1),None,4096),
                ("seed",(1,1,1),seed,65536), ("strong",(16,4,4),seed,65536),
                ("transfer",(16,4,4),20260921,65536)]:
            codes,actual=encode(key,model,x-base,effort,s,chunk)
            evaluate(tag,codes)
            result[tag].update(seed=actual,effort=effort,batch=chunk)
            print(key,tag,actual,result[tag]["matches_gold"],result[tag]["recall"],flush=True)
        record(args.out/(key+".json"),dict(proof=proof,union=digest(union),count=len(union),
                                           faiss=faiss.__version__,results=result))


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for key in ("root","legacy","out"):
        p.add_argument(key,type=Path)
    with threadpool_limits(1,user_api="blas"):
        faiss.omp_set_num_threads(4)
        test(p.parse_args())
