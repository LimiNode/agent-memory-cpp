#!/usr/bin/env python3
"""Replay the frozen candidate-local native TQ1+PQ8 gate through the static library.

No training, routing, qrels evaluation, persistence or production selection.
Only the selected THQ96/final64 rows are repacked; source artifacts are read-only.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import platform
import statistics
import struct
import subprocess
from pathlib import Path

EXPECTED = {
    "payload": "5b479224262413de885f9880d99cb046ea10e3c9051979b91b00621f8a31f0da",
    "thq": "0a0c825720bccef97a0fd1af5c7727671b5e0a79be09b643e0fcb558236e2b70",
    "queries": "abe14a8790bd488fc91b01b4b1d6ab664db1d2f2d69e67147ed8439f54c73191",
    "native_reference": "5a8aa8d4d1e497f4dea625c891a585df8153fdc6b575950a1c1b895d0aeaf591",
}
TOLERANCE = 1e-8


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ValueError(message)


def sha256(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def compare(scores: tuple[float, ...], reference: list[dict]) -> dict:
    require(len(scores) == len(reference) * 128, "score count mismatch")
    maximum_error = 0.0
    for query, row in enumerate(reference):
        actual = scores[query * 128:(query + 1) * 128]
        for lhs, rhs in zip(actual, row["tq1_pq8_scores"], strict=True):
            require(math.isfinite(lhs) and math.isfinite(rhs), "non-finite score")
            error = abs(lhs - rhs)
            require(error <= TOLERANCE, f"score mismatch at query {query}: {error}")
            maximum_error = max(maximum_error, error)
        ids = row["thq4_top128_ids"]
        ranked = sorted(zip(actual, ids, strict=True), key=lambda value: (-value[0], value[1]))
        require([value[1] for value in ranked[:10]] == row["tq1_pq8_top10_ids"],
                f"top10 mismatch at query {query}")
    return {"scores_compared": len(scores), "top10_exact_queries": len(reference),
            "maximum_absolute_error": maximum_error, "tolerance": TOLERANCE}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    for name in (*EXPECTED, "executable", "output_dir", "build_cache"):
        parser.add_argument("--" + name.replace("_", "-"), type=Path, required=True)
    args = parser.parse_args()
    hashes = {name: sha256(getattr(args, name)) for name in EXPECTED}
    require(hashes == EXPECTED, "frozen source digest mismatch")
    reference = [json.loads(line) for line in args.native_reference.read_text(encoding="utf-8").splitlines()]
    require(len(reference) == 152 and [row["query"] for row in reference] == list(range(152)),
            "expected the complete frozen 152-query gate")
    for row in reference:
        require(len(row["thq4_top128_ids"]) == len(set(row["thq4_top128_ids"])) == 128,
                "invalid shortlist")
        require(len(row["tq1_pq8_scores"]) == 128, "invalid reference score count")
    payload = args.payload.read_bytes()
    require(payload[:8] == b"AMTQP01\0", "invalid source payload")
    dimension, count, subspaces, flags = struct.unpack_from("<IIII", payload, 8)
    require((dimension, count, subspaces, flags) == (384, 18362, 8, 0), "invalid source layout")
    ids = struct.unpack_from(f"<{count}i", payload, 24)
    require(list(ids) == sorted(set(ids)), "source payload IDs are not unique/sorted")
    positions = {doc: index for index, doc in enumerate(ids)}
    signs = 24 + count * 4
    scales = signs + count * 48
    pq_codes = scales + count * 4
    norms = pq_codes + count * 8
    model = norms + count * 4
    require(len(payload) == model + 399360, "invalid source payload length")
    queries = args.queries.read_bytes()
    require(len(queries) >= 152 * 384 * 4, "truncated source queries")
    args.output_dir.mkdir(parents=True, exist_ok=True)
    replay_path = args.output_dir / "replay-input.bin"
    with replay_path.open("xb") as output, args.thq.open("rb") as thq:
        output.write(b"AMTQRP1\0" + struct.pack("<II", 152, 128) + payload[model:])
        for index, row in enumerate(reference):
            output.write(queries[index * 1536:(index + 1) * 1536])
            for doc in row["thq4_top128_ids"]:
                require(0 <= doc < 1_000_000 and doc in positions, "foreign candidate ID")
                thq.seek(doc * 96)
                base = thq.read(96)
                require(len(base) == 96, "truncated THQ row")
                output.write(base)
            for doc in row["thq4_top128_ids"]:
                position = positions[doc]
                output.write(payload[signs + position * 48:signs + (position + 1) * 48])
                output.write(payload[scales + position * 4:scales + (position + 1) * 4])
                output.write(payload[pq_codes + position * 8:pq_codes + (position + 1) * 8])
                output.write(payload[norms + position * 4:norms + (position + 1) * 4])
    score_path = args.output_dir / "scores.f64le"
    command = [str(args.executable.resolve()), str(replay_path.resolve()), str(score_path.resolve())]
    process = subprocess.run(command, capture_output=True, text=True, check=True)
    (args.output_dir / "native.stdout.json").write_text(process.stdout, encoding="utf-8")
    (args.output_dir / "native.stderr.txt").write_text(process.stderr, encoding="utf-8")
    timing = json.loads(process.stdout)
    require(timing["queries"] == 152 and timing["rows_per_query"] == 128, "runner shape mismatch")
    require(timing["model_identity"] == "5e3bda63290b51347f544764d9f98bc47d97e05b4ee09465a05315b4ceffba56",
            "frozen model/numerical profile identity mismatch")
    score_bytes = score_path.read_bytes()
    require(len(score_bytes) == 152 * 128 * 8, "invalid output byte count")
    scores = struct.unpack("<19456d", score_bytes)
    result = compare(scores, reference)
    # Comparator counterexamples are independent of the C++ implementation.
    controls = {}
    for name, value in (("score_delta", scores[0] + 1e-3), ("score_nan", math.nan)):
        corrupt = (value, *scores[1:])
        try:
            compare(corrupt, reference)
        except ValueError:
            controls[name] = "REJECTED"
        else:
            raise ValueError(f"mutation was accepted: {name}")
    source_dir = Path(__file__).resolve().parents[2]
    source_files = [Path("CMakeLists.txt"), Path("tests/CMakeLists.txt"),
                    Path(__file__).resolve().relative_to(source_dir),
                    Path("src/agent_memory/index/PackedTq1Pq8ScorerInternal.hpp"),
                    Path("src/agent_memory/index/PackedTq1Pq8ScorerInternal.cpp"),
                    Path("src/agent_memory/domain/Sha256.cpp"),
                    Path("tests/index/packed_tq1_pq8_scorer_test.cpp"),
                    Path("tests/index/packed_tq1_pq8_replay.cpp")]
    receipt = {"status": "EXECUTED_PASS", "scope": "historical candidate-local library port parity",
               "result": result, "mutation_controls": controls, "sources": hashes,
               "source_sha256": {str(path).replace("\\", "/"): sha256(source_dir / path) for path in source_files},
               "binary_sha256": sha256(args.executable), "build_cache_sha256": sha256(args.build_cache),
               "build_cache": str(args.build_cache.resolve()),
               "invocation": command, "platform": platform.platform(), "python": platform.python_version(),
               "model_identity": timing["model_identity"],
               "raw": {name: sha256(args.output_dir / name) for name in
                       ("replay-input.bin", "scores.f64le", "native.stdout.json", "native.stderr.txt")},
               "bytes": {"thq_per_row": 96, "final_per_row": 64, "shared_model": 399360,
                         "prepared_luts": 311296, "lookup_adds_per_row": 152},
               "timing_scope": "single warm-buffer pass; 152 exposed-query samples, independence not established, no stable tail claim",
               "model_admission_ms": timing["model_ms"],
               "timing_ms": {name: {"median": statistics.median(timing[name]),
                                     "p95_nearest_rank": sorted(timing[name])[144]}
                             for name in ("prepare_ms", "score_ms")},
               "production_default": "UNCHANGED", "persistence": "NOT_CHECKED",
               "fresh_quality": "NOT_CHECKED", "historical_r4": "NOT_CHECKED"}
    (args.output_dir / "receipt.json").write_text(json.dumps(receipt, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    print(json.dumps(result, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
