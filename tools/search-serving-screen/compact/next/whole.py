"""Run one whole-guest case with frozen columns and whole-drive PDH accounting."""
import argparse
from pathlib import Path
import tempfile

import guest
import host_disk
from host_disk import Drive
from layout_lab import record
from prepare_nf import require, sha


LOCK = {
    "step": "e7d40f3dd0061ea53bf5a99f3e453c655bd2e305d6788e4bf605a7c40ef56f70",
    "lists": "9484eaafd443062253e34743f21f09c1b61163875cb2966bc63b1bd97a0c517f",
    "boot": "8ce908a8cb28d55adcacacf8a16609fa400e07a8826f0084ae5b13b8cb91b9ab",
    "init": "e0e1b8ea4612f065cfc4c475c69e846d52039f2a08609d2205b882cb413c6ac2",
    "qemu": "c685be563d0e139596a8aa9ddb6be7236e205ab104b89a69a7798d1b319d11bc",
    "fp": "d4f67ebe91faa159eaaeb7884281ad0d0057c27cdb67c4007f260c6442636007",
    "int8": "a735106ea9295bb4c19ff92b35fb81b9d62503a1177a5e19d2dc8bdfd0958fd9",
    "adc": "0a0c825720bccef97a0fd1af5c7727671b5e0a79be09b643e0fcb558236e2b70",
    "thresholds": "ceaa7ed312525bfa81a96b9f53aa79fb7f210387eb190a752051165dbdbd37a4",
    "queries": "f75730494122701144db76c4863efc659ec0765303f2530ad9502427a3c333a1",
    "q4": "3a0e71e695f65b2d0baee9c7fc02d943e3c348c9c3643683563698476f673c35",
    "ivf": "dd11ac2313012effcec1351ffd7c135f65ac946346835a98f1a41217f84a9b90",
}
SHAPES = {"i196":("lists",196608,2048), "i393":("lists",393216,2048),
          "s8192":("step",32,8192), "s16384":("step",32,16384),
          "fp":("fp",0,8192), "int8":("int8",0,8192),
          "l512":("l1",512,8192), "l1024":("l1",1024,8192),
          "l2048":("l1",2048,8192), "ivf":("ivf",0,8192),
          "a8192":("q4",32,8192), "a16384":("q4",32,16384)}
VOLUMES = {"fp":["fp"], "int8":["int8"], "l1":["int8","adc"],
           "step":["int8","step"],
           "ivf":["int8","ivf"], "q4":["int8","q4"], "lists":["int8","ivf","lists"]}


def run(args):
    case = SHAPES[args.case]
    require(not args.pages or (args.cache=="none" and args.case in ("a8192","l512","l2048","i393")),
            "unknown page control")
    args.plan = list(map(str, (*case,args.count,"pages" if args.pages else "mapped")))
    root = args.root.resolve()
    data = root/"guest"
    args.boot = data/"boot"
    args.qemu = root/"qemu/qemu-system-x86_64.exe"
    args.exe = data/"probe12"
    args.queries = root/"german/queries.f32"
    args.thresholds = root.parent/"compact21/layers/thresholds"
    args.slim = True
    args.timeout = 2400
    args.ram = 368
    columns = dict(fp=data/"documents.f32", adc=data/"codes.u8", int8=root.parent/"compact21/de.int8",
                   step=data/"step32.bin",
                   ivf=data/"ivf0.bin", q4=data/"q432.bin", lists=root/"reps/lists.u8")
    names = VOLUMES[case[0]]
    args.data = [columns[k] for k in names]
    inputs = dict(boot=args.boot/"vmlinuz-virt", init=args.boot/"initramfs-virt",
                  qemu=args.qemu, queries=args.queries, thresholds=args.thresholds,
                  **{k:columns[k] for k in names})
    baseline = {k:sha(v) for k,v in inputs.items()}
    require(all(v==LOCK[k] for k,v in baseline.items()), "foreign VM inputs")
    require(root.drive and all(p.resolve().drive==root.drive for p in args.data)
            and root.drive in args.disk.split(), "mixed device")
    count = 8 if args.cache=="none" else 32
    group = "vm-" if args.count==count else f"pilot-{args.count}-"
    dest = root/(group + args.cache + ("-pages" if args.pages else ""))
    dest.mkdir(exist_ok=True)
    args.log = dest/(args.case+".log")
    with tempfile.TemporaryDirectory(dir=dest) as scratch:
        args.initrd = Path(scratch)/"guest.gz"
        tool = sha(args.exe)
        host = Drive(args.disk)
        try:
            before = host.sample()
            guest.run(args)
            after = host.sample()
        finally:
            host.close()
        result = dict(plan=args.plan, ram=args.ram, cache=args.cache, disk=args.disk,
                      inputs=baseline, exe=tool, log=sha(args.log), pdh=sha(Path(host_disk.__file__)),
                      initrd=sha(args.initrd), runner=sha(Path(guest.__file__)),
                      script=sha(Path(__file__)), host={k:after[k]-v for k,v in before.items()})
    require(tool==sha(args.exe) and all(sha(p)==baseline[k] for k,p in inputs.items()),
            "changed VM inputs")
    print(result["host"])
    record(dest/(args.case+".json"),result)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("root",type=Path)
    p.add_argument("case",choices=SHAPES)
    p.add_argument("cache",choices=("writeback","none"))
    p.add_argument("count",type=int,choices=range(1,257))
    p.add_argument("--disk",required=True)
    p.add_argument("--pages",action="store_true")
    run(p.parse_args())
