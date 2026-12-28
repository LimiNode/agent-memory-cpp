"""Cross-check isolated loads, full ordered prefixes and teacher retention."""
import argparse
import json
from pathlib import Path
import numpy as np
from prepare_nf import sha, require
from r4_matched_de import pinned


def analyze(root, source, tag):
    pools = pinned(source)
    base = {}
    teacher = pools["teachers"]
    old = pools["ids_8192"]
    first = pools["offsets_8192"]
    rows = []
    for path in sorted(root.glob(tag+"-*.json")):
        r = json.loads(path.read_bytes())
        mode, k = r["mode"], r["width"]
        before = r["before"]
        mem = r["loaded"]
        calls = r.get("calls", [])
        stats = dict(mode=mode, width=k, reader_bytes=mem["process_read"],
                     initial=before, loaded=mem["private"], delta=mem["private"]-before,
                     first_private=r.get("first_memory",mem)["private"], load_us=r["load_us"],
                     model_bytes=sum(sum(v for key, v in h.items() if key.endswith("_bytes"))
                                     for h in [*r["heads"],r["ivf"]])+r["unique_bytes"]+r["directory_bytes"],
                     path=path.name, digest=sha(path))
        if calls:
            ids = np.array([x["ids"] for x in calls])
            require(ids.shape == (152,5000) and np.min(ids)>=0 and np.max(ids)<1000000 and
                    (np.diff(np.sort(ids, axis=1),axis=1)>0).all(), "bad top")
            hits = (ids[:, :, None] == teacher[:, None, :]).any(axis=1).sum(axis=1)
            us = [x["us"] for x in calls]
            stats.update(first_us=us[0], cost=np.percentile(us[1:],[50,95,99]).tolist(),
                         kept=int(hits.sum()), p05=float(np.percentile(hits,5)))
            base[mode,k] = ids
        rows.append(stats)
    require(all(np.array_equal(ids, old[i:i+5000]) for ids,i in zip(base["ff",32],first[:-1],strict=True)),
            "changed FF32")
    for row in rows:
        mode,k=row["mode"],row["width"]
        if mode not in ("ivf","idle","bank"):
            ref = base["ff",k]
            test = base[mode,k]
            same = (test==ref).all(axis=1)
            row.update(identical=int(same.sum()), overlap=int(sum(len(set(a)&set(b)) for a,b in zip(test,ref))))
            require(mode=="half" or same.all(), "changed INT8 prefix")
    return rows


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("root",type=Path)
    ap.add_argument("source",type=Path)
    ap.add_argument("tag")
    ap.add_argument("out",type=Path)
    cfg = ap.parse_args()
    result=analyze(cfg.root,cfg.source,cfg.tag)
    for r in result:
        print(r["mode"], r["width"], r["loaded"], r.get("identical"), r.get("kept"),
              np.round(np.array(r.get("cost", []))/1e3,2))
    with cfg.out.open("x") as f:
        json.dump(result,f,indent=2)
