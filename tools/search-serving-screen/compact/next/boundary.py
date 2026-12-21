"""Diagnose all L1 misses at 2048 by independent byte histograms."""
import argparse
import json
from pathlib import Path

import numpy as np

from layout_lab import record
from metrics import read
from prepare_nf import require


def cases(root,name):
    cfg = json.loads((root/(name+".json")).read_bytes())
    selection = json.loads((root/name/"selection.json").read_bytes())
    q = np.fromfile(cfg["queries"],"<f4").reshape(-1,384)
    t = np.fromfile(Path(cfg["books"])/"thresholds","<f4").reshape(384,3)
    codes = np.memmap(cfg["adc"],"u1","r").reshape(cfg["n"],96)
    unpack = (np.arange(256)[:,None]>>np.arange(0,8,2))&3
    ranks,rows=read(root,name,"gnu")
    examples=[]
    for i,full in enumerate(rows["all",0,"int8"][:,2:]):
        prefix=ranks[i,0]
        if np.array_equal(full,rows["l1",2048,"int8"][i,2:]):
            continue
        levels=(q[i,:,None]>t).sum(axis=1).reshape(96,4)
        table=np.abs(unpack[:,None,:]-levels).sum(axis=2).astype("u1")
        # Independent selection: sort every document by (distance, ID).
        d=table[codes,np.arange(96)].sum(axis=1,dtype="<u2")
        ordered=np.argsort(d,kind="stable")
        require(np.array_equal(ordered[:2048],prefix),"native selection mismatch")
        cutoff=int(d[prefix[-1]])
        for j,k in enumerate(full):
            if k not in prefix:
                score=int(d[k])
                examples.append(dict(index=i,topic=selection["ids"][i],id=int(k),
                                     direct_rank=j+1,cutoff=cutoff,score=score,
                                     strict_before=int((d<score).sum()),
                                     tied=int((d==score).sum()),tie_at_cut=score==cutoff,
                                     l1_rank=int(np.flatnonzero(ordered==k)[0])+1))
    return examples


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("name",choices=("german","fiqa"))
    p.add_argument("root",type=Path)
    p.add_argument("out",type=Path)
    args=p.parse_args()
    result=cases(args.root,args.name)
    record(args.out,result)
    print(result)
