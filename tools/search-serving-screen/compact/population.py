"""Rehydrate the earlier population-specific posting lists. No fit on queries."""
import hashlib
import json
from pathlib import Path
import shutil
import stat

import numpy as np
from binding import check, LOCKS
from layout_lab import Lab, fingerprint, options, record, run
from prepare_nf import require, sha
from profile_lab import job, SHAPES
from sessions import model_cost

HISTORY = "32b75a7fe168c5d7bff503836b529ccbcd8327523bfdf08e52dbcdcc0786c61c"
SIZES = (5000, 10000, 20000, 50000, 100000, 250000, 500000)
SEEDS = ("2026082701", "2026082702", "2026082703")


def wanted(top, n):
    raw = json.loads((top/("de"+str(n))/"manifest.json").read_bytes())
    require(raw["n"] == n and not raw["nf"], "prefix count")
    return dict(n=n, bits=raw["bits"], docs=raw["docs_sha"], prefix=raw["prefix_sha"],
                queries=raw["query_sha"], files={k+"."+col: raw["hashes"][k+"."+col]
                  for k in ("ivf", *SEEDS) for col in ("counts", "order", "mean")})

ARMS = ("fp", "fp128", "int8", "exact", "adc-int8", "split")


def emit(out, label, values):
    path = out/label
    with path.open("xb") as f:
        values.tofile(f)
    return path.as_posix()


def pack(docs, root, source, out):
    """Match #818: 16 unnormalized means; up to 32 real representative rows."""
    n = len(docs)
    packed = []
    for label in ("ivf", *SEEDS):
        def old(k):
            path = root/(label+"."+k)
            require(sha(path) == source["files"][path.name], "historical order or model")
            return path

        counts = np.fromfile(old("counts"), "<u4")
        order = np.fromfile(old("order"), "<u4")
        require(counts.sum() == n and np.array_equal(np.sort(order), np.arange(n)), "foreign list")
        config = dict(counts=(root/(label+".counts")).as_posix(), cells=len(counts),
                      order=(root/(label+".order")).as_posix())
        if label == "ivf":
            ivf = dict(config, mean=old("mean").as_posix())
            continue
        require(np.min(counts) > 0, "empty R4 address")
        prefix = np.minimum(counts, 16)
        local = np.arange(n)-np.repeat(np.cumsum(counts, dtype="i8")-counts, counts)
        first = np.cumsum(np.r_[0, prefix[:-1]], dtype="i8")
        centers = (np.add.reduceat(docs[order[local < 16]], first, axis=0)/prefix[:, None]).astype("<f4")
        require(hashlib.sha256(centers).hexdigest() == source["files"][label+".mean"],
                "unrecovered K1")
        scales = np.max(np.abs(centers), axis=0)/np.float32(127)
        scales[scales == 0] = 1
        tiles = np.zeros(((len(counts)+31)//32*32, 384), dtype="i1")
        tiles[:len(counts)] = np.rint(centers/scales).clip(-127, 127)
        coarse = emit(out, label+".i8", tiles.reshape(-1, 32, 384).transpose(0, 2, 1))
        scale = emit(out, label+".f32", scales.astype("<f4"))
        fine = out/(label+".fine")
        members = order[local < 32]
        with fine.open("xb") as f:
            for start in range(0, len(members), 8192):
                block = docs[members[start:start+8192]]
                mag = np.max(np.abs(block), axis=1)/np.float32(127)
                mag[mag == 0] = 1
                rows = np.zeros((len(block), 388), "u1")
                rows[:, :384] = np.rint(block/mag[:, None]).clip(-127, 127)+127
                rows[:, 384:] = mag.astype("<f4").view("u1").reshape(-1, 4)
                rows.tofile(f)
        packed.append(dict(config, coarse=coarse, scale=scale, fine=fine.as_posix()))
    return dict(ivf=ivf, seeds=packed)


def packed_receipt(index):
    files = [Path(path) for h in [index["ivf"], *index["seeds"]]
             for k, path in h.items() if k != "cells"]
    return {p.name: [p.stat().st_size, sha(p)] for p in files}

def measure(lab, folder, request):
    n = request["spec"]["rows"]
    shapes = request["spec"]
    item = lab.source
    cascade = shapes["first"] == "adc"
    require(cascade or shapes["first"] == shapes["last"], "invalid scale shape")
    for route in (("none", "ivf125", "ivf39", "ff8192") if cascade else ("none",)):
        index = {}
        if route != "none":
            key = "seeds" if route.startswith("ff") else "ivf"
            index = {key: lab.packed[key]}
        jobs = [job(128 if cascade else 0, n, item["q"])]
        if "ivf" in index:
            jobs.append(job(128, n, item["q"], sweep=True))
        args = dict(request, index=index, route=route, jobs=jobs, disk=lab.cfg.disk, q=item["q"],
                    queries=item["queries"], books=item["books"], pressure=0)
        session = run(lab.exe["serve"], **args)
        payload = model_cost(session["models"])["index_file_bytes"]
        files = [Path(p) for key in index for h in (index[key] if key=="seeds" else [index[key]])
                 for k, p in h.items() if k != "cells"]
        require(sum(p.stat().st_size for p in files) == payload, "route file accounting")
        record(folder/(route+".series.json"), dict(args=args, receipt=session, packed=lab.pack_id))


def execute(cfg):
    roots = cfg.history.resolve()
    wanted_rows = [wanted(roots, n) for n in SIZES]
    require(fingerprint(wanted_rows) == HISTORY, "history changed")
    lab = Lab(cfg, ("serve",))
    lab.record.update(population_driver=sha(Path(__file__)))
    source = lab.source
    inputs = check(source, "de", LOCKS, lab.digest)
    docs = np.memmap(source["fp"], "<f4", "r").reshape(-1,384)
    prefix_sha = hashlib.sha256(Path(source["queries"]).read_bytes()[:32*1536]).hexdigest()
    require(source["q"] == 152 and source["n"] == len(docs) == 1000000, "source scale")
    # Each child sees only the one measured index, closed database and query inputs.
    record(lab.root/"identity.json", dict(script=sha(Path(__file__)), history=wanted_rows,
           current=inputs, sizes=cfg.sizes))
    for raw in wanted_rows:
        n = raw["n"]
        if n not in cfg.sizes:
            continue
        require(inputs["payload"]["fp"]==raw["docs"] and prefix_sha==raw["queries"] and
                hashlib.sha256(docs[:n]).hexdigest()==raw["prefix"], "population moved")
        require(shutil.disk_usage(lab.root).free > n*3500+(384<<20), "prefix scratch")
        out = lab.root/("index"+str(n))
        out.mkdir()
        lab.packed = pack(docs[:n], roots/("de"+str(n)), raw, out)
        receipt = packed_receipt(lab.packed)
        lab.pack_id = fingerprint(receipt)
        record(out/"files.json", receipt)
        for tag in ARMS:
            lab.case(n, 4096, *SHAPES[tag], callback=measure)
        require(packed_receipt(lab.packed) == receipt and sha(lab.exe["serve"]) == lab.record["tools"]["serve"],
                "changing inputs")
        # These nine derived files were generated above; keep original lists
        # and hashes. Do not remove anything after a failed validation.
        for seed in SEEDS:
            for ext in (".fine", ".i8", ".f32"):
                p = out/(seed+ext)
                info = p.lstat()
                require(p == p.resolve() and stat.S_ISREG(info.st_mode) and info.st_nlink == 1 and
                        sha(p) == receipt[p.name][1], "unexpected temporary payload")
                p.unlink()
    check(source, "de", LOCKS)  # bypass the import digest cache


if __name__ == "__main__":
    p = options()
    p.add_argument("--history", type=Path, required=True, help="parent of the earlier deN directories")
    p.add_argument("--sizes", nargs="+", type=int, choices=SIZES, default=SIZES)
    execute(p.parse_args())
