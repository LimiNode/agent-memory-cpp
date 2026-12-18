#!/usr/bin/env python3
"""Verify immutable #407/#410 inputs; optionally rerun only the native address stage."""
from __future__ import annotations

import argparse
import hashlib
import itertools
import json
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
NOTES = ROOT / "guides" / "experiments"
SEEDS = (2026082701, 2026082702, 2026082703)
DEPTHS = (8192, 16384)
QUERIES, DOCUMENTS, DIMENSIONS = 152, 1_000_000, 384
BUDGET = 5000


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def check(path, digest, size=None):
    require(size is None or path.stat().st_size == size, f"size mismatch: {path}")
    require(sha(path) == digest, f"SHA-256 mismatch: {path}")
    return path


def load(path):
    return json.loads(path.read_text(encoding="utf-8"))


def validate_orders(path, rows):
    require(path.stat().st_size == 28 + QUERIES * sum(DEPTHS) * 8, "wrong CR01 extent")
    with path.open("rb") as f:
        require(struct.unpack("<7I", f.read(28)) == (0x314F5243, 1, QUERIES, 2, 1, *DEPTHS),
                "wrong CR01 header")
    layout = np.dtype([("row", "<u4"), ("score", "<f4")])
    orders = np.memmap(path, mode="r", offset=28, dtype=layout, shape=(QUERIES, sum(DEPTHS)))
    for query in orders:
        for arr in (query[:DEPTHS[0]], query[DEPTHS[0]:]):
            ids, scores = arr["row"], arr["score"]
            require(np.all(ids < rows) and np.unique(ids).size == len(arr),
                    "out-of-range or duplicate address in frozen order")
            require(np.all(np.isfinite(scores)) and np.all(scores[:-1] >= scores[1:]) and
                    np.all((scores[:-1] != scores[1:]) | (ids[:-1] < ids[1:])),
                    "nonfinite or misordered frozen score")
    return orders


def verify_returned_stream(stream_rows, candidates, pareto, teachers, thq_codes):
    require(len(stream_rows) == QUERIES, "fused stream query count differs")
    offset = omitted = omitted_teachers = 0
    for q, row in enumerate(stream_rows):
        require(row["query"] == q, "fused query IDs are out of sequence")
        n = row["candidate_count"]
        end = offset + n
        ids = candidates[offset:end]["id"]
        require(len(ids) == n and np.all(ids >= 0) and np.all(ids < DOCUMENTS)
                and len(np.unique(ids)) == n, "invalid fused candidate ID window")
        require(np.array_equal(candidates[offset:end]["code"], thq_codes[ids]),
                "fused record's THQ code does not match the document ordinal")
        ref = pareto[(SEEDS, DEPTHS[0], q)]
        require(n == BUDGET and n <= ref["candidate_count"],
                "recovered storage fixture is not the fixed-5k prefix")
        omitted += ref["candidate_count"] - n
        for name in ("postings_touched", "posting_entries_touched"):
            require(row[name] == ref[name], f"fused work differs from #410: {q}/{name}")
        rank = {int(doc): i for i, doc in enumerate(ids)}
        for doc, recorded in zip(teachers[q], ref["teacher_provenance"], strict=True):
            entry = recorded["candidate_entry_rank"]
            expected = entry if entry is not None and entry < n else None
            omitted_teachers += int(entry is not None and entry >= n)
            require(int(doc) == recorded["teacher_id"] and
                    rank.get(int(doc)) == expected,
                    f"fused teacher entry differs from #410: {q}")
        offset = end
    require(offset == len(candidates), "unconsumed fused payload")
    return offset, omitted, omitted_teachers


def int8_rows(originals):
    scales = np.max(np.abs(originals), axis=1).astype(np.float32) / 127
    scales[scales == 0] = 1.0
    records = np.empty((len(originals), DIMENSIONS + 4), dtype=np.uint8)
    quantized = np.clip(np.rint(originals / scales[:, None]), -127, 127).astype(np.int16)
    records[:, :DIMENSIONS] = (quantized + 127).astype(np.uint8)
    records[:, DIMENSIONS:] = scales.astype("<f4", copy=False).view(np.uint8).reshape(-1, 4)
    return records


def native_order(binary, directory, coarse, scales, count, queries):
    store, order = directory / "ff32", directory / "order.bin"
    subprocess.run([binary, "--benchmark-coarse-refine-int8-layout", coarse, str(count), store,
                    str(store.stat().st_size // (DIMENSIONS + 4)), directory / "offsets",
                    directory / "counts", queries, ",".join(map(str, DEPTHS)), "1",
                    directory / "native.json", order, scales, "32", "aosoa_avx2"],
                   check=True, stdout=subprocess.DEVNULL, timeout=1800)
    return order


def replay_orders(roots, binary, target, native):
    """Run the pinned #407 executable only after verifying all input bytes."""
    coarse = roots / "legacy/r4-k1-simd-layout-raw/materialized"
    queries = roots / "legacy/fidelity-heavy-batch-v1/inputs/queries.f32"
    layouts = load(check(coarse / "manifest.json", native["coarse_layout_manifest_sha256"]))
    hashes = {}
    for seed, source, expected in zip(SEEDS, layouts["seeds"], native["native_outputs"], strict=True):
        require(seed == source["seed"] == expected["seed"], "replay identity")
        layer = next(x for x in source["layouts"] if x["id"] == "aosoa32_int8")
        directory = target / str(seed)
        order = native_order(binary, directory, coarse / layer["file"],
                             coarse / source["scale_file"], source["rows"], queries)
        check(order, expected["order_sha256"], expected["order_bytes"])
        hashes[seed] = expected["order_sha256"]
        print(f"seed {seed}: exact order {hashes[seed]}", file=sys.stderr, flush=True)
    return {"binary": sha(binary), "orders": hashes}


def verify_representatives(roots, native, mean_manifest_sha, stage_rows, documents, queries, scratch=None):
    root = roots / "legacy" / "r4-representative-hnsw-control-raw"
    hnsw = load(root / "hnsw.receipt.json")
    require(hnsw["prefix_k"] == 16 and
            hnsw["r4_codec_manifest_sha256"] == native["r4_codec_manifest_sha256"] and
            hnsw["r4_layout_manifest_sha256"] == native["r4_layout_manifest_sha256"],
            "K16 auxiliary manifest lineage differs")
    matrix_path = check(root / "representatives-k16.f32le",
                        "6adf653eb18491fae73e5564a2ccc4aee89f182bd6818796e746870bd4315e74",
                        hnsw["representatives"] * DIMENSIONS * 4)
    matrix = np.memmap(matrix_path, mode="r", dtype="<f4", shape=(hnsw["representatives"], DIMENSIONS))
    fp32 = np.memmap(documents, mode="r", dtype="<f4", shape=(DOCUMENTS, DIMENSIONS))
    coarse_root = roots / "legacy" / "r4-k1-native-coarse-raw"
    coarse = load(check(coarse_root / "coarse-manifest.json", mean_manifest_sha))
    require(coarse["codec_manifest_sha256"] == native["r4_codec_manifest_sha256"],
            "K1 mean control has a different K16 source")
    gate = load(check(roots / "legacy" / "r4-full-native-route-raw" / "full-gate.receipt.json",
                      "2b749fefc903c3e5632aa955966a41ebe6d5cca8a1647ca30134bb09941ed9bb"))
    require(gate["r4_codec_manifest_sha256"] == native["r4_codec_manifest_sha256"],
            "separate full-address K control used a different representative store")
    start = compared = checked_work = 0
    distinguishing_example = None
    counts_by_seed = {}
    for (seed, count, sample, order), mean in zip(stage_rows, coarse["seeds"], strict=True):
        require(seed == mean["seed"] and count == mean["rows"], "K1 mean row identity differs")
        prefix = roots / "legacy-tmp" / f"semantic-anchor-replay-seed-{seed}"
        meta = load(prefix.with_suffix(".manifest.json"))
        require(meta["seed"] == seed and
                meta["layout_manifest_sha256"] == native["r4_layout_manifest_sha256"],
                "semantic-anchor archive identifies a different layout")
        with np.load(prefix.with_suffix(".npz"), allow_pickle=False) as archive:
            offsets = archive["centroid_offsets"]
            ids = archive["centroid_documents"]
            require(archive["queries"].tobytes() == queries, "semantic-anchor query bytes differ")
            require(len(offsets) == count + 1 and offsets[0] == 0 and
                    offsets[-1] == len(ids) == sample["store_rows"] and
                    np.all((np.diff(offsets) >= 1) & (np.diff(offsets) <= 32)) and
                    np.all((ids >= 0) & (ids < DOCUMENTS)) and len(np.unique(ids)) == len(ids),
                    "invalid FF32 representative archive extent")
            member_counts = np.diff(offsets)
            require(hashlib.sha256(member_counts.astype("u1").tobytes()).hexdigest() ==
                    mean["source_counts_sha256"] and
                    hashlib.sha256(offsets[:-1].astype("<u4").tobytes()).hexdigest() ==
                    mean["source_offsets_sha256"], "reconstructed FF32 count/offset hashes differ")
            clipped = np.minimum(member_counts, 16)
            if scratch:
                work = scratch / str(seed)
                work.mkdir()
                offsets[:-1].astype("<u4").tofile(work / "offsets")
                member_counts.astype("u1").tofile(work / "counts")
                store = np.memmap(work / "ff32", mode="w+", dtype="u1",
                                  shape=(len(ids), DIMENSIONS + 4))
            sample_keys = set()
            for record in sample["samples"]:
                q, a = record["query"], record["addresses_refined"]
                require(0 <= q < QUERIES and a in DEPTHS and (q, a) not in sample_keys,
                        "wrong representative work sample identity")
                sample_keys.add((q, a))
                lo, hi = (0, DEPTHS[0]) if a == DEPTHS[0] else (DEPTHS[0], sum(DEPTHS))
                rows = order[q, lo:hi]["row"]
                full, k16 = int(member_counts[rows].sum()), int(clipped[rows].sum())
                chosen = record["representatives_scored"]
                require(chosen == full and chosen != k16, "#407 is not the expected FF32 refine")
                checked_work += 1
                if distinguishing_example is None:
                    distinguishing_example = {"seed": seed, "query": q, "A": a,
                                               "reported": chosen, "cap16": k16}
            require(len(sample_keys) == QUERIES * len(DEPTHS), "missing representative work sample")
            clipped_offsets = np.concatenate(([0], np.cumsum(clipped)))
            rebuilt_ff32 = hashlib.sha256()
            rebuilt_int8 = hashlib.sha256()
            rebuilt_mean = hashlib.sha256()
            for first in range(0, count, 1024):
                last = min(first + 1024, count)
                originals = fp32[ids[offsets[first]:offsets[last]]]
                rebuilt_ff32.update(originals.tobytes())
                records = int8_rows(originals)
                rebuilt_int8.update(records.tobytes())
                if scratch:
                    store[offsets[first]:offsets[last]] = records
                positions = np.concatenate([
                    np.arange(offsets[i] - offsets[first], offsets[i] - offsets[first] + clipped[i])
                    for i in range(first, last)])
                begin, end = clipped_offsets[first], clipped_offsets[last]
                boundaries = clipped_offsets[first:last] - begin
                vectors = matrix[start + begin:start + end]
                require(vectors.tobytes() == originals[positions].tobytes(),
                        "K16 matrix differs from the frozen canonical representative IDs")
                compared += end - begin
                values = np.add.reduceat(vectors, boundaries, axis=0) / clipped[first:last, None]
                rebuilt_mean.update(values.astype("<f4").tobytes())
            require(rebuilt_ff32.hexdigest() == mean["source_fp32_sha256"],
                    "FF32 canonical reconstruction does not reproduce the historical bytes")
            int8_hashes = {r["store_sha256"] for r in gate["native_receipts"] if r["seed"] == seed}
            require(int8_hashes == {rebuilt_int8.hexdigest()}, "reconstructed FF32 INT8 store SHA differs")
            if scratch:
                store.flush()
                del store
                check(work / "ff32", rebuilt_int8.hexdigest())
                check(work / "counts", mean["source_counts_sha256"])
                check(work / "offsets", mean["source_offsets_sha256"])
            check(coarse_root / mean["file"], mean["sha256"], count * DIMENSIONS * 4)
            require(rebuilt_mean.hexdigest() == mean["sha256"],
                    "K1 mean reconstruction does not reproduce the historical bytes")
            start += int(clipped.sum())
            counts_by_seed[str(seed)] = int(clipped.sum())
    require(start == hnsw["representatives"], "K16 matrix extent differs")
    return counts_by_seed, compared, checked_work, distinguishing_example


def audit(roots, binary=None, scratch=None):
    require(bool(binary) == bool(scratch), "provide both replay binary and a fresh scratch directory")
    if scratch:
        require(binary.is_file(), "missing #407 binary")
        scratch.mkdir()
    compact = load(NOTES / "2026-09-15-r4-k1-seed-pareto.receipt.json")
    lineage = load(NOTES / "2026-09-24-canonical-query-lineage.receipt.json")
    legacy = roots / "legacy"
    outputs = legacy / "r4-k1-aosoa-cascade-raw"
    native = load(check(outputs / "cascade-corrected.receipt.json", compact["native_receipt_sha256"]))
    native_raw = native["raw_output"]
    cascade = load(check(outputs / "cascade-corrected.raw.json", native_raw["sha256"],
                         native_raw["bytes"]))["rows"]
    require(len(cascade) == native_raw["rows"] == QUERIES * len(DEPTHS) * 4,
            "wrong #407 raw row count")
    pareto_dir = legacy / "r4-k1-seed-pareto-raw"
    report = load(check(pareto_dir / "pareto.receipt.json", compact["raw_receipt_sha256"]))
    pareto_raw = load(check(pareto_dir / "pareto.raw.json", compact["raw_output_sha256"],
                            report["raw_output"]["bytes"]))["rows"]
    require(len(pareto_raw) == compact["rows"] == 7 * len(DEPTHS) * QUERIES,
            "wrong #410 raw row count")

    k1_dir = legacy / "r4-k1-simd-layout-raw" / "materialized"
    k1 = load(check(k1_dir / "manifest.json", native["coarse_layout_manifest_sha256"]))
    quantized_k1 = load(check(legacy / "r4-k1-coarse-int8-raw" / "coarse-int8-manifest.json",
                              k1["source_manifest_sha256"]))
    require(tuple(row["seed"] for row in k1["seeds"]) == SEEDS, "wrong K1 seed order")
    orders = {}
    representative_rows = []
    for sidecar, source, recovered in zip(native["native_outputs"], k1["seeds"],
                                           report["native_bindings"], strict=True):
        seed, rows = source["seed"], source["rows"]
        coarse = next(x for x in source["layouts"] if x["id"] == "aosoa32_int8")
        require(sidecar["seed"] == seed == recovered["seed"] and
                sidecar["order_sha256"] == recovered["sha256"] and
                sidecar["coarse_sha256"] == coarse["sha256"] and
                sidecar["scale_sha256"] == source["scale_sha256"], "sidecar lineage differs")
        check(k1_dir / coarse["file"], coarse["sha256"], ((rows + 31) // 32) * 32 * DIMENSIONS)
        scale = np.fromfile(check(k1_dir / source["scale_file"], source["scale_sha256"],
                                  DIMENSIONS * 4), dtype="<f4")
        require(np.all(np.isfinite(scale)) and np.all(scale > 0), "invalid K1 scale")
        prefix = outputs / "work" / f"aosoa_avx2-32-seed-{seed}"
        native_sample = load(check(prefix.with_suffix(".native.json"), sidecar["result_sha256"],
                                   sidecar["result_bytes"]))
        require(native_sample["coarse_rows"] == rows, "native coarse row count differs")
        order = check(prefix.with_suffix(".order.bin"), sidecar["order_sha256"], sidecar["order_bytes"])
        orders[seed] = validate_orders(order, rows)
        representative_rows.append((seed, rows, native_sample, orders[seed]))

    inputs = legacy / "fidelity-heavy-batch-v1" / "inputs"
    teachers = np.fromfile(check(inputs / "teacher-ids.i8", lineage["legacy"]["teacher_ids_sha256"],
                                 QUERIES * 10 * 8), dtype="<i8").reshape(QUERIES, 10)
    queries = check(inputs / "queries.f32", lineage["legacy"]["query_vectors_sha256"],
                    QUERIES * DIMENSIONS * 4).read_bytes()
    canonical = roots / "legacy-tmp" / "native-ann-confirmation-v1" / "de-1m" / "e5"
    manifest = load(check(canonical / "manifest.json", lineage["canonical"]["manifest_sha256"]))
    for role in ("evaluation_document_vectors", "evaluation_document_ids", "evaluation_query_ids",
                 "evaluation_query_vectors", "evaluation_qrels"):
        row = manifest["outputs"][role]
        check(canonical / Path(row["path"]).name, row["sha256"], row.get("bytes"))
    width = DIMENSIONS * 4
    canonical_queries = (canonical / "evaluation-query-vectors.f32").read_bytes()
    indices = lineage["mapping"]["ordered_canonical_row_by_legacy_row"]
    require(len(set(indices)) == QUERIES and
            all(0 <= n < lineage["canonical"]["query_count"] for n in indices) and
            queries == b"".join(canonical_queries[n * width:(n + 1) * width] for n in indices),
            "canonical query row bytes differ")
    for file, field in (("qrel-ids.i8", "qrel_ids_sha256"), ("qrel-scores.f32", "qrel_scores_sha256")):
        check(inputs / file, lineage["legacy"][field])
    k16_counts, k16_rows, work_rows, work_example = verify_representatives(
        roots, native, quantized_k1["source_manifest_sha256"], representative_rows,
        canonical / "evaluation-document-vectors.f32", queries, scratch)

    expected_cells = {(subset, a, q) for width in range(1, 4)
                      for subset in itertools.combinations(SEEDS, width)
                      for a in DEPTHS for q in range(QUERIES)}
    by_id = {}
    for row in pareto_raw:
        subset, a, q = tuple(row["seeds"]), row["addresses_refined_per_seed"], row["query"]
        key = subset, a, q
        require(key in expected_cells and key not in by_id, "missing or repeated #410 experiment cell")
        by_id[key] = row
        hits = 0
        for doc, item in zip(teachers[q], row["teacher_provenance"], strict=True):
            require(item["teacher_id"] == doc and 0 <= doc < DOCUMENTS, "teacher ID mismatch")
            hits += int(item["hit"])
            start = 0 if a == DEPTHS[0] else DEPTHS[0]
            for seed, location in zip(subset, item["seeds"], strict=True):
                matches = np.flatnonzero(orders[seed][q, start:start+a]["row"] == location["address"])
                rank = int(matches[0]) if matches.size else None
                require(seed == location["seed"] and rank == location["k16_rank_in_A"] and
                        location["in_coarse_A"] == (rank is not None), "teacher address rank mismatch")
        require(hits / 10 == row["teacher_recall"], "teacher survival value mismatch")
    require(by_id.keys() == expected_cells, "incomplete #410 grid")

    for row in cascade:
        if row["requested_candidate_budget"] == BUDGET:
            ref = by_id[(SEEDS, row["addresses_refined_per_seed"], row["query"])]
            require(row["candidate_count"] == ref["candidate_count"] and
                    row["candidate_teacher_recall"] == ref["teacher_recall"],
                    "#407 and #410 5k outcomes disagree")

    fused = legacy / "r4-fused-candidate-materialization-raw"
    frozen = load(check(fused / "candidate-fused.receipt.json",
                        "92b346a529311d75dea9b88a9cb8b9d0aea803c7ed1b0b864b592e1acc81cba8"))
    require(frozen["native_receipt_sha256"] == compact["native_receipt_sha256"] and
            frozen["layout_manifest_sha256"] == compact["r4_layout_manifest_sha256"] and
            frozen["thq_manifest_sha256"] == compact["thq_manifest_sha256"],
            "fused stream does not share #407/#410 lineage")
    stream_rows = load(check(fused / "candidate-fused.raw.json", frozen["raw_sha256"]))["rows"]
    payload = frozen["flat_file"]
    candidates = np.memmap(check(fused / "candidate-fused-flat.bin", payload["sha256"], payload["bytes"]),
                           mode="r", dtype=np.dtype([("id", "<i4"), ("code", "u1", 144)]))
    thq_dir = roots / "legacy-tmp" / "thq-full-scan-v1"
    thq = load(check(thq_dir / "manifest.json",
                     "683f9ed47c9904a149c95916f0870d6a47b673511cd058e97746d61098886b08"))
    for component in ("document_codes", "thresholds", "query_codes"):
        item = thq["outputs"][component]
        check(thq_dir / Path(item["path"]).name, item["sha256"], item["bytes"])
    codes = np.memmap(thq_dir / "thq4-document-codes.u8", mode="r", dtype="u1", shape=(DOCUMENTS, 144))
    stream_count, omitted, omitted_teachers = verify_returned_stream(
        stream_rows, candidates, by_id, teachers, codes)
    result = {
        "status": "PASS_RECOVERED_FROZEN_EVIDENCE",
        "production_activation": False,
        "live_historical_route_replayed": False,
        "canonical_query_rows_matched": len(indices),
        "native_order_files": len(orders),
        "k16_auxiliary_rows_by_seed": k16_counts,
        "k16_rows_verified_against_fp32": int(k16_rows),
        "ff32_tables_reconstructed_exactly": len(k16_counts),
        "ff32_int8_tables_reconstructed_exactly": len(k16_counts),
        "native_refine_cap": 32,
        "native_refine_work_rows_matching_ff32_not_k16": work_rows,
        "native_refine_work_example": work_example,
        "k1_mean_tables_reconstructed_exactly": len(k16_counts),
        "cascade_raw_rows": len(cascade),
        "pareto_raw_rows": len(by_id),
        "fused_a8192_queries": len(stream_rows),
        "fused_a8192_candidate_occurrences": stream_count,
        "fused_a8192_omitted_overshoot_occurrences": omitted,
        "fused_a8192_omitted_teacher_occurrences": omitted_teachers,
        "all_seed_teacher_survival": {
            str(a): sum(by_id[(SEEDS, a, q)]["teacher_recall"] for q in range(QUERIES)) / QUERIES
            for a in DEPTHS
        },
    }
    if scratch:
        result["replayed_address_stage"] = replay_orders(roots, binary.resolve(), scratch, native)
        with (scratch / "receipt.json").open("x", encoding="utf-8") as file:
            json.dump(result, file, indent=2, allow_nan=False)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--artifacts", type=Path, required=True, help="directory with legacy and legacy-tmp")
    parser.add_argument("--replay-binary", type=Path, help="trusted #407 C++ AVX2 executable")
    parser.add_argument("--scratch", type=Path, help="new directory for replay files outside the archive")
    args = parser.parse_args()
    try:
        print(json.dumps(audit(args.artifacts, args.replay_binary, args.scratch), indent=2, sort_keys=True))
    except (OSError, ValueError, KeyError) as error:
        raise SystemExit(f"audit-r4-historical-recovery: {error}")
