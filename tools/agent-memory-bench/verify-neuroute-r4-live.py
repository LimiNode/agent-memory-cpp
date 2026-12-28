#!/usr/bin/env python3
"""Check regenerated orders, fuse real full postings, and preserve the candidate streams."""

import argparse
import importlib.util
import itertools
from pathlib import Path
import time

import numpy as np


HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("live", HERE / "replay-neuroute-r4-live.py")
live = importlib.util.module_from_spec(spec)
spec.loader.exec_module(live)
read, verified, require, sha = live.read, live.verified, live.require, live.sha
SEEDS, DEPTHS = live.SEEDS, live.DEPTHS
BUDGET = 5000
pareto = live.load("run-r4-k1-seed-pareto")


def fuse(postings, streams, target):
    """Stable seed ties, then stable physical posting order; finish the last posting."""
    positions = [0] * len(streams)
    seen = set()
    selected, entries = [], 0
    while len(selected) < target:
        active = [i for i, (rows, _) in enumerate(streams) if positions[i] < len(rows)]
        require(active, "address budget exhausted before requested pool")
        stream = max(active, key=lambda i: (float(streams[i][1][positions[i]]), -i))
        address = streams[stream][0][positions[stream]]
        positions[stream] += 1
        table = postings[stream]
        start, size = int(table["starts"][address]), int(table["counts"][address])
        entries += size
        for doc in table["order"][start:start+size].tolist():
            if doc not in seen:
                selected.append(doc)
                seen.add(doc)
    return np.asarray(selected, dtype="<i4"), sum(positions), entries


def verify_layout(table, address, selected, offsets, width=32):
    """Independent dense grouping, representative prefix and corpus-order remainder."""
    occupied, dense, counts = np.unique(address, return_inverse=True, return_counts=True)
    require(np.array_equal(occupied, table["occupied"]) and
            np.array_equal(counts, table["counts"]) and
            np.array_equal(table["starts"], np.r_[0, np.cumsum(counts[:-1])]),
            "foreign address or population")
    size = np.minimum(counts, width)
    require(np.array_equal(offsets, np.r_[0, np.cumsum(size)]) and
            len(selected) == int(size.sum()), "FF32 anchor extents differ")
    order = table["order"]
    require(len(order) == len(address) and np.array_equal(np.sort(order), np.arange(len(order))),
            "posting permutation differs")
    rows = np.repeat(np.arange(len(counts)), counts)
    slot = np.arange(len(order)) - table["starts"][rows]
    prefix = slot < size[rows]
    require(np.array_equal(dense[order], rows) and np.array_equal(order[prefix], selected),
            "posting assignment or FF32 prefix differs")
    require(np.all((order[1:] > order[:-1]) | prefix[1:] | prefix[:-1]),
            "posting remainder is not in stable corpus order")
    return dense


def load_seed(folder, receipt, query_count, gate, anchor):
    layout = receipt["layout"]
    verified(folder / "coarse.i8", anchor["coarse_sha256"])
    verified(folder / "scale.f32", anchor["scale_sha256"])
    verified(folder / "ff32.u8", gate["store_sha256"])
    verified(folder / "queries.f32", live.QUERY_SHA)
    sizes = np.fromfile(verified(folder / "counts.u8", gate["counts_sha256"]), "u1")
    offsets = np.fromfile(folder / "offsets.u32", "<u4")
    require(np.array_equal(offsets, np.r_[0, np.cumsum(sizes[:-1])]) and
            int(sizes.sum()) == layout["representatives"] == gate["effective_representatives"],
            "wrong FF32 spans")
    with np.load(verified(folder / "postings.npz", layout["files"]["postings.npz"])) as source:
        postings = dict(source)
    counts, ids = postings["counts"], postings["order"]
    require(len(counts) == layout["rows"] and np.array_equal(sizes, np.minimum(counts, 32))
            and len(ids) == 1_000_000, "invalid full posting spans")
    require(receipt["order"] == anchor["order_sha256"], "regenerated native order is not exact")
    orders = pareto.read_orders(verified(folder / "ff32.order", anchor["order_sha256"]))
    for depth in DEPTHS:
        require(len(orders[depth]) == query_count, "wrong query count")
        for rows, scores in orders[depth]:
            require(rows.max() < len(counts) and np.isfinite(scores).all() and
                    np.array_equal(np.lexsort((rows, -scores)), np.arange(depth)),
                    "bad refined order")
    return postings, orders


def proof_model(args, records, r, route):
    seed = r["seed"]
    path = live.k8.width.model_path(args.width / "models", 16, seed)
    verified(path, route["model_sha256"])
    if records["historical_checkpoint"] is True:
        require(args.trained is None and r["model"] == r["original_model"], "wrong original model")
        return
    require(records["historical_checkpoint"] is False and args.trained is not None, "missing refit")
    trained = live.k8.width.model_path(args.trained, 16, seed)
    verified(trained, r["model"])
    live.load("measure-neuroute-k8").same_checkpoint(path, trained)


def verify_teacher_addresses(teacher, evidence, seeds, streams, inverse):
    for seed, (order, _) in zip(seeds, streams, strict=True):
        positions = np.full(1 << 16, -1, dtype=np.int32)
        positions[order] = np.arange(len(order))
        for doc, proof in zip(teacher, evidence, strict=True):
            address = int(inverse[seed][doc])
            rank = int(positions[address])
            saved = live.one(proof["seeds"], seed=seed)
            require(saved["address"] == address and saved["in_coarse_A"] is (rank >= 0)
                    and saved["k16_rank_in_A"] == (rank if rank >= 0 else None),
                    "teacher address/rank mismatch")


def verify(args):
    legacy = args.artifacts / "legacy"
    compact = read(live.NOTES / "2026-09-15-r4-k1-seed-pareto.receipt.json")
    frozen = read(verified(legacy / "r4-k1-seed-pareto-raw/pareto.raw.json", compact["raw_output_sha256"]))
    ref = {(tuple(row["seeds"]), row["addresses_refined_per_seed"], row["query"]): row
           for row in frozen["rows"]}
    require(len(ref) == len(frozen["rows"]) == 2128, "wrong historical query grid")
    joined = legacy / "r4-fused-candidate-materialization-raw"
    payload = read(verified(joined / "candidate-fused.receipt.json",
                            "92b346a529311d75dea9b88a9cb8b9d0aea803c7ed1b0b864b592e1acc81cba8"))
    flat = np.memmap(verified(joined / "candidate-fused-flat.bin", payload["flat_file"]["sha256"]),
                     dtype=np.dtype([("id", "<i4"), ("code", "u1", 144)]), mode="r").reshape(152, BUDGET)
    records = read(args.run / "orders.json")
    verified(args.native, records["native"])
    native = read(verified(legacy / "r4-k1-aosoa-cascade-raw/cascade-corrected.receipt.json",
                           compact["native_receipt_sha256"]))
    require([r["seed"] for r in records["seeds"]] == list(SEEDS), "partial seed set")
    data, held = live.dataset_and_split(args.artifacts / "legacy-tmp/native-ann-confirmation-v1")
    require(records["query_rows"] == held and live.k8.digest(data["queries"][held]) ==
            records["queries"] == live.QUERY_SHA and records["documents"] ==
            data["document_vectors_sha256"], "wrong corpus or query split")
    manifest = live.frozen_width(args.width)
    gates = live.ff_gate(args.artifacts)
    dataset = live.one(manifest["datasets"], id="de-1m")
    postings, orders, inverse = {}, {}, {}
    for r in records["seeds"]:
        seed = r["seed"]
        anchor = live.one(native["native_outputs"], seed=seed, layout="aosoa_avx2", lanes=32)
        route = live.one(dataset["routes"], width=16, seed=seed)
        proof_model(args, records, r, route)
        require(records["manifest"] == live.MANIFEST and
                r["original_model"] == route["model_sha256"] and
                r["addresses"] == route["document_addresses"]["sha256"] and
                r["threshold_matches"] and r["different"] == 0, "source identity differs")
        gate = live.one(gates, seed=seed, k=32)
        table, orders[seed] = load_seed(args.run / str(seed), r, 152, gate, anchor)
        path = args.width / "materialized/de-1m" / route["id"] / "document-addresses.u32le"
        addresses = np.fromfile(verified(path, r["addresses"]), "<u4")
        with np.load(args.artifacts / "legacy-tmp" / f"semantic-anchor-replay-seed-{seed}.npz") as source:
            inverse[seed] = verify_layout(table, addresses, source["centroid_documents"],
                                          source["centroid_offsets"])
        postings[seed] = table
    anchors = args.artifacts / "legacy-tmp/semantic-anchor-replay-seed-2026082701.npz"
    with np.load(anchors) as archive:
        teachers = archive["target_documents"]
    require(live.k8.digest(teachers) == "bbb2e1b0010cf57eace33251d6844528eac54e9d699f8a9210c1128685e8594d",
            "wrong exact teacher stream")
    summary, streams, checked = [], {}, 0
    for n in (1, 2, 3):
        for seeds in itertools.combinations(SEEDS, n):
            tables = [postings[seed] for seed in seeds]
            for depth in DEPTHS:
                rows, counts, timings, hits = [], [], [], []
                for i, teacher in enumerate(teachers):
                    wanted = ref[seeds, depth, i]
                    sources = [orders[seed][depth][i] for seed in seeds]
                    started = time.perf_counter_ns()
                    ids, touched, entries = fuse(tables, sources, BUDGET)
                    timings.append((time.perf_counter_ns() - started) / 1e6)
                    require((len(ids), touched, entries) == (wanted["candidate_count"],
                            wanted["postings_touched"], wanted["posting_entries_touched"]),
                            f"work mismatch: {seeds}/{depth}/{i}")
                    ranks = {int(doc): pos for pos, doc in enumerate(ids.tolist())}
                    evidence = wanted["teacher_provenance"]
                    verify_teacher_addresses(teacher, evidence, seeds, sources, inverse)
                    require([p["teacher_id"] for p in evidence] == teacher.tolist() and
                            [p["candidate_entry_rank"] for p in evidence] ==
                            [ranks.get(int(doc)) for doc in teacher], "teacher rank mismatch")
                    hits.append(sum(int(doc) in ranks for doc in teacher))
                    require(hits[-1] / 10 == wanted["teacher_recall"], "teacher retention mismatch")
                    checked += 1
                    if seeds == SEEDS:
                        if depth == 8192:
                            require(np.array_equal(ids[:BUDGET], flat[i]["id"]), "fused prefix differs")
                        rows.append(ids)
                    counts.append(len(ids))
                summary.append({"seeds": seeds, "A": depth, "candidates": sum(counts),
                                "teacher_hits": sum(hits), "recall": sum(hits) / 1520,
                                "python_fusion_p50_ms": float(np.median(timings)),
                                "python_fusion_p95_ms": float(np.percentile(timings, 95))})
                if rows:
                    streams[f"offsets_{depth}"] = np.r_[0, np.cumsum(counts)]
                    streams[f"ids_{depth}"] = np.concatenate(rows)
    rebound = legacy / "canonical-thq4-rebound-candidate-v1"
    proof = read(verified(rebound / "candidate-canonical.receipt.json",
                          "7128cc29c60343fadfa178751ed5f6bab7bf8b3b83e91abaad36be3710346fd3"))
    full = np.memmap(verified(rebound / "candidate-canonical-flat.bin", proof["flat_file"]["sha256"]),
                     dtype=np.dtype([("id", "<i4"), ("code", "u1", 96)]), mode="r")
    ordinal = np.memmap(verified(legacy / "canonical-thq4-table-v1/thq4-document-codes.u8",
                                 proof["canonical_thq4_sha256"]), dtype="u1", mode="r").reshape(-1, 96)
    segments = read(verified(rebound / "candidate-canonical.raw.json", proof["raw_sha256"]))["rows"]
    require(np.array_equal(streams["ids_8192"], full["id"]) and
            np.array_equal(np.diff(streams["offsets_8192"]), [r["candidate_count"] for r in segments]),
            "canonical overshoot or order differs")
    for batch in np.array_split(full, 64):
        require(np.array_equal(batch["code"], ordinal[batch["id"]]), "canonical ordinal bytes differ")
    streams.update(teachers=teachers, held=records["query_rows"])
    dest = args.run / "candidates.npz"
    require(not args.check_only or dest.is_file(), "missing stream for read-only check")
    if dest.exists():
        with np.load(dest) as prior:
            require(sorted(prior.files) == sorted(streams) and
                    all(prior[k].dtype == np.asarray(v).dtype and np.array_equal(prior[k], v)
                        for k, v in streams.items()), "stream drift")
    else:
        np.savez(dest, **streams)
    report = {"live_historical_route_replayed": True, "activation": False,
              "original_checkpoint_file": records["historical_checkpoint"],
              "stream_shas": {name: live.k8.digest(data) for name, data in streams.items()},
              "native": records["native"], "replay_source": records["runner"],
              "scope": "exact native orders and work/teacher ranks; full fused IDs anchored at A8192",
              "canonical_a8192_ids_checked": len(full), "canonical_thq4": proof["canonical_thq4_sha256"],
              "runner": sha(Path(__file__)), "input": sha(args.run / "orders.json"),
              "candidates": sha(args.run / "candidates.npz"), "prefix_ids_checked": 152 * BUDGET,
              "rows_verified": checked, "summary": summary}
    if not args.check_only:
        with (args.run / "verified.json").open("xb") as out:
            out.write(live.k8.width.canonical(report))
    print(summary[-2:])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--artifacts", type=Path, required=True)
    parser.add_argument("--width", type=Path, required=True)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--trained", type=Path)
    parser.add_argument("--check-only", action="store_true", help="compare saved candidate streams")
    parser.add_argument("--run", type=Path, required=True)
    verify(parser.parse_args())
