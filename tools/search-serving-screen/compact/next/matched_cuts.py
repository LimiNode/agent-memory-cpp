"""Source cut population and full refilter controls, after the primary FiQA panel."""
import argparse
from pathlib import Path
import subprocess
import tempfile

import faiss
import numpy as np
from threadpoolctl import threadpool_limits

from fit_target import BOOK, split, thq
from layout_lab import record
from prepare_nf import require,sha
from r4_matched_oracle import float_column
from r4_screen_build import load
from r4_screen_layers import dump
from source_fit import TRAIN,digest
from target_eval import Observations, json_at, native_encoder

PROFILES=("prefix25","de25","fiqa25")


def cuts(x):
    return np.ascontiguousarray(np.quantile(x,[.25,.5,.75],axis=0).T,dtype="<f4")


def run(args):
    obs=Observations(args.root)
    require(sha(args.train)==TRAIN,"DE training set")
    de=np.fromfile(args.train,"<f4").reshape(25000,384)
    prefix=Path(json_at(args.root/"german.json")["fp"])
    require(sha(prefix)=="d4f67ebe91faa159eaaeb7884281ad0d0057c27cdb67c4007f260c6442636007","DE column")
    lead=np.fromfile(prefix,"<f4",count=100000*384).reshape(-1,384)
    ref=cuts(lead)
    require(digest(ref)==BOOK["thresholds"],"different DE cuts")
    audit=load("audit-thq-tq1-pq-residual-gate")
    tq=load("run-thq-turboquant-reference")
    base=audit.fit_centroids(de,ref)
    require(digest(base)==BOOK["base"],"different DE base")
    args.dest.mkdir()
    receipt=dict(source=TRAIN,source_prefix=digest(lead),cuts100=digest(ref),
                 source_base=digest(base),de25_difference=int(np.sum(ref!=cuts(de))),
                 encoder=sha(args.encoder),profiles={},faiss=faiss.__version__,
                 host={a:sha(getattr(args,a)) for a in ("gnu","ms")})
    for tag in PROFILES:
        sample=obs.docs[split()] if tag=="fiqa25" else de
        t=cuts(lead[:25000] if tag=="prefix25" else sample)
        c=audit.fit_centroids(sample,t)
        with tempfile.TemporaryDirectory(dir=args.dest) as scratch:
            work=Path(scratch).resolve()
            if tag=="fiqa25":
                bookdir=args.root/"joint"
                require(digest(t)==sha(bookdir/"thresholds") and digest(c)==sha(bookdir/"base"),
                        "different FiQA fit")
                book=np.fromfile(bookdir/"pq.book","<f4").reshape(8,256,48)
            else:
                x=sample-thq(sample,t,c)[1]
                book=audit.fit_pq(x-tq.quantize_residual(x,1),8,20260924,25,3)
            packed,decoded=thq(obs.docs,t,c)
            dump(work/"thresholds",t)
            dump(work/"base",c)
            dump(work/"pq.book",book)
            dump(work/"ordinal",packed)
            side=native_encoder(obs,t,c,packed,work,args.encoder,work)
            dump(work/"side",side)
            cfg=dict(json_at(args.root/"fiqa.json"),books=str(work),
                     adc=str(work/"ordinal"),pq=str(work/"side"))
            record(work/"cfg.json",cfg)
            paths={}
            for arch in ("gnu","ms"):
                directory=args.dest if arch=="gnu" else work
                paths[arch]=[directory/(tag+"-"+arch+ext) for ext in (".txt",".ranks")]
                subprocess.run([getattr(args,arch),work/"cfg.json",*paths[arch]],
                               check=True,capture_output=True)
            hashes=[sha(p) for p in paths["gnu"]]
            require(hashes==[sha(p) for p in paths["ms"]],"different native results")
        record(args.dest/(tag+".json"),dict(n=len(obs.docs),q=len(obs.q)))
        signs=np.unpackbits(side[:,:48],axis=1,bitorder="little")
        v=decoded+tq.inverse_rotate(np.where(signs,.7978846,-.7978846)).astype(np.float64)*float_column(side,48)[:,None]
        obs.add(tag+"_tq",v)
        obs.add(tag+"_pq",v+book[np.arange(8),side[:,52:60]].reshape(-1,384),float_column(side,60))
        receipt["profiles"][tag]=dict(t=digest(t),c=digest(c),train=digest(sample),
                book=digest(book),packed=digest(packed),side=digest(side),matched=hashes)
    require(sha(args.encoder)==receipt["encoder"] and all(sha(getattr(args,a))==v
            for a,v in receipt["host"].items()),"binary drift")
    obs.save(args.dest,receipt)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for key in ("root","train","encoder","gnu","ms","dest"):
        p.add_argument(key,type=Path)
    with threadpool_limits(1,user_api="blas"):
        faiss.omp_set_num_threads(8)
        run(p.parse_args())
