"""Audit the archived v4 LSQ CLI seed versus the effective per-width seed."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

import faiss
import numpy as np
from threadpoolctl import threadpool_limits

from assignment import encode
from history import saved, order, table, decode_lsq
from layout_lab import record
from metrics import intersection
from prepare_nf import require
from r4_matched_de import digest, POOL, verified, CORPUS, BASE, QUERY
from r4_matched_oracle import decode_base


def run(args):
    record0,rows,codes=saved(args.legacy,"lsq32")
    commit="348efbd24e088e2e59728df622750f89fad7c8eb"
    file="tools/agent-memory-bench/run-thq-faiss-lsq-replay.py"
    source=subprocess.check_output(["git","-C",args.repo,"show",commit+":"+file])
    require(record0["runner_sha256"] in [hashlib.sha256(b).hexdigest()
            for b in (source,source.replace(b"\n",b"\r\n"))] and
            b"fit_lsq(residual, m, a.lsq_seed + m," in source,"v4 seed expression")
    cfg=json.loads((args.root/"de.json").read_bytes())
    folder=Path(cfg["books"])
    with np.load(codes,allow_pickle=False) as data:
        ids=data["selected_ids"]
        union,first,slots=np.unique(ids.ravel(),return_index=True,return_inverse=True)
        gold=data["codes_32"].reshape(-1,32)[first]
    teacher=np.fromfile(folder/"de.teachers","<u4").reshape(-1,10)
    require(digest(teacher.astype("<i8"))==POOL["teachers"],"teacher")
    queries=np.fromfile(verified(Path(cfg["queries"]),QUERY),"<f4").reshape(152,384)
    docs=np.memmap(verified(Path(cfg["fp"]),CORPUS),"<f4","r").reshape(-1,384)[union]
    verified(Path(cfg["adc"]),BASE)
    base=decode_base(table(cfg,"adc",96)[union],np.fromfile(folder/"base","<f4").reshape(384,4))
    seed=record0["lsq_config"]["random_seed"]
    out,actual=encode("lsq32",folder,docs-base,seed=seed+32)
    pred=order(queries,ids,decode_lsq("lsq32",folder,out,base)[slots])["cos"]
    result=dict(cli=seed,effective=actual,runner=commit,assignment=digest(out),gold=digest(gold),
                same=int(np.all(out==gold,axis=1).sum()),n=len(union),
                hits=int(intersection(pred,teacher).sum()),
                same_output=int(np.all(pred==[x["top10_ids"] for x in rows],axis=1).sum()))
    print(result)
    record(args.out,result)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for key in ("repo","root","legacy","out"):
        p.add_argument(key,type=Path)
    with threadpool_limits(1,user_api="blas"):
        faiss.omp_set_num_threads(4)
        run(p.parse_args())
