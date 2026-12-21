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


def parse(path, label, setup, expected, teacher):
    text = path.read_text(errors="replace")
    require("GUEST-EXIT-0" in text and "BEGIN-MEMORY" in text and "START-GUEST" in text and
            "Killed" not in text and "avx2" in text and "ERROR:" not in text, "failed guest")
    lines=[json.loads(line[5:]) for line in text.splitlines() if line.startswith("DATA ")]
    meta,*rows=lines
    count=len(rows)
    mode,width,depth=SHAPES[label]
    require(setup["log"]==sha(path) and setup["ram"]==368 and setup["ram"]*2**20<388000000 and
            meta["mode"]==mode and setup["plan"]==list(map(str,(mode,width,depth,count))) and
            set(setup["inputs"])==set(VOLUMES[mode]+["boot","init","qemu","queries","thresholds"])
            and all(LOCK[key]==value for key,value in setup["inputs"].items()),
            "unmatched environment")
    require([r["q"] for r in rows]==list(range(count)) and
            np.array_equal(expected[:count],[r["top"] for r in rows]), (label,"changed answers"))
    start=meta["loaded"]
    states=[meta["before"],start,*[r["after"] for r in rows]]
    total=start["MemTotal:"]
    require(300000<total<368*1024 and all(s["MemTotal:"]==total and not s["SwapTotal:"]
            for s in states), "guest RAM or swap")
    disks="abc"[:len(VOLUMES[mode])]
    def io(old,new):
        return {k: (new[k][1]-old[k][1])*512 for k in disks}
    data=[]
    for row in rows:
        stop=row["after"]
        reads=io(start,stop)
        require(all(v>=0 for v in reads.values()),"negative counter delta")
        data.append(dict(major=stop["maj"]-start["maj"],issued=sum(reads.values()),
                         requests=sum(stop[k][0]-start[k][0] for k in disks),
                         total_us=row["total_us"], route_us=row["route_us"], **reads))
        start=stop

    startup = io(meta["before"],meta["loaded"])
    guest = sum(s["issued"] for s in data)+sum(startup.values())
    require(count>1 and guest>0 and setup["host"]["bytes"]>=0 and
            any(t["major"] for t in data), "no guest pressure observed")
    score = intersection(expected,teacher)
    return dict(model_bytes=meta["model"], count=count, machine_mib=setup["ram"],
                available_after_load_kib=meta["loaded"]["MemAvailable:"],
                min_available_kib=min(r["MemAvailable:"] for r in states),
                load_us=meta["load_us"], model_reads=startup, first=data[0],
                rest={k:pct([s[k] for s in data[1:]]) for k in data[0]},
                host=setup["host"], guest_bytes=guest, guest_kib=total,
                observed_hits=int(score[:count].sum()),panel_hits=int(score.sum()),
                major=states[-1]["maj"]-states[0]["maj"],
                scan_direct=states[-1]["pgscan_direct"]-states[0]["pgscan_direct"],
                refault=states[-1]["workingset_refault_file"]-states[0]["workingset_refault_file"],
                log=setup["log"])


def run(root):
    _, outputs=read(root,"german","gnu")
    fp=outputs["all",0,"fp"][:,2:]
    references={m:outputs["all",0,m][:,2:] for m in ("fp","int8")}
    for w in (512,1024,2048):
        references["l"+str(w)]=outputs["l1",w,"int8"][:,2:]
    ref,_=fetch(root/"r4","gnu",[("ivf",0),("q4",32),("lists",196608),("lists",393216)],256)
    for n in (196608,393216):
        references["i"+str(n//1000)]=top(ref["lists",n,0])
    references["ivf"]=top(ref["ivf",0,0])
    for n in levels("q4"):
        references["a"+str(n)]=top(ref["q4",32,n])
    checks={}
    binary=set()
    for cache in ("writeback","none"):
        folder=root/("vm-"+cache)
        result={}
        for name in SHAPES:
            setup=json.loads((folder/(name+".json")).read_bytes())
            require(setup["cache"]==cache and setup["disk"]=="1 D:", "different backing store")
            binary.add((setup["exe"],setup["runner"],setup["script"]))
            x=parse(folder/(name+".log"),name,setup,references[name],fp)
            print(cache,name,x["count"],round(x["rest"]["total_us"]["p50"]/1000),
                  round(x["rest"]["issued"]["p50"]/1e6,2),x["host"]["bytes"],x["guest_bytes"])
            result[name]=x
        require(len(set(r["count"] for r in result.values()))==1, "uneven samples")
        checks[cache]=result
    require(len(binary)==1, "changing guest or launcher")
    return dict(binary=list(next(iter(binary))), results=checks)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("root",type=Path)
    p.add_argument("output",type=Path)
    args=p.parse_args()
    record(args.output,run(args.root))
