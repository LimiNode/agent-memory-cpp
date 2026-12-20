#!/usr/bin/env python3
"""Frozen RU dev transfer. No qrels, fitting queries or labels enter the routes."""

import argparse
import json
from pathlib import Path

import faiss
import numpy as np
from threadpoolctl import threadpool_limits

import r4_transfer_controls as transfer
from r4_matched_de import digest, distribution, hits, quality, verified
from r4_screen_build import load, require, sha


front = load("measure-neuroute-frontier")
RU = "cd1987fdef63f5f6b4fd595d312648ea58f85aa502ed982958ebf02e99290e86"
DE = "e20e967afb292439113e09888224c23b6a1ff47c193546052105b0b6d68fb9a3"
EXTRA = "fb9684f2c17ae4465cb04b308704c4d551a87d7516fdfecdf01a24b4f1a900c0"
BUDGETS = (528, 5000)
ARMS = (("bank", 8, 8192), ("nested", 8, 64), ("nested", 16, 64),
        ("ff", 16, 64), ("ff", 32, 64), ("nested", 8, 8192),
        ("nested", 16, 8192), ("ff", 16, 8192), ("ff", 32, 8192))


def bundle(root, identity):
    manifest = transfer.read(verified(root / "manifest.json", identity))
    return {name: verified(root / entry["path"], entry["sha256"])
            for name, entry in manifest["outputs"].items()}


def load_rows(files, field):
    keys = [json.loads(row)["id"] for row in files[field + "_ids"].read_text().splitlines()]
    values = np.fromfile(files[field + "_vectors"], "<f4").reshape(len(keys), 384)
    require(len(keys) == len(set(keys)) and np.isfinite(values).all(), "bad matrix")
    return keys, values


def dataset(args):
    ru, de, extra = bundle(args.ru, RU), bundle(args.de, DE), bundle(args.extra, EXTRA)
    ids, docs = load_rows(ru, "evaluation_document")
    qids, queries = load_rows(ru, "evaluation_query")
    require(ids == sorted(ids) and qids == sorted(qids) and (len(ids), len(qids)) == (22607, 1252),
            "wrong population or ID order")
    for left, right in (((ids, docs), load_rows(de, "evaluation_document")),
                        ((qids, queries), load_rows(de, "evaluation_query")),
                        ((qids, queries), load_rows(extra, "query"))):
        require(not set(left[0]).intersection(right[0]) and
                not set(map(bytes, left[1])).intersection(map(bytes, right[1])),
                "overlap with German assignments or multilingual query training")
    return ids, qids, docs, queries, ru["evaluation_qrels"]


def ivf(docs, cells):
    km = faiss.Kmeans(384, cells, niter=12, seed=20261220, spherical=True,
                      min_points_per_centroid=1)
    km.train(docs)
    centers = km.centroids.copy()
    assignment = np.argmax(docs @ centers.T, axis=1)
    counts = np.bincount(assignment, minlength=cells)
    return dict(order=np.argsort(assignment, kind="stable").astype("<i4"), counts=counts,
                starts=np.r_[0, np.cumsum(counts[:-1])], mean=centers,
                occupied=np.arange(cells, dtype="<u4"))


def pack(docs, table, bits, nested):
    counts = table["counts"]
    if nested:
        index = transfer.width.scale.build_index(table["addresses"], bits)
        occupied, prototypes, _, _ = transfer.multi.build_nested_prototypes(
            docs, table["addresses"], index, 16)
        require(np.array_equal(occupied, table["occupied"]), "foreign topology")
        bank = prototypes.transpose(1, 0, 2)
        coarse = prototypes[0].copy()
    else:
        bank = docs[table["order"]]
        coarse = table["mean"]
    result = {}
    for k in ((8, 16) if nested else (16, 32)):
        sizes = np.minimum(counts, k)
        offsets = np.r_[0, np.cumsum(sizes[:-1], dtype=np.int64)]
        mask = np.arange(k) < sizes[:, None]
        vectors = (bank[:, :k][mask] if nested else
                   bank[(table["starts"][:, None] + np.arange(k))[mask]])
        result[k] = (coarse, vectors, sizes, offsets)
    return result


def route(query, table, bank, kind, depth):
    occupied = table["occupied"]
    if kind == "ivf":
        scores = table["mean"] @ query
        rows = np.lexsort((occupied, -scores))
        return (rows, scores[rows]), len(scores)
    coarse, vectors, sizes, offsets = bank
    if kind == "bank":
        scores = np.maximum.reduceat(vectors @ query, offsets)
        rows = front.ranked(scores, occupied, min(depth, len(scores)))
        return (rows, scores[rows]), len(vectors)
    rows = front.ranked(coarse @ query, occupied, min(depth, len(coarse)))
    spans = sizes[rows]
    slots = np.arange(int(sizes.max()))
    gather = (offsets[rows, None] + slots)[slots < spans[:, None]]
    scores = np.maximum.reduceat(vectors[gather] @ query,
                                 np.r_[0, np.cumsum(spans[:-1], dtype=np.int64)])
    perm = np.lexsort((occupied[rows], -scores))
    return (rows[perm], scores[perm]), len(coarse) + len(gather)


def families(args, documents):
    for n in (256, 2048):
        t = ivf(documents, n)
        yield f"ivf{n}", "ivf", n, [t], [None]
    for bits in (8, 16):
        tables = list(transfer.tables(args, "ru", documents, f"transfer{bits}"))
        banks = {nested: [pack(documents, t, bits, nested) for t in tables]
                 for nested in (True, False)}
        for kind, k, depth in ARMS:
            yield (f"w{bits}-{kind}{k}-A{depth}", kind, depth, tables,
                   [pair[k] for pair in banks[kind != "ff"]])


def window(tables, sources, target):
    # No graded relevance access. A partial window is never topped up with exact rows.
    if sum(t["counts"][rows].sum() for t, (rows, _) in zip(tables, sources, strict=True)) < target:
        return None
    try:
        return front.fusion.fuse(tables, sources, target)
    except ValueError as exc:
        if str(exc) != "address budget exhausted before requested pool":
            raise
        return None


def measure(docs, queries, tables, banks, kind, depth):
    out = {k: [] for k in BUDGETS}
    stats = {k: [] for k in BUDGETS}
    work = []
    for query in queries:
        start = front.tick()
        routes = [route(query, table, bank, kind, depth)
                  for table, bank in zip(tables, banks, strict=True)]
        elapsed = np.array(front.elapsed(start))
        work.append(sum(v for _, v in routes))
        sources = [values for values, _ in routes]
        for k in BUDGETS:
            start = front.tick()
            result = window(tables, sources, k)
            if result is None:
                continue
            pool, visited, entries = result
            prefix = pool[:k]
            top = prefix[front.ranked(docs[prefix] @ query, prefix, 10)]
            wall, cpu = elapsed + front.elapsed(start)
            offsets = prefix.astype(np.int64) * 1536
            pages = np.unique(np.r_[offsets // 4096, (offsets + 1535) // 4096]).size
            stats[k].append((wall, cpu, visited, entries, pages))
            out[k].append(top)
    return out, stats, np.array(work)


def judge(path, ids, qids, raw, report):
    lookup = {d: i for i, d in enumerate(ids)}
    mapped = {q: {} for q in qids}
    for line in path.read_text().splitlines():
        q, _, d, grade = line.split()
        require(lookup[d] not in mapped[q], "duplicate judgment")
        mapped[q][lookup[d]] = int(grade)
    require(sum(map(len, mapped.values())) == 13100 and
            all(any(v > 0 for v in group.values()) for group in mapped.values()), "incomplete qrels")
    labels = [mapped[q] for q in qids]
    base = quality(raw["exact"], labels)
    report["exact"]["quality"] = base.mean(axis=0).tolist()
    for tag, metadata in report["arms"].items():
        if tag not in raw:
            continue
        scores = quality(raw[tag], labels)
        keep = hits(raw["exact"], raw[tag])
        metadata.update(hits=int(keep.sum()), quality=scores.mean(axis=0).tolist(),
                        ndcg=distribution(scores[:, 0] - base[:, 0]),
                        mrr=distribution(scores[:, 1] - base[:, 1]))


def run(args):
    ids, qids, docs, queries, labels = dataset(args)
    args.out.mkdir(exist_ok=False)
    positions = np.arange(len(ids))
    times, teachers = [], []
    for query in queries:
        start = front.tick()
        teachers.append(front.ranked(docs @ query, positions, 10))
        times.append(front.elapsed(start))
    raw = {"exact": np.stack(teachers), "exact_times": np.array(times)}
    report = {"scope": "RU dev; disjoint from DE fitting, not project-blind",
              "runner": sha(Path(__file__)), "faiss": faiss.__version__, "numpy": np.__version__,
              "exact": {"wall_cpu_ms": np.percentile(times, [50, 95], axis=0).tolist()},
              "sources": [RU, DE, EXTRA], "arms": {}}
    for arm, kind, depth, tables, banks in families(args, docs):
        top, costs, dots = measure(docs, queries, tables, banks, kind, depth)
        raw[arm + "_work"] = dots
        for k in BUDGETS:
            tag = f"{arm}_{k}"
            metadata = {"complete": len(top[k]), "route_dots": float(dots.mean()),
                        "order_sha256": [digest(t["order"]) for t in tables],
                        "cells": [len(t["occupied"]) for t in tables]}
            report["arms"][tag] = metadata
            if len(top[k]) == len(qids):
                raw[tag] = np.stack(top[k])
                raw[tag + "_cost"] = np.asarray(costs[k])
                metadata.update(wall_cpu_ms=np.percentile(raw[tag + "_cost"][:, :2], [50, 95],
                                                         axis=0).tolist(),
                                visits_entries_final_pages=raw[tag + "_cost"][:, 2:].mean(axis=0).tolist())
        print(arm, "full prefixes:", [len(top[k]) for k in BUDGETS], flush=True)
    require(len(report["arms"]) == 40, "incomplete grid")
    judge(labels, ids, qids, raw, report)
    np.savez(args.out / "rows.npz", **raw)
    report["rows"] = sha(args.out / "rows.npz")
    with (args.out / "summary.json").open("x", encoding="utf-8") as file:
        json.dump(report, file, indent=2, allow_nan=False)
        file.write("\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("ru", "de", "extra", "width", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    with threadpool_limits(1):
        run(parser.parse_args())
