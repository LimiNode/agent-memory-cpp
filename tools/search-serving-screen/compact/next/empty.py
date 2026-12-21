"""Post hoc FiQA blank-text sensitivity, retaining all original judgments."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

import numpy as np
import pyarrow.parquet as pq

from fresh import LOCK
from layout_lab import record
from metrics import read, measures, intersection
from prepare_nf import sha,require


def run(root,exe,dest):
    dest.mkdir()
    path=root/"input"/"corpus.parquet"
    require(sha(path)==LOCK[path.name],"wrong corpus")
    docs=pq.read_table(path).to_pylist()
    valid=np.array([bool((d["title"]+" "+d["text"]).strip()) for d in docs])
    ids=np.flatnonzero(valid)
    empty=np.flatnonzero(~valid)
    selection=json.loads((root/"fiqa"/"selection.json").read_bytes())
    labels=selection["qrels"]
    affected=[qid for qid,judged in zip(selection["ids"],labels,strict=True)
              if set(judged).intersection(map(str,empty))]
    require(len(empty)==38 and affected==["5206"],"sensitivity set drift")
    cfg=json.loads((root/"fiqa.json").read_bytes())
    misses=json.loads((root/"fiqa-miss.json").read_bytes())
    proof=json.loads((root/"fiqa-provenance.json").read_bytes())
    result=dict(affected=affected,empty=empty.tolist(),missing=len(misses),
                empty_misses=sum(v["id"] in empty for v in misses),methods={})
    with tempfile.TemporaryDirectory(dir=dest) as scratch:
        cfg["n"]=len(ids)
        for key,width in [("fp",1536),("int8",388),("adc",96),("pq",64)]:
            src=Path(cfg[key])
            require(sha(src)==proof["files"][key],"altered column")
            out=Path(scratch)/key
            with out.open("xb") as file:
                x=np.memmap(src,"u1","r").reshape(len(docs),width)
                x[ids].tofile(file)
                if key=="fp":
                    result["distinct_blank_vectors"]=len(np.unique(x[empty],axis=0))
            cfg[key]=out.as_posix()
        record(dest/"subset.json",cfg)
        for tool in ("gnu","ms"):
            subprocess.run([exe[tool],dest/"subset.json",dest/("subset-"+tool+".txt"),
                            dest/("subset-"+tool+".ranks")],check=True)
    a,b=[read(dest,"subset",tag) for tag in ("gnu","ms")]
    require(np.array_equal(a[0],b[0]) and all(np.array_equal(v,b[1][k])
            for k,v in a[1].items()),"compiler drift")
    rows=a[1]
    full=ids[rows["all",0,"fp"][:,2:]]
    quant=ids[rows["all",0,"int8"][:,2:]]
    for (r,w,f),v in rows.items():
        top=ids[v[:,2:]]
        entry=measures(top,full,labels,selection["ids"])
        if f=="int8":
            entry.update(direct_order=int(np.all(top==quant,axis=1).sum()),
                         misses=int((10-intersection(top,quant)).sum()))
        result["methods"][f"{r}.{w}.{f}"]=entry
    record(dest/"blank.json",result)
    print(result["methods"]["l1.2048.int8"])


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for key in ("root","gnu","ms","dest"):
        p.add_argument(key,type=Path)
    args=p.parse_args()
    run(args.root.resolve(),dict(gnu=args.gnu.resolve(),ms=args.ms.resolve()),args.dest.resolve())
