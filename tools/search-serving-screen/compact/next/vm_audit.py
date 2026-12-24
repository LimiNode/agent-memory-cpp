"""Audit whole-guest memory and raw I/O. Not a claim of per-process disk traffic."""
import argparse
import json
from pathlib import Path

import numpy as np

from banks import fetch, levels, pct, top
from layout_lab import record
from metrics import intersection, read
from prepare_nf import require,sha
from whole import LOCK, SHAPES, VOLUMES


def parse(path, label, setup, expected, teacher, pools, reader, ram=368):
    text = path.read_text(errors="replace")
    require("GUEST-EXIT-0" in text and "BEGIN-MEMORY" in text and "START-GUEST" in text and
            "Killed" not in text and "avx2" in text and "ERROR:" not in text, "failed guest")
    lines=[json.loads(line[5:]) for line in text.splitlines() if line.startswith("DATA ")]
    meta,*rows=lines
    count=len(rows)
    mode,width,depth=SHAPES[label]
    require(ram in (120,128,368) and setup["log"]==sha(path) and
            setup["ram"]==ram and setup["ram"]*2**20<388000000 and
            meta["mode"]==mode and meta["reader"]==reader and
            setup["plan"]==list(map(str,(mode,width,depth,count,reader))) and
            set(setup["inputs"])==set(VOLUMES[mode]+["boot","init","qemu","queries","thresholds"])
            and all(LOCK[key]==value for key,value in setup["inputs"].items()),
            "unmatched environment")
    require([r["q"] for r in rows]==list(range(count)) and
            all(np.isfinite(r["total_us"]) and 0<=r["route_us"]<r["total_us"] and
                (r["route_us"]==0)==(mode in ("fp","int8")) for r in rows) and
            [r["set"] for r in rows]==pools[:count] and
            np.array_equal(expected[:count],[r["top"] for r in rows]), (label,"changed pool or answers"))
    start=meta["loaded"]
    states=[meta["before"],start,*[r["after"] for r in rows]]
    total=start["MemTotal:"]
    minimum=300000 if ram==368 else 60000
    require(minimum<total<ram*1024 and all(s["MemTotal:"]==total and not s["SwapTotal:"]
            for s in states), "guest RAM or swap")
    disks="abc"[:len(VOLUMES[mode])]
    def io(old,new):
        return {k: (new[k][1]-old[k][1])*512 for k in disks}
    data=[]
    for row in rows:
        stop=row["after"]
        reads=io(start,stop)
        require(all(v>=0 for v in reads.values()),"negative counter delta")
        pages=row["pages"]
        require((reader=="mapped" and pages==0) or
                (reader=="pages" and pages>0 and pages*4096==reads["a"]), "wrong page traffic")
        data.append(dict(major=stop["maj"]-start["maj"],issued=sum(reads.values()),pages=pages,
                         final_requests=stop["a"][0]-start["a"][0],
                         requests=sum(stop[k][0]-start[k][0] for k in disks),
                         total_us=row["total_us"], route_us=row["route_us"], **reads))
        start=stop

    startup = io(meta["before"],meta["loaded"])
    guest = sum(s["issued"] for s in data)+sum(startup.values())
    require(count>1 and guest>0 and set(setup["host"])=={"bytes","reads","writes"}
            and min(setup["host"].values())>=0, "missing counters")
    if reader=="mapped":
        require(any(t["major"] for t in data), "no mapped guest faults observed")
    else:
        # Direct reads of selected pages generate no mapped faults there.
        require(all(t["pages"]>0 for t in data), "no direct final reads observed")
    score = intersection(expected,teacher)
    # Capacity, guest page faults, observed reclaim and host media traffic
    # are separate facts. Small random subsets can fit despite oversized data.
    final_size=1536000000 if mode=="fp" else 388000000
    require(final_size>total*1024 and all(s["peak_kib"]<=total for s in states), "capacity")
    return dict(model_bytes=meta["model"], count=count, machine_mib=setup["ram"],reader=reader,
                final_bytes=final_size, host_over_guest=setup["host"]["bytes"]/guest,
                peak_process_kib=max(s["peak_kib"] for s in states),
                final_guest_bytes=sum(r["a"] for r in data),
                query_reads=sum(r["requests"] for r in data),
                available_after_load_kib=meta["loaded"]["MemAvailable:"],
                min_available_kib=min(r["MemAvailable:"] for r in states),
                load_us=meta["load_us"], model_reads=startup, first=data[0],
                first_eight=data[:8],
                rest={k:pct([s[k] for s in data[1:]]) for k in data[0]},
                host=setup["host"], guest_bytes=guest, guest_kib=total,
                observed_hits=int(score[:count].sum()),panel_hits=int(score.sum()),
                major=states[-1]["maj"]-states[0]["maj"],
                scan_direct=states[-1]["pgscan_direct"]-states[0]["pgscan_direct"],
                refault=states[-1]["workingset_refault_file"]-states[0]["workingset_refault_file"],
                log=setup["log"])


def check_plan(setup,name,cache,reader,count):
    require(setup["cache"]==cache and setup["disk"] and
            setup["plan"]==list(map(str,(*SHAPES[name],count,reader))), "different workload")


def run(root, allow_missing=False):
    _, outputs=read(root,"german","gnu")
    fp=outputs["all",0,"fp"][:,2:]
    references={m:outputs["all",0,m][:,2:] for m in ("fp","int8")}
    for w in (512,1024,2048):
        references["l"+str(w)]=outputs["l1",w,"int8"][:,2:]
    ref,_=fetch(root/"r4","gnu",[("ivf",0),("q4",32),("step",32),("lists",196608),("lists",393216)],256)
    for n in (196608,393216):
        references["i"+str(n//1000)]=top(ref["lists",n,0])
    references["ivf"]=top(ref["ivf",0,0])
    for n in levels("q4"):
        references["a"+str(n)]=top(ref["q4",32,n])
        references["s"+str(n)]=top(ref["step",32,n])
    links={"fp":("fp",0,0), "int8":("int8",0,0), "ivf":("ivf",0,0),
           "i196":("lists",196608,0), "i393":("lists",393216,0)}
    links.update({"a"+str(a):("q4",32,a) for a in levels("q4")})
    links.update({"s"+str(a):("step",32,a) for a in levels("step")})
    links.update({"l"+str(w):("l1",w,0) for w in (512,1024,2048)})
    resident,_=fetch(root/"resident0","gnu",[("fp",0),("int8",0),("ivf",0),("q4",32),
                     ("step",32),
                     ("l1",512),("l1",1024),("l1",2048),("lists",196608),("lists",393216)],64)
    pools={k:[q["set"] for q in resident[v][1]] for k,v in links.items()}
    checks={}
    binary=set()
    missing=[]
    for policy in ("writeback","none","none-pages"):
        cache=policy.split("-")[0]
        reader="pages" if policy=="none-pages" else "mapped"
        folder=root/("vm-"+policy)
        result={}
        for name in (("l512","l2048","a8192","i393") if reader=="pages" else SHAPES):
            receipt=folder/(name+".json")
            if allow_missing and not receipt.exists():
                missing.append([policy,name])
                continue
            setup=json.loads(receipt.read_bytes())
            check_plan(setup,name,cache,reader,32 if cache=="writeback" else 8)
            binary.add((setup["exe"],setup["runner"],setup["script"],setup["pdh"],setup["disk"]))
            x=parse(folder/(name+".log"),name,setup,references[name],fp,pools[name],reader)
            print(policy,name,x["count"],round(x["rest"]["total_us"]["p50"]/1000),
                  round(x["rest"]["issued"]["p50"]/1e6,2),x["host"]["bytes"],x["guest_bytes"])
            result[name]=x
        require(not result or len(set(r["count"] for r in result.values()))==1, "uneven samples")
        checks[policy]=result
    require(len(binary)==1, "changing guest or launcher")
    _, launch, script, pdh, _ = next(iter(binary))
    require((launch,script,pdh)==tuple(sha(Path(__file__).with_name(k))
            for k in ("guest.py","whole.py","host_disk.py")), "different launcher sources")
    if allow_missing:
        return dict(binary=list(next(iter(binary))), results=checks, missing=missing)
    return dict(binary=list(next(iter(binary))), results=checks)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("root",type=Path)
    p.add_argument("output",type=Path)
    p.add_argument("--partial",action="store_true",help="audit only present cases and list omissions")
    args=p.parse_args()
    record(args.output,run(args.root,args.partial))
