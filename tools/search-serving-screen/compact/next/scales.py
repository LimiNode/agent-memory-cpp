"""Bound, research-only routing scales for a matching signed document column."""
import argparse
import json
from pathlib import Path

import numpy as np

from binding import LOCKS
from layout_lab import fingerprint,record
from prepare_nf import require,sha


def audit(root):
    cfg = json.loads((root/"german.json").read_bytes())
    reps = root/"reps"
    proof = json.loads((reps/"restored.json").read_bytes())
    paths = {k:reps/k for k in ("u32.codes","u32.ids")}
    paths["int8"] = Path(cfg["int8"])
    hashes = {k:sha(p) for k,p in paths.items()}
    require(fingerprint(proof["source"])==LOCKS["de"] and
            hashes==dict(proof["hashes"],int8=proof["source"]["payload"]["int8"]),
            "unmatched quantization sources")
    ids = np.fromfile(paths["u32.ids"],"<u4")
    require(len(ids)==991442 and ids[-1]<1000000 and np.all(ids[1:]>ids[:-1]),"bad row ID")
    a = np.memmap(paths["u32.codes"],"u1","r").reshape(len(ids),388)
    b = np.memmap(paths["int8"],"u1","r").reshape(1000000,388)
    scale = np.zeros(1000000,dtype="<f4")
    ratio = np.empty(len(ids),dtype="<f4")
    different = 0
    for start in range(0,len(ids),16384):
        subset = slice(start,start+16384)
        x,y = a[subset],b[ids[subset]]
        require((x[:,:384]<255).all() and
                np.array_equal(x[:,:384]-np.uint8(127),y[:,:384]),"different signed coordinates")
        left,right = [v[:,384:].view("<f4").ravel() for v in (x,y)]
        require(all(np.isfinite(v).all() and np.all(v>0) for v in (left,right)),"bad scale")
        scale[ids[subset]] = left
        different += int((left!=right).sum())
        ratio[subset] = left/right
    require(all(sha(p)==hashes[k] for k,p in paths.items()),"changed input")
    dest = reps/"step.f32"
    with dest.open("xb") as f:
        f.write(scale.tobytes())
    result = dict(inputs=hashes, rows=len(ids), coordinates=len(ids)*384, changed_coordinates=0,
                  changed_scales=different, ratio=np.percentile(ratio,[0,1,50,99,100]).tolist(),
                  bytes=dest.stat().st_size, step=sha(dest))
    record(reps/"step.json",result)
    print(result)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("root",type=Path)
    audit(p.parse_args().root)
