"""Audit repeated FF rows and rebuild the exact #228 control only offline."""
import argparse
import json
from pathlib import Path
import numpy as np
from threadpoolctl import threadpool_limits

from prepare_screen import LIVE, dump
from r4_matched_de import CORPUS, verified
from r4_screen_build import require, sha


def run(cfg):
    raw = json.loads(cfg.manifest.read_bytes())
    base = cfg.manifest.parent
    out = cfg.out
    out.mkdir()
    x = np.memmap(verified(Path(raw["docs"]), CORPUS), "<f4", "r").reshape(-1,384)
    history = raw["hashes"]
    seen = {k: np.zeros(len(x), "u1") for k in (16, 32)}
    data = np.empty((len(x), 388), "u1")
    seeds = []
    for j, s in enumerate(raw["seeds"]):
        seed = str(2026082701+j)
        counts, order = (np.fromfile(verified(base/(seed+"."+ext), history[seed+"."+ext]), "<u4")
                         for ext in ("counts", "order"))
        require(np.array_equal(np.sort(order), np.arange(len(x))), "not permutation")
        limit = np.minimum(counts, 32)
        marks = np.arange(len(order))-np.repeat(np.cumsum(counts, dtype="i8")-counts, counts)
        ids = order[marks < 32]
        fine = np.memmap(verified(Path(s["fine"]), LIVE[seed]["ff32.u8"]), "u1", "r").reshape(-1,388)
        require(len(fine) == len(ids), "wrong fine length")
        for i in range(0, len(ids), 8192):
            rows = ids[i:i+8192]
            old = seen[32][rows] != 0
            block = fine[i:i+8192]
            require(np.array_equal(data[rows[old]], block[old]), "different copies of one representative")
            data[rows] = block
        for k in seen:
            seen[k][order[marks < k]] += 1
        seeds.append(dict(cells=len(counts), ff32=len(ids), ff16=int(np.minimum(limit,16).sum()),
                          count_bytes=counts.nbytes, order_bytes=order.nbytes,
                          coarse=Path(s["coarse"]).stat().st_size, scales=Path(s["scale"]).stat().st_size))
    report = {}
    for k, counter in seen.items():
        ids = np.flatnonzero(counter)
        report[str(k)] = dict(unique=len(ids), occurrences=int(counter.sum()),
                              multiplicity=np.bincount(counter, minlength=4).tolist(),
                              id_sha=sha(Path(dump(out,f"u{k}.ids",ids.astype("<u4")))))
        for ext, packed in (("codes", data[ids]), ("half", x[ids].astype("<f2"))):
            p = Path(dump(out,f"u{k}."+ext,packed))
            report[str(k)][ext] = [p.stat().st_size, sha(p)]
    with (out/"unique.json").open("x") as file:
        json.dump(dict(ff=report, seeds=seeds, script=sha(Path(__file__))), file, indent=2)
    print(report, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("out", type=Path)
    with threadpool_limits(1):
        run(parser.parse_args())
