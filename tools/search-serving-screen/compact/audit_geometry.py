"""Reproduce the DE threshold fit and separate code layout from distance."""
import argparse
import json
from pathlib import Path
import numpy as np
from analyze import write
from layout_lab import record
from prepare_nf import require, sha


def thresholds(path, count, out):
    source = np.fromfile(path, "<f4", count=count*384).reshape(count, 384)
    require((count == 100000 and sha(path) == "d4f67ebe91faa159eaaeb7884281ad0d0057c27cdb67c4007f260c6442636007")
            or (count == 25000 and sha(path) == "1f581860cff679989f0661fb27623c650bc130e8ed4593b0abe08e5474c00b80".lower()),
            "unexpected sample")
    if count == 100000:
        from hashlib import sha256
        historical = np.ascontiguousarray(np.quantile(source, [.25, .5, .75], axis=0).T, "<f4")
        require(sha256(historical).hexdigest() ==
                "ceaa7ed312525bfa81a96b9f53aa79fb7f210387eb190a752051165dbdbd37a4", "threshold lineage")
    with out.open("xb") as f:
        np.quantile(source, [1/3, 2/3], axis=0).T.astype("<f4").tofile(f)

def audit(root, tags, out):
    out.mkdir(exist_ok=False)
    times, inputs = [], {}
    for name in ("de", "sci", "nf"):
        ref = np.load(root/("audit-"+name)/"gnu.npz")
        teacher = ref["all_0_fp"][:, 5:15].astype(int)
        old = {}
        for tag in tags:
            file = root/(tag+"-"+name+".json")
            inputs[file.name] = sha(file)
            for level, output in json.loads(file.read_bytes()).items():
                stats = output["queries"]
                require(len(stats) == len(teacher), "wrong query set")
                for mode in ("hamming", "adc"):
                    ids = np.asarray([q[mode]["ids"] for q in stats])
                    require(ids.shape == (len(teacher), 128) and np.min(ids)>=0 and
                            np.max(ids)<ref["all_0_fp"][0,2] and
                            np.all(np.diff(np.sort(ids, axis=1),axis=1)>0), "filter shape")
                    hits = (ids[:, :, None] == teacher[:, None, :]).any(axis=1).sum(axis=1)
                    if mode == "adc" and level == "4":
                        require(np.array_equal(ids[:, :10], ref["scan_128_adc"][:,5:15]) and
                                np.array_equal(hits, ref["scan_128_adc"][:,1]), "changed ADC")
                    key = level+mode
                    if level == "4" and key in old:
                        require(np.array_equal(ids, old[key]), "fixed THQ4 drift")
                    old[key] = ids
                    us = [q[mode]["us"] for q in stats]
                    times.append(dict(dataset=name, run=tag, levels=int(level), mode=mode,
                                 bytes=output["thermometer_width" if mode == "hamming" else "ordinal_width"],
                                 kernel=output["kernel"] if mode == "hamming" else "interval-4sum",
                                 queries=len(stats), hits=int(hits.sum()), p05=np.percentile(hits, 5),
                                 worst=int(hits.min()), first=us[0], invalid_xor=sum(q["invalid_xor"] for q in stats),
                                 p50=np.median(us[1:]), p95=np.percentile(us[1:], 95),
                                 p99=np.percentile(us[1:], 99)))
                    print(name, tag, level, mode, hits.sum(), times[-1]["invalid_xor"])
    write(out/"scores.csv", times)
    record(out/"inputs.json", inputs)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("source", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--fit", type=int, choices=(25000, 100000))
    p.add_argument("--tags", nargs="+", default=["thermo1", "thermo2"])
    args = p.parse_args()
    if args.fit:
        thresholds(args.source, args.fit, args.out)
    else:
        audit(args.source, args.tags, args.out)
