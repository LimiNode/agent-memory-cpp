"""Generate one throw-away input at a time; no database or existing target."""
import argparse
import json
from pathlib import Path
import shutil
import numpy as np
from binding import LOCKS
from layout_lab import fingerprint
from prepare_nf import require,sha
from r4_screen_layers import dump


def make(root,name):
    cfg = json.loads((root / "german.json").read_bytes())
    original = json.loads((root / "german-provenance.json").read_bytes())["frozen"]
    require(fingerprint(original)==LOCKS["de"], "unbound data")
    key = "fp" if name=="fp" else "adc"
    path = Path(cfg[key])
    expected = original["payload"][key]
    require(sha(path)==expected,"different input")
    require(shutil.disk_usage(root).free > path.stat().st_size+(224<<20), "insufficient space")
    if name=="lists":
        permutation = Path(cfg["ivf"]["order"])
        require(sha(permutation)==original["ivf"]["order"], "different order")
        ids = np.fromfile(permutation,"<u4")
        require(np.array_equal(np.sort(ids),np.arange(1000000)), "not a permutation")
        codes = np.memmap(path,"u1","r").reshape(1000000,96)
        dest = root/"reps/lists.u8"
        dump(dest,codes[ids])
        require(np.array_equal(np.fromfile(dest,"u1").reshape(-1,96)[np.argsort(ids)],codes),
                "not invertible")
    else:
        dest = root/"guest"/("documents.f32" if name=="fp" else "codes.u8")
        with path.open("rb") as src, dest.open("xb") as out:
            shutil.copyfileobj(src,out,1<<20)
        require(sha(dest)==expected,"bad test copy")
    print(dest,sha(dest))


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("root",type=Path)
    p.add_argument("name",choices=("lists","adc","fp"))
    args=p.parse_args()
    make(args.root,args.name)
