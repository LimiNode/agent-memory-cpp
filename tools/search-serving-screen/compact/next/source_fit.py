"""Re-train from the recovered DE source rows, without access to queries."""
import argparse
import hashlib
from pathlib import Path
import time

import faiss
import numpy as np
from threadpoolctl import threadpool_limits

from fit_target import BOOK,METHODS,fit_lsq,source,thq
from layout_lab import record
from prepare_nf import require,sha
from r4_screen_build import load


TRAIN="1f581860cff679989f0661fb27623c650bc130e8ed4593b0abe08e5474c00b80"


def digest(data):
    return hashlib.sha256(np.ascontiguousarray(data)).hexdigest()


def run(args):
    source(args.books)
    require(sha(args.train)==TRAIN,"wrong training rows")
    x=np.fromfile(args.train,"<f4").reshape(25000,384)
    t=np.fromfile(args.books/"thresholds","<f4").reshape(384,3)
    audit=load("audit-thq-tq1-pq-residual-gate")
    c=audit.fit_centroids(x,t)
    require(digest(c)==BOOK["base"],"different centers")
    residual=x-thq(x,t,c)[1]
    codec=args.codec
    out=args.dest/(codec+".json")
    require(not out.exists(),"existing fit")
    start=time.perf_counter()
    if codec=="pq":
        tq=load("run-thq-turboquant-reference")
        knobs=[8,20260924,25,3]
        table=audit.fit_pq(residual-tq.quantize_residual(residual,1),*knobs)
    else:
        METHODS["lsq32"]=(1,32,20260957)
        knobs=METHODS[codec]
        table=fit_lsq(residual,codec)
    seconds=time.perf_counter()-start
    table=np.ascontiguousarray(table,dtype="<f4")
    ref=np.fromfile(args.books/(codec+".book"),"<f4").reshape(table.shape)
    require(np.isfinite(table).all() and sha(args.train)==TRAIN,"invalid source fit")
    report=dict(codec=codec,training=TRAIN,rows=len(x),thresholds=digest(t),base=digest(c),
                residual=digest(residual),reference=digest(ref),fresh=digest(table),
                equal=int(np.sum(ref.view("<u4")==table.view("<u4"))),total=int(ref.size),
                max_abs=float(np.max(abs(ref-table))),knobs=knobs,omp=faiss.omp_get_max_threads(),
                faiss=faiss.__version__,seconds=seconds,runner=sha(Path(__file__)))
    if report["fresh"]!=report["reference"]:
        with (args.dest/(codec+".book")).open("xb") as file:
            table.tofile(file)
    record(out,report)
    print(report,flush=True)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("train",type=Path)
    p.add_argument("books",type=Path)
    p.add_argument("codec",choices=["pq",*METHODS])
    p.add_argument("dest",type=Path)
    with threadpool_limits(1,user_api="blas"):
        faiss.omp_set_num_threads(8)
        run(p.parse_args())
