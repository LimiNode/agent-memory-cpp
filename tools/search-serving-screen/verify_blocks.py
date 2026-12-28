"""Cross-check block amplification from postings, never equate a block with a disk read."""
import argparse
import json
from pathlib import Path

import numpy as np

from judge import read, rows
from prepare_nf import require, sha
from verify_nf import dot


def exposure(ids, n, block):
    touched = np.bincount(ids//block, minlength=(n+block-1)//block)
    blocks = int(np.count_nonzero(touched))
    tail = (-n % block) if touched[-1] else 0
    return blocks, (blocks*block-tail)*96 + blocks*4


def validate(samples, ids):
    blocks, payload = exposure(ids, 1000000, 128)
    # Fixture identity, then THQ blocks, then 128 individual originals.
    positions = np.zeros(1000000, bool)
    positions[ids] = True
    require(positions.sum() == len(ids), "invalid candidate count")
    require(len(samples) == 5, "incomplete repetitions")
    for r in samples:
        require(r["complete"] and r["pool"] == len(ids) and
                r["records"] == blocks + 129 and r["fp_dots"] == 128 and
                r["bytes"] == 101 + payload + 128*(1536+4) and
                all(positions[i] for i, _ in r["hits"]), "unmatched packed gathers")
    return blocks


def audit(directory):
    source = directory/"confirmed-bitmap.json"
    cell = read(source)
    raw = rows(cell)
    cfg = cell["parameters"]
    receipt = read(source.with_suffix(".receipt.json"))
    layout = Path(cfg["input"])
    queries = Path(cfg["held_queries"])
    require(sha(layout/"manifest.json") == receipt["manifest"] and
            sha(source) == receipt["raw"] and sha(queries) == receipt["held_queries"],
            "drift in IVF replay inputs")
    m = read(layout/"manifest.json")
    require(m["n"] == 1000000 and m["bits"] == 16 and
            cfg["count"] == 152 and cfg["block"] == 1, "wrong fixture")
    for name in ("order","counts","mean"):
        path = layout/("ivf."+name)
        require(sha(path) == m["hashes"][path.name], "different IVF layout")
    means = np.fromfile(layout/"ivf.mean","<f4").reshape(2048,384)
    order = np.fromfile(layout/"ivf.order","<u4")
    counts = np.fromfile(layout/"ivf.counts","<u4")
    bounds = np.r_[0,counts.astype(np.int64).cumsum()]
    require(len(counts) == 2048 and bounds[-1] == len(order) == m["n"] and
            np.array_equal(np.sort(order),np.arange(m["n"])), "wrong permutation")
    inverse = np.empty_like(order)
    inverse[order] = np.arange(len(order))
    cells = np.empty_like(order)
    cells[order] = np.repeat(np.arange(len(counts)), counts)
    full = cells[:len(cells)//128*128].reshape(-1,128)
    pure = np.flatnonzero(full.min(axis=1) == full.max(axis=1))
    require(len(pure) == 1, "changed homogeneous block count")
    cluster = int(full[pure[0],0])
    caps = sorted(int(k.split("-")[2]) for k in raw)
    require(len(caps) == 9 and all(f"ivf-65536-{n}-thq" in raw for n in caps),
            "different IVF grid")
    report = []
    ranks = []
    for j,q in enumerate(np.fromfile(queries,"<f4").reshape(152,384)):
        ranked = np.lexsort((np.arange(len(counts)), -dot(means,q)))
        cumulative = np.cumsum(counts[ranked])
        ranks.append(int(np.flatnonzero(ranked == cluster)[0])+1)
        pool = np.concatenate([order[bounds[k]:bounds[k+1]] for k in ranked])
        for cap in caps:
            selected = pool[:cap]
            samples = [r for r in raw[f"ivf-65536-{cap}-thq"] if r["query"] == j]
            probes = int(np.searchsorted(cumulative, cap))+1
            require(all(r["probes"] == probes for r in samples), "wrong probe count")
            blocks = validate(samples, selected)
            packed, alternate = exposure(inverse[selected], m["n"], 128)
            report.append(dict(query=j,cap=cap,probes=probes,blocks=blocks,
                               unvisited_pure=bool(np.all(selected//128 != pure[0])),
                               hypothetical_packed_blocks=packed,hypothetical_code_bytes=alternate))
    # Only the first 32 FF topics have retained raw ID pools in this screen.
    fine = read(directory/"fine-tiles.json")
    routed = rows(read(directory/"confirmed-tiles.json"))["ff32-8192-5000-thq"]
    require(fine["parameters"]["input"] == cfg["input"] and
            len(fine["pools"]["ff32-8192-5000"]) == 32, "wrong FF prefix")
    ff = []
    for j,ids in enumerate(fine["pools"]["ff32-8192-5000"]):
        selected = np.asarray(ids)
        actual = validate([r for r in routed if r["query"] == j],selected)
        packed, alternate = exposure(inverse[selected], m["n"], 128)
        ff.append(dict(query=j,blocks=actual,hypothetical_packed_blocks=packed,
                       hypothetical_code_bytes=alternate))
    return dict(activation=False,source=sha(Path(__file__)),
                math=sha(Path(__file__).with_name("verify_nf.py")),
                inputs={s+".json":sha(directory/(s+".json")) for s in
                        ("confirmed-bitmap","confirmed-tiles","fine-tiles","de1000000/manifest")},
                cluster=cluster,block=int(pure[0]),rank=ranks,ivf=report,ff=ff)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("directory",type=Path)
    p.add_argument("output",type=Path)
    args = p.parse_args()
    result = audit(args.directory)
    with args.output.open("x", encoding="utf-8", newline="\n") as f:
        print(json.dumps(result,sort_keys=True,allow_nan=False),file=f)
