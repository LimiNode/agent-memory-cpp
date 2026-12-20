#!/usr/bin/env python3
"""Replay the three DE posting streams with controlled changes to the prefix."""

import argparse
from collections import Counter
import importlib
import json
from pathlib import Path

import numpy as np

fusion = importlib.import_module("verify-neuroute-r4-live")
require, sha = fusion.require, fusion.sha
DEPTHS = (8192, 16384)
LIMITS = (128, 528, 1024, 5000)
PROBES = (8, 16, 32, 64, 128)
REFERENCE = "6f01b15e2ee3b393bd9c2311801fc0e045813f28c81a85e41ac5c70449f2f9bc"
CANDIDATES = "94c1c40d12bd9c2291f6375993c0b82fb4f43c25f1d3d670b8f7d58033d3db93"


def align(short, long, sizes):
    left, right = short[0].argsort(), long[0].argsort()
    ids = short[0][left]
    require(np.array_equal(ids, long[0][right]) and (np.diff(ids) > 0).all(),
            "foreign or repeated refined address")
    change = long[1][right] - short[1][left]
    require(np.isfinite(change).all() and (change >= 0).all(), "non-nested maxima")
    lifted = ids[change > 0]
    require((sizes[lifted] > 16).all(), "score changed without additional representatives")
    return lifted


def merge_order(streams):
    # Independent merge; native ties within each seed keep their native rank.
    seed = np.repeat(np.arange(len(streams)), [len(x[0]) for x in streams])
    rows = np.concatenate([x[0] for x in streams])
    values = np.concatenate([x[1] for x in streams])
    index = np.argsort(-values, kind="stable")
    return seed[index], rows[index]


def replay(tables, streams, lifted, teacher, cap=None):
    """Return one-based (distinct rank, probe, slot, score improved) per teacher."""
    seeds, rows = merge_order(streams)
    wanted, seen = set(teacher.tolist()), set()
    found, visits, origins = {}, [], []
    for probe, (s, r) in enumerate(zip(seeds, rows, strict=True), 1):
        table = tables[s]
        begin, n = int(table["starts"][r]), int(table["counts"][r])
        improved = int(r in lifted[s])
        for slot, i in enumerate(table["order"][begin:begin+(min(cap, n) if cap else n)].tolist(), 1):
            if i in seen:
                continue
            seen.add(i)
            origins.append(i)
            if i in wanted:
                found[i] = [len(seen), probe, slot, improved]
        visits.append((n, improved, len(seen)))
        if len(seen) >= max(LIMITS) and probe >= max(PROBES):
            break
    require(len(seen) >= max(LIMITS) and len(visits) >= max(PROBES), "incomplete replay")
    if cap is None:
        reference, probes, entries = fusion.fuse(tables, streams, max(LIMITS))
        require(np.array_equal(reference, origins[:len(reference)]) and
                sum(v[0] for v in visits[:probes]) == entries, "independent merger mismatch")
    return found, np.array(visits)


def paired(a, b):
    delta = np.asarray(b) - np.asarray(a)
    return dict(ff16=sum(a), ff32=sum(b), worse=int((delta < 0).sum()),
                better=int((delta > 0).sum()), worst=int(delta.min()), best=int(delta.max()))


def selected(hits, n):
    return {i for i, record in hits.items() if record[0] <= n}

def summary(raw, depth, reference):
    result = {}
    for cap in (None, 16, 8):
        pairs = raw[cap]
        counts = {}
        for n in LIMITS:
            hard, soft, probes, lifts, lengths = [], [], [], [], []
            delta = Counter()
            detail = []
            for j, pair in enumerate(pairs):
                cut = []
                for i, (found, scans) in enumerate(pair):
                    p = int(scans[:, 2].searchsorted(n)) + 1
                    keep = selected(found, n)
                    end = selected(found, scans[p-1, 2])
                    cut.append((p, keep, end, int(scans[:p, 1].sum()), int(scans[:p, 0].sum())))
                    if cap is None:
                        key = f"ff{16 << i}-A{depth}_{n}_"
                        require(len(keep) == reference[key+"hard"][j, 0] and
                                len(end) == reference[key+"soft"][j, 0] and
                                p == reference[key+"soft"][j, 4], "frontier drift")
                (pa, a, ax, la, ea), (pb, b, bx, lb, eb) = cut
                hard.append((len(a), len(b)))
                soft.append((len(ax), len(bx)))
                probes.append((pa, pb))
                lifts.append((la, lb))
                lengths.append((ea, eb))
                for name, old, new, soft_set, index in (
                        ("loss", a, b, bx, 1), ("gain", b, a, ax, 0)):
                    for doc in sorted(old-new):
                        donor = pair[1-index][0][doc]
                        recipient = pair[index][0].get(doc)
                        delta[name] += 1
                        delta[name+"_last_posting"] += int(doc in soft_set)
                        delta[name+"_donor_lifted"] += donor[3]
                        delta[name+"_donor_slot_gt16"] += int(donor[2] > 16)
                        detail.append([j, doc, name, donor, recipient])
            counts[n] = dict(hard=paired(*zip(*hard)), soft=paired(*zip(*soft)),
                             probes=np.mean(probes, axis=0).tolist(),
                             lifted_probes=np.mean(lifts, axis=0).tolist(),
                             entries_per_probe=(np.sum(lengths, axis=0)/np.sum(probes, axis=0)).tolist(),
                             counter=delta, differences=detail)
        fixed = {}
        for p in PROBES:
            hits = [[len(selected(h, s[p-1, 2])) for h, s in pair] for pair in pairs]
            rows = [[s[p-1, 2] for h, s in pair] for pair in pairs]
            fixed[p] = dict(hits=paired(*zip(*hits)), rows=np.mean(rows, axis=0).tolist())
        result[str(cap or "full")] = dict(fixed_probes=fixed, limits=counts)
    return result


def control():
    sizes = np.array([3, 17])
    order = np.array([0, 1])
    for rows, scores in (([1, 1], [1, 0]), ([0, 1], [2, 0]), ([0, 1], [1, -1])):
        try:
            align((order, np.array([1, 0])), (np.array(rows), np.array(scores)), sizes)
        except (ValueError, RuntimeError, AssertionError, SystemExit):
            continue
        raise RuntimeError("mutation accepted")
    require(merge_order([(order, np.ones(2))]*2)[0].tolist() == [0, 0, 1, 1], "seed tie")


def run(folder, prior):
    control()
    paths = [folder / str(s) for s in fusion.SEEDS]
    require(sha(prior) == REFERENCE and sha(folder / "candidates.npz") == CANDIDATES,
            "wrong DE receipts")
    report = dict(activation=False, source=sha(Path(__file__)), frontier=REFERENCE,
                  candidates=CANDIDATES, files={}, depths={})
    tables, data = [], []
    for path in paths:
        files = ("postings.npz", "ff16.order", "ff32.order")
        report["files"][path.name] = {k: sha(path/k) for k in files}
        tables.append(dict(np.load(path / files[0])))
        data.append([fusion.pareto.read_orders(path/name) for name in files[1:]])
    teachers = np.load(folder / "candidates.npz")["teachers"]
    reference = dict(np.load(prior))
    for depth in DEPTHS:
        raw = {cap: [] for cap in (None, 16, 8)}
        raised = 0
        for j, teacher in enumerate(teachers):
            streams = [[d[i][depth][j] for d in data] for i in range(2)]
            lifted = [set(align(a, b, t["counts"]).tolist())
                      for a, b, t in zip(*streams, tables, strict=True)]
            raised += sum(map(len, lifted))
            for cap in raw:
                raw[cap].append([replay(tables, s, lifted, teacher, cap) for s in streams])
        values = summary(raw, depth, reference)
        report["depths"][depth] = dict(raised=raised, total=depth*len(tables)*len(teachers),
                                      caps=values)
        print(depth, raised, values["full"]["limits"][528]["hard"], flush=True)
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path)
    parser.add_argument("frontier", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    results = run(args.run, args.frontier)
    with args.output.open("x", encoding="utf-8") as out:
        json.dump(results, out, sort_keys=True, allow_nan=False)
        out.write("\n")
