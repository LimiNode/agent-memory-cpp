"""Private initramfs overlay; do not install or mount anything on the host."""
import argparse
import gzip
from pathlib import Path
import subprocess


def entry(ino, name, data):
    name = name.encode() + b"\0"
    fields = (ino, 0o100755, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(name), 0)
    header = b"070701"+b"".join(b"%08x"%x for x in fields)+name
    return header + b"\0"*(-len(header)%4) + data + b"\0"*(-len(data)%4)


def slim(old):
    # Keep Alpine's initramfs metadata, busybox, loader and virtio block
    # driver. No root filesystem, desktop, network or installer is needed.
    data=gzip.decompress(old)
    keep=[]
    pos=0
    while data[pos:pos+6]==b"070701":
        head=[int(data[k:k+8],16) for k in range(pos+6,pos+110,8)]
        name=data[pos+110:pos+109+head[11]].decode()
        start=(pos+110+head[11]+3)//4*4
        end=(start+head[6]+3)//4*4
        if (head[6]==0 or name in ("bin/busybox","lib/ld-musl-x86_64.so.1","TRAILER!!!")
                or name.endswith("/virtio_blk.ko") or "/modules." in name):
            keep.append(data[pos:end])
        pos=end
        if name=="TRAILER!!!":
            return gzip.compress(b"".join(keep),mtime=0)
    raise ValueError("unexpected initramfs")


def make(args):
    script = b"""#!/bin/busybox sh
export PATH=/bin:/sbin:/usr/bin:/usr/sbin
/bin/busybox mkdir -p /usr/bin /usr/sbin
/bin/busybox --install -s
mount -t proc proc /proc
mount -t sysfs sys /sys
mount -t devtmpfs dev /dev
modprobe virtio_pci
modprobe virtio_blk
echo BEGIN-MEMORY
cat /proc/meminfo | head -15
cat /proc/cpuinfo | head -20
cat /proc/partitions
cat /proc/swaps
echo START-GUEST
if [ -x /bench ]; then /bench; else /bin/busybox true; fi
echo GUEST-EXIT-$?
poweroff -f
"""
    overlay = entry(1,"check",script)
    if args.exe:
        mode=args.plan[0]
        volumes=1 if mode in ("fp","int8") else (3 if mode=="lists" else 2)
        if (len(args.data)!=volumes or args.data[0].stat().st_size !=
                (1536000000 if mode=="fp" else 388000000) or
                (mode in ("l1","lists") and args.data[-1].stat().st_size!=96000000)):
            raise ValueError("unrounded column extent")
        overlay += entry(2,"bench",args.exe.read_bytes())
        overlay += entry(3,"queries",args.queries.read_bytes())
        overlay += entry(4,"thresholds",args.thresholds.read_bytes())
        overlay += entry(5,"plan"," ".join(args.plan).encode()+b"\n")
        for i,path in enumerate(args.data):
            with path.open("rb") as f:
                n=path.stat().st_size%4096
                f.seek(-n,2)
                overlay += entry(6+i,"tail-"+chr(97+i),f.read(n))
    overlay += entry(10,"TRAILER!!!",b"")
    old = (args.boot/"initramfs-virt").read_bytes()
    if args.slim:
        old=slim(old)
    return old + b"\0"*(-len(old)%4) + gzip.compress(overlay, mtime=0)


def run(args):
    with args.initrd.open("xb") as file:
        file.write(make(args))
    cmd = [str(args.qemu), "-L", str(args.qemu.parent/"share"), "-nodefaults",
           "-machine","pc", "-accel", "whpx", "-cpu", "host", "-smp","1",
           "-m",str(args.ram), "-display","none","-serial","stdio","-no-reboot",
           "-kernel",str(args.boot/"vmlinuz-virt"), "-initrd",str(args.initrd),
           "-append","console=ttyS0 quiet rdinit=/check panic=1"]
    for index, disk in enumerate(args.data):
        if not disk.is_file() or "," in str(disk):
            raise ValueError("expected an ordinary data file")
        cmd += ["-drive", f"file={disk},format=raw,if=none,id=d{index},readonly=on,cache={args.cache}",
                "-device", f"virtio-blk-pci,drive=d{index},serial=search{index}"]
    with args.log.open("xb") as log:
        r = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                           timeout=args.timeout)
    raw = args.log.read_bytes()
    print(raw[-1900:].decode(errors="replace"))
    if (r.returncode or b"BEGIN-MEMORY" not in raw or b"MemTotal:" not in raw or
            b"GUEST-EXIT-0" not in raw or b"not found" in raw):
        raise SystemExit("guest failed")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("boot", "qemu", "initrd", "log"):
        p.add_argument("--"+key, type=Path, required=True)
    p.add_argument("--data", nargs="*", type=Path, default=[])
    p.add_argument("--exe", type=Path)
    p.add_argument("--slim",action="store_true")
    p.add_argument("--queries", type=Path)
    p.add_argument("--thresholds", type=Path)
    p.add_argument("--cache", choices=("none","writeback"),default="none")
    p.add_argument("--plan",nargs=4)
    p.add_argument("--ram", type=int, default=256)
    p.add_argument("--timeout", type=int, default=45)
    run(p.parse_args())
