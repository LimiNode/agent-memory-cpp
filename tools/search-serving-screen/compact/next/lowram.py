"""Post hoc whole-guest case where even the 96 MB THQ column exceeds guest RAM."""
import argparse
import hashlib
import json
from pathlib import Path
import tempfile

import guest
import host_disk
from banks import fetch,top
from host_disk import Drive
from layout_lab import record
from metrics import read
from prepare_nf import require,sha
from vm_audit import parse,check_plan
from whole import LOCK,SHAPES,VOLUMES

CASES=("int8","l2048","i393")
RAM=120
COUNT=8


def objects(root):
    data=root/"guest"
    return dict(boot=data/"boot/vmlinuz-virt",init=data/"boot/initramfs-virt",
                qemu=root/"qemu/qemu-system-x86_64.exe",queries=root/"german/queries.f32",
                thresholds=root.parent/"compact21/layers/thresholds",
                int8=root.parent/"compact21/de.int8",adc=data/"codes.u8",
                lists=root/"reps/lists.u8",ivf=data/"ivf0.bin")


def run(root):
    require(root.drive.upper()=="D:" and (root/"vm.json").is_file(),"complete primary controls on D")
    assets=objects(root)
    protocol=dict(ram=RAM,count=COUNT,cases=list(CASES),cache=["writeback","none"],
                  binary=sha(root/"guest/probe12"),source=sha(Path(__file__)),
                  scope="Post hoc sensitivity; THQ bytes exceed measured MemTotal; not a new held-out panel.")
    target=root/"lowram120-protocol.json"
    if target.exists():
        require(json.loads(target.read_bytes())==protocol,"protocol changed")
    else:
        record(target,protocol)
    for cache in ("writeback","none"):
        for name in CASES:
            mode,width,depth=SHAPES[name]
            folder=root/("lowram120-"+cache)
            folder.mkdir(exist_ok=True)
            out=folder/(name+".json")
            log=folder/(name+".log")
            require(not out.exists() and not log.exists(),"do not overwrite or silently retry")
            names=VOLUMES[mode]
            selected={k:assets[k] for k in ("boot","init","qemu","queries","thresholds",*names)}
            identity={k:sha(p) for k,p in selected.items()}
            require(identity=={k:LOCK[k] for k in selected} and
                    all(assets[k].resolve().drive.upper()=="D:" for k in names),"foreign volume")
            args=argparse.Namespace(plan=list(map(str,(mode,width,depth,COUNT,"mapped"))),
                boot=assets["boot"].parent,qemu=assets["qemu"],exe=root/"guest/probe12",
                queries=assets["queries"],thresholds=assets["thresholds"],slim=True,
                timeout=2400,ram=RAM,data=[assets[k] for k in names],cache=cache,log=log)
            print("120 MiB",cache,name,flush=True)
            with tempfile.TemporaryDirectory(dir=folder) as temp:
                args.initrd=Path(temp)/"guest.gz"
                image=hashlib.sha256(guest.make(args)).hexdigest()
                pdh=Drive("1 D:")
                try:
                    before=pdh.sample()
                    # guest.run deterministically rebuilds the same image;
                    # image preparation is outside its measured query interval.
                    guest.run(args)
                    after=pdh.sample()
                finally:
                    pdh.close()
                require(sha(args.initrd)==image,"different guest image")
                info=dict(plan=args.plan,ram=RAM,cache=cache,disk="1 D:",inputs=identity,
                    exe=protocol["binary"],log=sha(log),initrd=image,
                    pdh=sha(Path(host_disk.__file__)),runner=sha(Path(guest.__file__)),
                    script=sha(Path(__file__)),host={k:after[k]-v for k,v in before.items()})
            require(all(sha(p)==identity[k] for k,p in selected.items()) and
                    sha(args.exe)==protocol["binary"],"mutated input")
            record(out,info)


def audit(root):
    proto=json.loads((root/"lowram120-protocol.json").read_bytes())
    primary=json.loads((root/"vm.json").read_bytes())
    require(proto["ram"]==RAM and proto["count"]==COUNT and proto["cases"]==list(CASES)
            and proto["binary"]==primary["binary"][0] and
            proto["source"]==sha(Path(__file__)),"different low-RAM protocol")
    _,rank=read(root,"german","gnu")
    fp=rank["all",0,"fp"][:,2:]
    truth={"int8":rank["all",0,"int8"][:,2:],"l2048":rank["l1",2048,"int8"][:,2:]}
    data,_=fetch(root/"r4","gnu",[("lists",393216)],256)
    truth["i393"]=top(data["lists",393216,0])
    resident,_=fetch(root/"resident0","gnu",[("int8",0),("l1",2048),("lists",393216)],64)
    keys={"int8":("int8",0,0),"l2048":("l1",2048,0),"i393":("lists",393216,0)}
    result={}
    images={}
    for cache in ("writeback","none"):
        result[cache]={}
        for name in CASES:
            folder=root/("lowram120-"+cache)
            setup=json.loads((folder/(name+".json")).read_bytes())
            check_plan(setup,name,cache,"mapped",COUNT)
            require(len(setup["initrd"])==64 and
                    (name not in images or images[name]==setup["initrd"]),"different cache-policy image")
            images[name]=setup["initrd"]
            require(setup["exe"]==proto["binary"] and setup["script"]==proto["source"] and
                    setup["runner"]==sha(Path(guest.__file__)) and
                    setup["pdh"]==sha(Path(host_disk.__file__)) and setup["disk"]=="1 D:",
                    "different low-RAM runner")
            pools=[q["set"] for q in resident[keys[name]][1]]
            v=parse(folder/(name+".log"),name,setup,truth[name],fp,pools,"mapped",ram=RAM)
            require(v["count"]==COUNT and v["guest_kib"]*1024<96000000,
                    "THQ still fits: do not claim the intended pressure")
            result[cache][name]=v
            print("lowram",cache,name,round(v["rest"]["total_us"]["p50"]/1000),
                  v["host"]["bytes"],v["guest_kib"],flush=True)
    return dict(protocol=sha(root/"lowram120-protocol.json"),results=result)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("action",choices=("run","audit"))
    p.add_argument("root",type=lambda s:Path(s).resolve())
    p.add_argument("--out",type=Path)
    args=p.parse_args()
    if args.action=="run":
        run(args.root)
    else:
        require(args.out is not None,"use a new receipt path")
        record(args.out,audit(args.root))
