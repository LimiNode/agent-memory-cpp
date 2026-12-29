#!/usr/bin/env python3
"""Replay Independent Audit B CODE-307 without changing the route or artifacts."""

import argparse
import json
import os
from pathlib import Path
import platform
import runpy
import time


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--require-fixed", action="store_true",
                        help="gate the fixed policy; still report any historical mismatch")
    args = parser.parse_args()
    # Set before NumPy loads its backend. These are requested limits, not an
    # assertion about effective thread counts on an arbitrary build.
    thread_policy = dict.fromkeys(("OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS",
                                   "MKL_NUM_THREADS", "BLIS_NUM_THREADS"), "1")
    os.environ.update(thread_policy)

    import numpy as np

    route = runpy.run_path(str(Path(__file__).with_name("run-prototype-ivf-route.py")))
    score = route["bounded_document_scores"]

    # Preserve the audit's PCG64 seed, normal draws, shape and singleton tail.
    rng = np.random.default_rng(3)
    dimensions = 384
    rows = 16_385
    documents = np.tile(rng.normal(size=dimensions).astype("<f4"), (rows, 1))
    queries = rng.normal(size=(1, dimensions)).astype("<f4")
    queries /= np.linalg.norm(queries, axis=1, keepdims=True)
    ids = np.arange(rows, dtype="<i4")
    if not np.all(documents == documents[0]):
        raise RuntimeError("identical-row control diverged")
    def probe(score_block):
        tiles = []
        for tile in (1, 8, 16_384):
            start = time.perf_counter()
            top, scores = score(documents, ids, queries[0], limit=2, chunk_rows=tile,
                                 score_block=score_block)
            elapsed = time.perf_counter() - start
            tiles.append({"chunk_rows": tile, "tail_rows": rows % tile, "top_ids": top.tolist(),
                          "fp32_score_bits": scores.astype("<f4", copy=False).view("<u4").tolist(),
                          "one_probe_seconds": elapsed})
        return tiles

    fixed_block = route["fixed_document_scores"]
    tiles = probe(None)
    fixed_tiles = probe(fixed_block)
    stream, work = route["build_candidate_stream"](
        documents, queries, np.array([[1.0]], dtype="<f4"), [ids.tolist()], 1, 1,
        max_postings_visited=rows, max_candidates_scored=rows)
    fixed_stream, fixed_work = route["build_candidate_stream"](
        documents, queries, np.array([[1.0]], dtype="<f4"), [ids.tolist()], 1, 1,
        max_postings_visited=rows, max_candidates_scored=rows, score_block=fixed_block)
    # Mathematical oracle: identical inputs tie, regardless of score value.
    expected_top2 = [0, 1]
    reference_bits = tiles[0]["fp32_score_bits"]
    stable = (all(t["top_ids"] == expected_top2 and t["fp32_score_bits"] == reference_bits for t in tiles)
              and len(set(reference_bits)) == 1 and stream.tolist() == [[0]])
    fixed_bits = fixed_tiles[0]["fp32_score_bits"]
    stable_fixed = (len(set(fixed_bits)) == 1 and fixed_stream.tolist() == [[0]] and fixed_work == work and
                    all(t["top_ids"] == expected_top2 and t["fp32_score_bits"] == fixed_bits for t in fixed_tiles))
    blas = np.show_config(mode="dicts").get("Build Dependencies", {}).get("blas", {})
    print(json.dumps({
        "status": "NOT_REPRODUCED" if stable else "OBSERVED_TILE_DEPENDENCE",
        "finding": "CODE-307",
        "python": platform.python_version(),
        "numpy": np.__version__,
        "blas": {key: blas.get(key, "unknown") for key in ("name", "version")},
        "requested_thread_policy": thread_policy,
        "reduction_policy": "FP32 row normalization and NumPy matmul; backend-dependent reduction",
        "tie_order": "descending computed score, ascending numeric ID",
        "dimensions": dimensions,
        "identical_rows": rows,
        "seed": 3,
        "oracle_top2": expected_top2,
        "tiles": tiles,
        "fixed_policy": "binary64 per-row pairwise dot and squared norm; round output to FP32",
        "fixed_policy_id": route["FIXED_DOCUMENT_REDUCTION"],
        "fixed_tiles": fixed_tiles,
        "fixed_control_pass": stable_fixed,
        "default_stream_top1": stream.tolist(),
        "default_stream_work": work,
        "fixed_stream_top1": fixed_stream.tolist(),
    }, indent=2, sort_keys=True))
    return 2 if not stable_fixed else int(not args.require_fixed and not stable)


if __name__ == "__main__":
    raise SystemExit(main())
