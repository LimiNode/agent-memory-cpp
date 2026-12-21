"""Audit held-out FF banks and matched resident queries; shape is explicit."""
import argparse
import json
from pathlib import Path
import subprocess

import numpy as np

from binding import check, LOCKS
from layout_lab import fingerprint,record
from metrics import intersection, measures, read
from prepare_nf import require, sha

CUTS=(1,2,4,8,16,32)
QUALITY=[("ivf",0),("coarse",0)] + [(method,w) for method in ("native","serial") for w in (16,32)]
QUALITY += [(kind,w) for kind in ("q4","q8","reuse") for w in CUTS]
QUALITY += [("memo",32), ("memo4",32)]
ORDERED = [("order",32),("order4",32),("step",32),("step8",32)]
STEP = "9a1a56ecf12d553bd99fcbac2f6694633ee2a9107f2a874b57291bca012bbba6"
QUESTIONS = "f75730494122701144db76c4863efc659ec0765303f2530ad9502427a3c333a1"
ASSETS = {"step.f32":STEP, "u32.ids":"cf130008eea203a32c80e562546b491e73fd13e1287aa337d70480872941ebaf",
          "u32.codes":"d97d592cb912e1bd9505817e0906c950095ad53eccf8455614cc3c3f4d6efd49",
          "lists.u8":"9484eaafd443062253e34743f21f09c1b61163875cb2966bc63b1bd97a0c517f"}
QUALITY += ORDERED
LISTS = [("lists",n) for n in (65536,196608,393216,1000000)]
PAIRS = [("fp",0),("int8",0),("l1",512),("l1",1024),("l1",2048),
         ("ivf",0), *LISTS, ("coarse",0), ("native",16),("native",32),
         ("serial",16),("serial",32),("reuse",16),("reuse",32),("memo",32),
         ("q8",32),("q4",16),("q4",32),("memo4",32),*ORDERED]
SUBSET = [("ivf",0),("coarse",0), ("reuse",32), ("memo",32), ("q4",32), ("memo4",32),
          ("q8",32), ("native",16), ("native",32), ("serial",16), ("serial",32),*ORDERED]
COUNT=64
NAMES = ("gnu", "ms")
BASE = ("fp","int8","l1","lists","ivf")


def fname(path,arch,kind,width):
    return path / f"{arch}-{kind}{width}.json"


def levels(kind):
    return (0,) if kind in BASE else (8192,16384)


def key(kind,width,depth):
    return f"{kind}.{width}.{depth}"


def run(args):
    cfg = json.loads((args.root / "german.json").read_bytes())
    # German topics differ deliberately, while all bound payloads are frozen.
    de = json.loads((args.root.parent / "compact21/de.json").read_bytes())
    require(dict(de, queries=cfg["queries"], q=256)==cfg,"different serving assets")
    locks = check(de, "de", LOCKS)
    reps = args.root / "reps"
    def assets():
        require(cfg==json.loads((args.root/"german.json").read_bytes()) and
                sha(Path(cfg["queries"]))==QUESTIONS and
                all(sha(reps/k)==v for k,v in ASSETS.items()),"changed inputs")
    assets()
    exe = {"gnu":args.root / "n-gnu/narrow.exe", "ms":args.root / "n-ms/Release/narrow.exe"}
    binary = {k:sha(v) for k,v in exe.items()}
    for turn in (0,1):
        output = args.root / ("resident"+str(turn))
        output.mkdir()
        for idx,(mode,width) in enumerate(PAIRS if not turn else reversed(PAIRS)):
            for arch in NAMES if not (idx+turn)%2 else reversed(NAMES):
                dest = fname(output,arch,mode,width)
                print(turn,arch,mode,width,flush=True)
                subprocess.run([exe[arch],args.root/"german.json",reps,mode,str(width),str(COUNT),dest],
                               check=True, timeout=600)
                require(binary[arch]==sha(exe[arch]),"changed runner")
        assets()
        record(output/"binding.json",dict(turn=turn, binary=binary, inputs=locks, assets=ASSETS,
               queries=QUESTIONS,
               results={p.name:sha(p) for p in output.glob("*.json")}))
    check(de,"de",LOCKS)


def fetch(src, arch, methods, expected):
    batches, hashes = {}, {}
    for kind,width in methods:
        f=fname(src,arch,kind,width)
        t=json.loads(f.read_bytes())
        hashes[f.name]=sha(f)
        want=[(i,a) for i in range(expected) for a in levels(kind)]
        require(t["method"]==kind and t["width"]==width and
                [(v["q"],v["depth"]) for v in t["calls"]]==want and
                all(len(v["top"])==len(set(v["top"]))==10 and min(v["top"])>=0 and
                    max(v["top"])<1000000 and v["total_us"]>v["route_us"]>=0 for v in t["calls"]),
                (f.name,"invalid workload"))
        for a in levels(kind):
            calls = [v for v in t["calls"] if v["depth"]==a]
            batches[kind,width,a] = (t,calls)
    return batches,hashes


def top(batch):
    return np.array([s["top"] for s in batch[1]])


def delta(left, right, field):
    return sum(a[field]!=b[field] for a,b in zip(left[1],right[1],strict=True))


def same(left, right, field="pool_check"):
    require(not delta(left,right,"top") and not delta(left,right,field),"equivalence failure")


def address_equivalence(src,a):
    for mode,original in (("order","memo"),("order4","memo4")):
        lhs,rhs=src[original,32,a],src[mode,32,a]
        same(lhs,rhs,"set")
        require(all(not delta(lhs,rhs,k) for k in ("fine","evaluated","probes","visits","memo_bytes"))
                and lhs[0]["bytes"]==rhs[0]["bytes"],"changed work or footprint")
    for mode in ("step","step8"):
        lhs,rhs=src["order",32,a],src[mode,32,a]
        require(all(not delta(lhs,rhs,k) for k in ("fine","evaluated","memo_bytes"))
                and lhs[0]["bytes"]+4000000==rhs[0]["bytes"],"changed scaled access")
    same(src["native",32,a],src["step",32,a])
    same(src["q8",32,a],src["step8",32,a])


def audit_quality(root):
    _, held = read(root, "german", "gnu")
    fp = held["all",0,"fp"][:,2:]
    ints = held["all",0,"int8"][:,2:]
    topics = json.loads((root/"german/selection.json").read_bytes())["ids"]
    q, hashes=fetch(root/"r4","gnu",QUALITY+LISTS,len(fp))
    cross, other=fetch(root/"r4","ms",SUBSET+LISTS,len(fp))
    hashes.update(other)
    step=json.loads((root/"reps/step.json").read_bytes())
    proof=json.loads((root/"reps/restored.json").read_bytes())
    require(fingerprint(proof["source"])==LOCKS["de"] and
            all(h==ASSETS[k] for k,h in proof["hashes"].items()) and
            step["step"]==STEP and step["bytes"]==4000000 and step["rows"]==991442
            and step["coordinates"]==991442*384 and step["changed_coordinates"]==0 and
            step["inputs"]==dict(proof["hashes"],int8=proof["source"]["payload"]["int8"]),
            "wrong scale provenance")
    for arch,src in (("gnu",q),("ms",cross)):
        frozen,extra=fetch(root/"scale-reference",arch,[("native",32)],len(fp))
        hashes.update({"scale-reference/"+name:h for name,h in extra.items()})
        for a in levels("native"):
            same(src["native",32,a],frozen["native",32,a])
            same(src["step",32,a],frozen["native",32,a],"set")
    checks={}
    for k,batch in cross.items():
        field="set" if k[0]=="lists" or (k[0],k[1]) in ORDERED else "pool_check"
        checks[key(*k)]=dict(changed_pools=delta(q[k],batch,field),
                             changed_answers=delta(q[k],batch,"top"))
    # Compare both builds to the resident direct controls, not each other alone.
    for src in (q,cross):
        require(np.array_equal(top(src["lists",1000000,0]), held["l1",2048,"int8"][:,2:]),
                "full IVF walk differs from unindexed scan")
        for a in levels("native"):
            address_equivalence(src,a)
            for w in (16,32):
                same(src["native",w,a],src["serial",w,a])
            for old,new in (("reuse","memo"),("q4","memo4")):
                same(src[old,32,a],src[new,32,a])
    stats = {}
    for (mode,w,a), batch in q.items():
        t,calls=batch
        ans=top(batch)
        m=measures(ans,fp,None,topics)
        m.update(mode=mode,width=w,depth=a,active=t["bytes"],unique=t["unique"],postings=t["postings"],
                 int8_hits=int(intersection(ans,ints).sum()),int8_order=int((ans==ints).all(axis=1).sum()))
        if a:
            native=q["native",16 if w==16 else 32,a]
            m.update(native_width=native[0]["width"],changed_sum=delta(batch,native,"pool_check"),
                     changed_answers=delta(batch,native,"top"),fine=sum(v["fine"] for v in calls))
        if mode in ("memo","memo4") or (mode,w) in ORDERED:
            m.update(evaluations=sum(v["evaluated"] for v in calls),memo_bytes=calls[0]["memo_bytes"])
        stats[key(mode,w,a)]=m
    return dict(hashes=hashes,results=stats,ms=checks,step=step)


def pct(seq):
    return dict(zip(("p50","p95","p99"), map(float,np.percentile(seq,[50,95,99])),strict=True))


def audit_times(root):
    _, held=read(root,"german","gnu")
    fp=held["all",0,"fp"][:COUNT,2:]
    result={}
    saved={}
    for turn in (0,1):
        timings={}
        folder=root/("resident"+str(turn))
        stamp=json.loads((folder/"binding.json").read_bytes())
        if not turn:
            binaries=stamp["binary"]
        require(stamp["turn"]==turn and stamp["assets"]==ASSETS and stamp["queries"]==QUESTIONS and
                fingerprint(stamp["inputs"])==LOCKS["de"] and
                stamp["binary"]==binaries and set(binaries)==set(NAMES) and
                len(set(binaries.values()))==2 and len(stamp["results"])==len(NAMES)*len(PAIRS),
                "changed resident workload")
        for arch in NAMES:
            data,hashes=fetch(folder,arch,PAIRS,COUNT)
            for a in levels("order"):
                address_equivalence(data,a)
                same(data["step",32,a],data["native",32,a],"set")
                same(data["step8",32,a],data["q8",32,a],"set")
            require(all(h==stamp["results"][k] for k,h in hashes.items()),"changed receipt")
            for mode,w,a in data:
                if mode=="serial":
                    same(data["native",w,a],data[mode,w,a],"set")
                if mode in ("memo","memo4"):
                    same(data["reuse" if mode=="memo" else "q4",w,a],data[mode,w,a],"set")
                info, calls=data[mode,w,a]
                name=key(mode,w,a)
                ordered=top((info,calls))
                if mode in ("fp","l1","int8"):
                    expected=held["l1",w,"int8"] if mode=="l1" else held["all",0,mode]
                    require(np.array_equal(ordered,expected[:COUNT,2:]), "wrong scan control")
                else:
                    ref=json.loads(fname(root/"r4","gnu",mode,w).read_bytes())
                    prior=[r for r in ref["calls"] if r["depth"]==a][:COUNT]
                    require([r["top"] for r in prior]==ordered.tolist(),"changed outputs")
                sig=[(v["set"],v["top"]) for v in calls]
                if name in saved:
                    require(saved[name]==sig, (arch,name,"changed pools"))
                saved[name]=sig
                shape=dict(route=pct([v["route_us"] for v in calls[1:]]),
                           total=pct([v["total_us"] for v in calls[1:]]),
                           first_us=calls[0]["total_us"], model_bytes=info["bytes"],
                           active_columns=info["columns_bytes"],columns_us=info["columns_us"],
                           memo_bytes=calls[0].get("memo_bytes",0),
                           load_or_convert_us=info["load_or_convert_us"],
                           hits=int(intersection(ordered,fp).sum()))
                timings.setdefault(name,{})[arch]=shape
        result[str(turn)]=timings
    return result


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("action",choices=("run","quality","times"))
    p.add_argument("root",type=Path)
    opt=p.parse_args()
    if opt.action=="run":
        run(opt)
    else:
        output = (audit_quality if opt.action=="quality" else audit_times)(opt.root)
        name="bank-quality-v3.json" if opt.action=="quality" else "bank-times.json"
        record(opt.root/name,output)
