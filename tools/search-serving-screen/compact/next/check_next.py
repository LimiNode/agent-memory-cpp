"""Short native integration control without network, NumPy or archived fixtures."""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from check_fixture import binary, run, must


def test(args, folder):
    n, count = 2093, 5
    rnd = random.Random(20261221)

    def vectors(rows):
        return [[rnd.randint(-39,39)/128 for _ in range(384)] for _ in range(rows)]

    def flat(rows):
        return b"".join(struct.pack("<384f",*v) for v in rows)

    levels = [-.125, 0., .125]
    binary(folder/"thresholds",struct.pack("<3f",*levels)*384)
    binary(folder/"base",struct.pack("<4f",-.2,-.06,.06,.2)*384)
    binary(folder/"pq.book",struct.pack("<f",0.)*(8*256*48))
    docs = vectors(n)
    docs[1] = docs[2000]
    q = vectors(count)
    q[0] = docs[1]
    numeric = binary(folder/"fp",flat(docs))
    query = binary(folder/"queries",flat(q))
    ordinals = [[sum(x>k for k in levels) for x in v] for v in docs]
    codes = bytes(sum(row[i+j]<<(2*j) for j in range(4)) for row in ordinals for i in range(0,384,4))
    adc = binary(folder/"ord",codes)
    cfg = dict(fp=numeric, adc=adc, queries=query, n=n, q=count, books=folder.as_posix(),
               pq=(folder/"pq").as_posix(), int8=(folder/"i8").as_posix())
    subprocess.run([args.encoder,folder,numeric,adc,str(n),cfg["pq"],cfg["int8"]],check=True)
    spec = binary(folder/"config",json.dumps(cfg).encode())
    out, pool = folder/"rankings",folder/"pools"
    subprocess.run([args.holdout,spec,out,pool],check=True)
    expected={}
    for line in out.read_text().splitlines():
        idx,route,w,kind,_,_,*ranking=line.split()
        expected[int(idx),route,int(w),kind]=list(map(int,ranking))
    must(len(expected)==count*35,"missing holdout results")
    stored=pool.read_bytes()
    must(len(stored)==count*2*2048*4,"missing filter trace")
    # Independent integer sum, including ties at the 2048 boundary.
    for i,query in enumerate(q):
        levels_q=[sum(x>k for k in levels) for x in query]
        distance=[sum(abs(x-y) for x,y in zip(row,levels_q)) for row in ordinals]
        want=sorted(range(n),key=lambda j:(distance[j],j))[:2048]
        got=struct.unpack_from("<2048I",stored,i*2*2048*4)
        must(want==list(got),"wrong thermometer order")

    for kind in ("int8","half","pq"):
        params=dict(first="adc",last=kind,a=42,b=21,split=True,page=4096,rows=n,
                    identity=hashlib.sha256((kind+"-test").encode()).hexdigest())
        request=dict(dir=(folder/("db-"+kind)).as_posix(),spec=params)
        run(args.fixture, dict(request, action="create", input=cfg))
        plans=[dict(limit=w, eligible=n, count=count, reps=2, sweep=False,ordinal_l1=(r=="l1"))
               for r in ("adc","l1") for w in (128,512,1024,2048)]
        call=dict(request, q=count,queries=cfg["queries"],route="none",index={},jobs=plans,
                  books=cfg["books"])
        result=run(args.serve,call)
        must(len(result["series"])==8,"incomplete workload")
        for plan,series in zip(plans,result["series"]):
            route="l1" if plan["ordinal_l1"] else "adc"
            truth=[expected[i,route,plan["limit"],kind] for i in range(count)]
            must([s["top"] for s in series["samples"]]==truth*2,"different MDBX output")
        for bad in (dict(limit=5001),dict(trace=True),dict(stage=True)):
            run(args.serve,dict(call,jobs=[dict(plans[-1],**bad)]),"unsupported query shape")


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for k in ("encoder","holdout","fixture","serve","root"):
        p.add_argument(k,type=Path)
    options=p.parse_args()
    with tempfile.TemporaryDirectory(dir=options.root) as place:
        test(options,Path(place))
