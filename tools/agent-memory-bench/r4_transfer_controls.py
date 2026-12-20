#!/usr/bin/env python3
"""Isolate address transfer, shortlist work and posting depth on two exposed corpora."""

from pathlib import Path
import argparse
import json

import numpy as np
from threadpoolctl import threadpool_limits

from r4_matched_de import digest, hits, quality, verified
from r4_matched_tails import ARCHIVED
from r4_screen_build import ROOT, SEEDS, layout, load, matrix, require, sha
from r4_screen_verify import read_collection, read_rows


width = load("run-neuroute-width-scale-budget")
multi = load("run-neuroute-address-multi-prototype")
far = load("run-neuroute-r4-document-representatives")
physical = load("materialize-neuroute-r4-layout-benchmark")


def read(path):
    return json.loads(path.read_bytes())


def tables(args, name, docs, arm):
    group = f"{name}-{len(docs)}-w8"
    source = read(ROOT / "r4_screen_identity.json")["topology"]
    manifest = read(verified(args.width / "materialized/manifest.json",
                             "1e1e7f83072a8114f48e4018ab5744ccfa8cfe0fa445e19972a936c93c0d25b9"))
    bits = 16 if arm == "transfer16" else 8
    for seed in SEEDS:
        if arm == "screen8":
            (_, _, model, old), = [r for r in source if r[:2] == [group, seed]]
            root = args.training / group
            with np.load(verified(root / f"{seed}-model.npz", model)) as data:
                params = dict(data)
        else:
            row, = [r for r in manifest["models"] if r["seed"] == seed and r["width"] == 16]
            path = verified(args.width / "models" / row["file"], row["sha256"])
            params, _ = width.trainer.read_model(path)
        # transfer8 is an ablation of the *same* head, not a learned 8-bit model.
        logits = width.scale.infer_batched(docs, params)[:, :bits]
        labels = width.addresses_from_logits(logits - np.median(logits, axis=0))
        result = layout(docs, labels, bits, width, far, physical)
        if arm == "screen8":
            with np.load(verified(root / f"{seed}-layout.npz", old)) as reference:
                for key in result:
                    require(np.array_equal(result[key], reference[key]), "screen drift: " + key)
        yield result


def refine(table, queries, dots, k, depth, nested):
    counts, ids, starts = table["counts"], table["order"], table["starts"]
    width_limit = np.minimum(counts, k)
    if nested is None:
        coarse = queries @ table["mean"].astype(np.float64).T
    else:
        coarse = queries @ nested[0].astype(np.float64).T
    rows = np.argsort(-coarse, kind="stable")[:, :depth]
    maxima = np.full(coarse.shape, -np.inf)
    for i in range(k):
        active = width_limit > i
        values = (dots[:, ids[starts[active]+i]] if nested is None else
                  queries @ nested[i, active].astype(np.float64).T)
        maxima[:, active] = np.maximum(maxima[:, active], values)
    selected = np.take_along_axis(maxima, rows, axis=1)
    work = width_limit[rows].sum(axis=1)
    if nested is not None:
        # The first prototype is the coarse score itself; don't charge it twice.
        work -= rows.shape[1]
    work += len(counts)
    return rows, selected, work



def merged(i, rankings, streams, skip, maximum):
    # Sort by best dot, seed, address, then preserve order within each posting.
    headers = [arr[i] for arr, _, _ in rankings]
    seeds = np.repeat(np.arange(len(headers)), [len(h) for h in headers])
    keys = np.concatenate(headers)
    scores = np.concatenate([v[i] for _, v, _ in rankings])
    order = np.lexsort((keys, seeds, -scores))
    chosen = set(skip)
    result, marks = [], []
    for at in order:
        seed, key = seeds[at], keys[at]
        posting = streams[seed][key]
        for doc in posting:
            if doc not in chosen:
                chosen.add(doc)
                result.append(doc)
        marks.append(len(result))
        if len(result) >= maximum:
            break
    return np.asarray(result, dtype="<i4"), marks


def compare(rankings, streams, hidden, dots, teachers, labels, tag, raw, frozen):
    budgets = [512, 528, 1024]
    if dots.shape[1] > 5000:
        budgets.append(5000)
    output = {b: [] for b in budgets}
    short = {b: [] for b in budgets}
    visited = {b: [] for b in budgets}
    for i, blocked in enumerate(hidden):
        order, ends = merged(i, rankings, streams, blocked, max(budgets))
        for b in budgets:
            # 512 is the original soft target. Other sizes are hard prefixes.
            if len(order) < b:
                continue
            j = int(np.searchsorted(ends, b))
            ids = order[:ends[j] if b == 512 else b]
            if frozen is not None and b == 512:
                require(np.array_equal(ids, frozen[i]), f"frozen order differs at {i}")
            top = ids[np.lexsort((ids, -dots[i, ids]))[:10]]
            output[b].append(top)
            visited[b].append(j+1)
            short[b].append(len(ids))
    result = {}

    for b, top in output.items():
        result[b] = {"complete": len(top)}
        if len(top) != len(hidden):
            continue
        scores = quality(top, labels)
        keep = hits(teachers, top)
        raw[tag + "_" + str(b)] = np.column_stack((keep, scores, top))
        result[b].update(quality=scores.mean(axis=0).tolist(), hits=int(keep.sum()),
                         fp32_scores=float(np.mean(short[b])), cells=float(np.mean(visited[b])))
    return result



def run(args, name):
    docs = matrix(args.source, name)
    queries = matrix(args.source, name, True).astype(np.float64)
    _, _, gold, blocked = read_collection(args.source, name)
    labels = [{doc: 1 for doc in group} for group in gold]
    path = args.reference / ("live831-gnu-" + name) / "rows.txt"
    frozen, teachers = [], []
    for _, _, routes, _, rows in read_rows(verified(path, ARCHIVED[name]), len(docs), blocked):
        frozen.append(routes["r4"][0])
        teachers.append(rows["flat", 0, "fp"][0][:10])
    dots = queries @ docs.astype(np.float64).T
    for i, ids in enumerate(blocked):
        available = np.delete(np.arange(len(docs)), sorted(ids))
        exact = available[np.lexsort((available, -dots[i, available]))[:10]]
        require(exact.tolist() == teachers[i], f"teacher differs at {i}")
    report = {"scope": "quality-only simulation, exhaustive intermediates, not latency",
              "runner": sha(Path(__file__)), "reference": ARCHIVED[name],
              "exact": quality(teachers, labels).mean(axis=0).tolist(), "profiles": {}}
    raw = {"teachers": teachers}
    for model in ("screen8", "transfer8", "transfer16"):
        bank = list(tables(args, name, docs, model))
        streams = [[t["order"][s:s+c].tolist() for s, c in zip(t["starts"], t["counts"])]
                   for t in bank]
        bits = 16 if model == "transfer16" else 8
        prototypes = []
        for t in bank:
            index = width.scale.build_index(t["addresses"], bits)
            _, values, _, _ = multi.build_nested_prototypes(docs, t["addresses"], index, 16)
            prototypes.append(values)
        report["profiles"][model] = {
            "occupied": [len(t["occupied"]) for t in bank],
            "addresses": [digest(t["addresses"]) for t in bank], "routes": {}}
        for kind, k, depth in (("ff", 32, 64), ("ff", 16, 64), ("ff", 8, 64),
                               ("nested", 8, 64), ("nested", 16, 64),
                               ("nested", 8, 8192), ("ff", 32, 8192)):
            tag = f"{model}-{kind}{k}-A{depth}"
            ranking = [refine(t, queries, dots, k, depth, v if kind == "nested" else None)
                       for t, v in zip(bank, prototypes, strict=True)]
            expected = frozen if tag == "screen8-ff32-A64" else None
            result = compare(ranking, streams, blocked, dots, teachers, labels, tag, raw, expected)
            result["route_dots"] = float(sum(r[2] for r in ranking).mean())
            report["profiles"][model]["routes"][tag] = result
            print(name, tag, result[512].get("hits"), result[528].get("hits"), flush=True)
            del ranking
    (args.out / (name + ".json")).write_text(json.dumps(report, indent=2, allow_nan=False) + "\n")
    np.savez(args.out / (name + ".npz"), **raw)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "reference", "training", "width", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parsed = parser.parse_args()
    parsed.out.mkdir(parents=True, exist_ok=False)
    with threadpool_limits(4):
        for corpus in ("cran", "arg"):
            run(parsed, corpus)
