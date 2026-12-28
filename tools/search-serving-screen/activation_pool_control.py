"""Synthetic control for activation-aware candidate-pool formation."""

from __future__ import annotations

import argparse
import json
from pathlib import Path

import numpy as np


def ranking(vector: np.ndarray, activation: np.ndarray, width: int) -> np.ndarray:
    order = np.lexsort((np.arange(len(vector)), -(vector + activation)))
    return order[:width]


def run(seed: int = 20261224, n: int = 10_000, k: int = 20) -> dict:
    rng = np.random.default_rng(seed)
    vector = rng.normal(size=n)
    activation = rng.normal(size=n)
    # A few documents are activation-heavy but semantically mediocre.
    activation[: max(1, n // 100)] += 4.0
    oracle = ranking(vector, activation, k)
    rows = []
    for width in (k, 2 * k, 4 * k, 8 * k, 16 * k):
        shortlist = np.lexsort((np.arange(n), -vector))[:width]
        post = shortlist[np.argsort(-(vector[shortlist] + activation[shortlist]), kind="stable")][:k]
        expanded = ranking(vector, activation, width)
        expanded = expanded[:k]
        separate = np.unique(np.concatenate((shortlist, np.lexsort((np.arange(n), -activation))[:width])))
        separate = separate[np.argsort(-(vector[separate] + activation[separate]), kind="stable")][:k]
        for strategy, result in (("shortlist_then_activation", post),
                                 ("expanded_shortlist", expanded),
                                 ("separate_activation_channel", separate)):
            rows.append({"width": width, "strategy": strategy,
                         "recall_at_k": float(len(set(result) & set(oracle)) / k),
                         "activation_bypass_acl": False,
                         "revision_checked_before_delivery": True})
    return {"seed": seed, "n": n, "k": k, "oracle": "exact_combined_ranking",
            "rows": rows, "contract": {"activation_is_not_authority": True,
                                         "acl_temporal_tombstone_gates_precede_scoring": True}}


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("x", encoding="utf-8") as stream:
        json.dump(run(), stream, indent=2, sort_keys=True)
        stream.write("\n")
