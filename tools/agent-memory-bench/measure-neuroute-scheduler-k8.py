#!/usr/bin/env python3
"""Compare original address schedulers before K8. Not the #267 downstream cascade."""

import argparse
import importlib.util
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("archive", HERE / "replay-neuroute-schedulers.py")
s = importlib.util.module_from_spec(spec)
spec.loader.exec_module(s)
live, task, listwise = s.live, s.task, s.listwise
front = live.load("measure-neuroute-frontier")
local = live.load("run-neuroute-local-k8-historical-replay")
read, require = live.read, live.require
DEPTH, KEEP = 8192, 1024


def schedulers(args):
    first, second = "task-aware-probe-scheduler", "listwise-probe-scheduler"
    c1, r1, heads = s.archive(args.task, task, first, second, "task_scheduler")
    c2, r2, lists = s.archive(args.listwise, listwise, second, "scheduler-decomposition", "listwise")
    _, r3, _ = s.archive(args.nonlinear, s.nonlinear, "nonlinear-scheduler",
                         "sequential-oracle-diagnostic", "nonlinear")
    entries = task.model_entries(read(args.width / "result.json"), c1)
    return (task.load_models(entries, args.width / "models"), heads, lists,
            s.calibrate(task, c1, r1), s.calibrate(listwise, c2, r2), r3)


def dense(occupied, requested):
    requests = np.asarray(requested)
    rows = np.searchsorted(occupied, requests)
    require(rows.shape == (152, DEPTH) and np.array_equal(occupied[rows], requests),
            "scheduler returned an unoccupied address")
    return rows


def proposals(args, seed, route, queries, topology, teacher, saved):
    models, heads, lists, picks, penalties, result = saved
    occupied = topology["occupied"]
    index = {"counts": np.zeros(65536, dtype="<u4")}
    index["counts"][occupied] = topology["counts"]
    # Reuse the #267 ridge formula on this global target, not its old checkpoints.
    logits = local.ridge_bit_logits(queries, occupied, teacher, 0.01)
    yield "ridge76", dense(occupied, task.orders(logits, "occupied_logit", index, 16, DEPTH, 0))
    model = models[(16, seed)]
    hidden = task.infer_hidden(queries, model)
    logits = hidden @ model["weight3"].T + model["bias3"] - np.asarray(route["threshold"], "<f4")
    yield "occupied", dense(occupied, task.orders(logits, "occupied_logit", index, 16, DEPTH, 0))
    for label in ("anchored_reachability", "anchored_mass_aware"):
        key = (16, seed, label)
        logits = hidden @ heads[key]["weight"].T + heads[key]["bias"]
        penalty = picks[key]["mass_penalty"]
        yield label, dense(occupied, task.orders(logits, label, index, 16, DEPTH, penalty))
    features = listwise.feature_basis(occupied, 16)
    for label in ("listwise_gain", "listwise_gain_cost", "cascade_aware"):
        head = lists[seed, label.removesuffix("_cost")]
        coef = hidden @ head["weight"].T + head["bias"]
        yield label, dense(occupied, listwise.score_order(
            coef, features, occupied, index["counts"], DEPTH, penalties[seed, label]["mass_penalty"]))
    for row in result["models"]:
        if row["seed"] != seed:
            continue
        model, _ = s.nonlinear.read_model(args.nonlinear / "models" / row["file"])
        label = f"{row['variant']}-{row['training_query_count']}"
        yield label, dense(occupied, s.nonlinear.score_model(hidden, occupied, model, DEPTH))


def local_orders(rows, maxima, occupied):
    require(rows.shape == (152, DEPTH) and np.all(rows < len(occupied))
            and np.all(rows >= 0) and np.all(np.diff(np.sort(rows), axis=1) > 0),
            "invalid address shortlist")
    # Quality-only intersection: precompute each K8 maximum once. Do not time a local scan.
    scores = np.take_along_axis(maxima, rows, axis=1)
    perm = np.lexsort((occupied[rows], -scores), axis=1)[:, :KEEP]
    return np.take_along_axis(rows, perm, axis=1), np.take_along_axis(scores, perm, axis=1)


def measure(args, seed, route, table, queries, teachers, bank, ref, saved):
    root = args.width / "materialized/de-1m" / route["id"]
    owners = task.read_descriptor(root, route["document_addresses"])
    occupied, dense_ids, counts = np.unique(owners, return_inverse=True, return_counts=True)
    require(np.array_equal(occupied, table["occupied"]) and np.array_equal(counts, table["counts"])
            and np.array_equal(table["starts"], np.r_[0, np.cumsum(counts[:-1])])
            and live.k8.digest(table["order"]) == ref["posting_order"]
            and np.array_equal(dense_ids[table["order"]], np.repeat(np.arange(len(counts)), counts)),
            "wrong postings")
    path = args.artifacts / "legacy-tmp" / f"semantic-anchor-replay-seed-{seed}.npz"
    with np.load(path) as raw:
        vectors = raw["prototype_vectors"]
    require(live.k8.digest(vectors) == ref["prototypes"] == bank["models"][1],
            "K8 prototype stream changed")
    offsets = np.r_[0, np.cumsum(np.minimum(counts, 8), dtype=np.int64)]
    require(offsets[-1] == len(vectors), "wrong K8 span")
    maxima = np.stack([np.maximum.reduceat(vectors @ q, offsets[:-1]) for q in queries])
    truth = bank["bank8_rows"][:, :KEEP]
    check = np.stack([front.ranked(row, occupied, KEEP) for row in maxima])
    scores = np.take_along_axis(maxima, truth, axis=1)
    require(np.array_equal(check, truth) and np.array_equal(scores, bank["bank8_values"][:, :KEEP]),
            "global K8 changed")
    centers = vectors[offsets[:-1]]
    require(np.array_equal(bank["bank1_rows"], np.stack([
        front.ranked(centers @ q, occupied, DEPTH) for q in queries])), "foreign K1 rows")
    result = {"global": (truth, scores)}
    result["centroid"] = local_orders(bank["bank1_rows"], maxima, occupied)
    require(np.array_equal(result["centroid"][0], bank["nested8_rows"][:, :KEEP])
            and np.array_equal(result["centroid"][1], bank["nested8_values"][:, :KEEP]),
            "centroid local scores differ from actual gathers")
    for label, rows in proposals(args, seed, route, queries, table, truth, saved):
        result[label] = local_orders(rows, maxima, occupied)
    # The archived centroid-initialized policy used different training sizes by seed.
    choice = live.one(saved[-1]["selection"]["models"], seed=seed, variant="centroid_initialized_id")
    result["selected_centroid_id"] = result[f"centroid_initialized_id-{choice['training_query_count']}"]
    require(len(result) == 20, "incomplete scheduler grid")
    weights = 1 / np.log2(np.arange(2, 12))
    stats = {}
    for label, (rows, scores) in result.items():
        overlap = [np.isin(row, target).mean() for row, target in zip(rows, truth, strict=True)]
        gain = [np.average(np.isin(ids, row), weights=weights) for ids, row in
                zip(dense_ids[teachers], rows, strict=True)]
        stats[label] = np.column_stack((overlap, gain))
    print(seed, "K8 overlaps verified", flush=True)
    return result, stats


def paired(data, held, teachers, tables, streams, stats, out):
    raw = {}
    report = {}
    for label in streams[0]:
        rows = []
        for j, p in enumerate(held):
            sources = [(arm[label][0][j], arm[label][1][j]) for arm in streams]
            pool, _, _ = front.fusion.fuse(tables, sources, 5000)
            quality = []
            for limit in (528, 5000):
                ids = pool[:limit]
                top = ids[front.ranked(data["documents"][ids] @ data["queries"][p],
                                       data["document_ids"][ids], 10)]
                quality.extend([np.isin(top, teachers[j]).sum(), *front.quality(data, p, top)])
            rows.append(quality)
        raw[label] = np.asarray(rows)
        raw[label + "_per_seed"] = np.stack([stat[label] for stat in stats])
        for i, stream in enumerate(streams):
            raw[f"{label}_{i}_rows"], raw[f"{label}_{i}_scores"] = stream[label]
        metrics = np.column_stack((raw[label + "_per_seed"].mean(axis=0), raw[label]))
        report[label] = {part: arr.mean(axis=0).tolist() for part, arr in
                         (("config", metrics[:76]), ("internal", metrics[76:]))}
    np.savez(out / "orders.npz", **raw)
    return report


def run(args):
    pins = read(live.NOTES / "r4-live-replay.receipt.json")["inputs_sha256"]
    manifest = live.frozen_width(args.width)
    scheduled = schedulers(args)
    data, held = live.dataset_and_split(args.artifacts / "legacy-tmp/native-ann-confirmation-v1")
    queries = data["queries"][held]
    with np.load(args.replay / "frontier/exact.npz") as reference:
        teachers = reference["top"]
    require(teachers.shape == (len(held), 10) and live.k8.digest(teachers) == pins["teacher"]
            and live.k8.digest(queries) == live.QUERY_SHA, "wrong queries or teacher")
    tables, streams, stats = [], [], []
    dataset = live.one(manifest["datasets"], id="de-1m")
    for seed in live.SEEDS:
        path = args.replay / f"native-live/{seed}/postings.npz"
        with np.load(path) as source:
            tables.append(dict(source))
        with np.load(args.replay / f"frontier/nested-{seed}.npz") as bank:
            orders, per_seed = measure(args, seed, task.route_entry(dataset, 16, seed),
                                       tables[-1], queries, teachers, dict(bank),
                                       live.one(pins["heads"], seed=seed), scheduled)
        streams.append(orders)
        stats.append(per_seed)
    args.out.mkdir(exist_ok=False)
    report = paired(data, held, teachers, tables, streams, stats, args.out)
    result = {"scope": "quality only, K8 → #410 postings → hard K → FP32, not #267",
              "fields": ["overlap_at_1024", "teacher_gain", "hits528", "ndcg528",
                         "mrr528", "hits5000", "ndcg5000", "mrr5000"],
              "source": live.sha(Path(__file__)), "orders": live.sha(args.out / "orders.npz"),
              "arms": report}
    (args.out / "comparison.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("width", "artifacts", "replay", "task", "listwise", "nonlinear", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    with threadpool_limits(limits=1):
        run(parser.parse_args())
