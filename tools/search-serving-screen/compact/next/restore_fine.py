"""Restore only the two required u32 artifacts; verify against the archived bank."""
import argparse
import json
from pathlib import Path
import numpy as np

from binding import check, LOCKS
from layout_lab import record
from prepare_nf import require,sha
from r4_screen_layers import dump


def restore(root,dest):
    cfg=json.loads((root/"de.json").read_bytes())
    proof=check(cfg,"de",LOCKS)
    dest.mkdir()
    seen=np.zeros(1000000,dtype="u1")
    rows=np.zeros((1000000,388),dtype="u1")
    for seed in cfg["seeds"]:
        counts=np.fromfile(seed["counts"],"<u4")
        order=np.fromfile(seed["order"],"<u4")
        width=np.arange(len(order))-np.repeat(np.cumsum(counts,dtype="<i8")-counts,counts)
        ids=order[width<32]
        blocks=np.memmap(seed["fine"],"u1","r").reshape(len(ids),388)
        for start in range(0,len(ids),8192):
            subset=ids[start:start+8192]
            reuse=seen[subset]>0
            tile=blocks[start:start+8192]
            require(np.array_equal(rows[subset[reuse]],tile[reuse]),"conflicting fine row")
            rows[subset]=tile
            seen[subset]+=1
    ids=np.flatnonzero(seen).astype("<u4")
    dump(dest/"u32.ids",ids)
    dump(dest/"u32.codes",rows[ids])
    hashes={p.name:sha(p) for p in dest.iterdir()}
    require(hashes=={
        "u32.ids":"cf130008eea203a32c80e562546b491e73fd13e1287aa337d70480872941ebaf",
        "u32.codes":"d97d592cb912e1bd9505817e0906c950095ad53eccf8455614cc3c3f4d6efd49"},
        "archived bank mismatch")
    record(dest/"restored.json",dict(source=proof,hashes=hashes,unique=len(ids),seen=int(seen.sum())))


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("source",type=Path)
    p.add_argument("out",type=Path)
    args=p.parse_args()
    restore(args.source,args.out)
