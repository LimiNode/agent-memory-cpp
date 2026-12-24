"""Run one baseline #854 binary on three emulated x86-64 CPU feature sets."""
import argparse
import gzip
from pathlib import Path
import subprocess
import tempfile
from types import SimpleNamespace

import guest
from layout_lab import record
from prepare_nf import require, sha
from whole import LOCK


CASES = {"Nehalem": (False,False), "SandyBridge": (True,False), "Haswell": (True,True)}


def verify(log, cpu):
    text = log.read_text(encoding="utf-8",errors="replace")
    flags = next(line for line in text.splitlines() if line.startswith("flags")).split()
    features = ("avx" in flags, "avx2" in flags)
    path = "AVX2" if features[1] else "scalar"
    require(features==CASES[cpu] and "GUEST-EXIT-0" in text and "not found" not in text
            and text.count("wide dispatch:")==1 and "wide dispatch: "+path in text
            and "invalid opcode" not in text and "Killed" not in text,"unexpected ISA path")
    return dict(cpu=cpu, avx=features[0], avx2=features[1], dispatch=path, log=sha(log))


def run(root,output):
    data = root/"guest"
    boot = data/"boot"
    tools = dict(qemu=root/"qemu/qemu-system-x86_64.exe",
                 boot=boot/"vmlinuz-virt",init=boot/"initramfs-virt")
    require(all(sha(p)==LOCK[k] for k,p in tools.items()),"changed boot media")
    qemu = tools["qemu"]
    binary = data/"test854"
    digest = sha(binary)
    image = guest.make(SimpleNamespace(exe=None,boot=boot,slim=True))
    extra = guest.entry(15,"bench",binary.read_bytes())+guest.entry(16,"TRAILER!!!",b"")
    payload = image+b"\0"*(-len(image)%4)+gzip.compress(extra,mtime=0)
    output.mkdir()
    with tempfile.TemporaryDirectory(dir=output) as temp:
        path = Path(temp)/"init.gz"
        path.write_bytes(payload)
        reports = []
        for cpu in CASES:
            dest = output/(cpu+".log")
            cmd = [qemu,"-L",qemu.parent/"share","-nodefaults","-machine","pc",
                   "-accel","tcg","-cpu",cpu,"-smp","1","-m","256","-display","none",
                   "-serial","stdio","-no-reboot","-kernel",tools["boot"],"-initrd",path,
                   "-append","console=ttyS0 quiet rdinit=/check panic=1"]
            with dest.open("xb") as f:
                subprocess.run(cmd,stdout=f,stderr=subprocess.STDOUT,stdin=subprocess.DEVNULL,
                               check=True,timeout=120)
            reports.append(verify(dest,cpu))
            print(reports[-1],flush=True)
        require(sha(binary)==digest,"binary changed")
        record(output/"dispatch.json",dict(exe=digest,image=sha(path),reports=reports,
               inputs={k:sha(p) for k,p in tools.items()},launcher=sha(Path(__file__))))


if __name__=="__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("root",type=Path)
    p.add_argument("output",type=Path)
    args = p.parse_args()
    run(args.root.resolve(),args.output.resolve())
