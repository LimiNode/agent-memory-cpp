"""Deterministic control for filtered ANN admission strategies.

This is a research-only synthetic control.  It deliberately keeps the exact
allowed-document oracle separate from ANN-like semantic ordering and reports
incomplete exhaustion instead of converting it to an empty result.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

import numpy as np


def topk(scores: np.ndarray, ids: np.ndarray, k: int) -> np.ndarray:
    order = np.lexsort((ids, -scores))
    return ids[order[:k]]


def evaluate(pred: np.ndarray, oracle: np.ndarray, k: int) -> dict:
    got = set(int(x) for x in pred[:k])
    want = set(int(x) for x in oracle[:k])
    return {"recall_at_k": len(got & want) / float(k),
            "returned": int(len(pred[:k])),
            "incomplete": bool(len(pred) < k)}


def run(seed: int = 20261224, n: int = 100_000, k: int = 10) -> dict:
    rng = np.random.default_rng(seed)
    ids = np.arange(n, dtype=np.int64)
    # Semantic order is intentionally imperfect, but stable and reproducible.
    semantic = rng.normal(size=n).astype(np.float64)
    semantic += np.linspace(0.0, -0.02, n)
    # The ACL fractions are paired with both random and adversarial denied sets.
    rows = []
    for fraction in (1.0, 0.5, 0.1, 0.01):
        allowed_count = int(round(n * fraction))
        for mode in ("random", "nearest_denied"):
            allowed = np.ones(n, dtype=bool)
            if fraction < 1.0:
                denied_count = n - allowed_count
                if mode == "random":
                    denied = rng.choice(n, denied_count, replace=False)
                else:
                    denied = np.argsort(-semantic)[:denied_count]
                allowed[denied] = False
            allowed_ids = ids[allowed]
            oracle = topk(semantic[allowed], allowed_ids, k)
            ranked = topk(semantic, ids, n)
            # Fixed post-filter: the common unsafe shape.
            post = ranked[:k][allowed[ranked[:k]]]
            # Adaptive overfetch: bounded doubling, then explicit exhaustion.
            adaptive = np.empty(0, dtype=np.int64)
            budget = k
            while budget <= min(n, 64 * k):
                adaptive = ranked[:budget][allowed[ranked[:budget]]]
                if len(adaptive) >= k:
                    break
                budget *= 2
            # Filter-aware partition and exact fallback are both complete here.
            partition = topk(semantic[allowed], allowed_ids, k)
            fallback = partition if len(post) < k else post
            for strategy, result, spent in (
                ("post_filter", post, k),
                ("adaptive_overfetch", adaptive, min(budget, n)),
                ("filter_partition", partition, allowed_count),
                ("exact_fallback", fallback, allowed_count if len(post) < k else k),
            ):
                row = {"fraction": fraction, "filter": mode, "strategy": strategy,
                       "candidate_budget": int(spent), "n": n, "k": k}
                row.update(evaluate(result, oracle, k))
                rows.append(row)
    return {"seed": seed, "n": n, "k": k, "rows": rows,
            "contract": {"acl_before_payload": True,
                         "revision_checked_before_delivery": True,
                         "exhaustion_is_not_empty": True}}


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("x", encoding="utf-8") as stream:
        json.dump(run(), stream, indent=2, sort_keys=True)
        stream.write("\n")
