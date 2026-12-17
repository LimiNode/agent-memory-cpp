"""Separate K1 substitution, THQ filtering and final PQ on the frozen live-screen windows."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from r4_drift_full_pass import frozen_skips, receipt as frozen_receipt
from r4_screen_build import SEEDS, matrix
from r4_screen_inputs import read_collection, require, sha
from r4_screen_verify import metrics, read_rows
from r4_screen_verify_codecs import decode, float_column, frozen_identity, selected

ARMS = ("r4_ivf", "r4", "coarse_pq", "coarse_thq")
DEPTH = 128


def order(scores, ids, depth):
    pool = np.asarray(ids, dtype=np.int64)
    values = scores[pool]
    require(np.isfinite(values).all(), "nonfinite scores")
    return pool[np.lexsort((pool, -values))[:depth]].tolist()


def separate(teacher, candidates, shortlist, final):
    require(len(teacher) == len(set(teacher)) == 10 and
            len(set(candidates)) == len(candidates) <= 1024 and
            len(set(shortlist)) == len(shortlist) == min(len(candidates), DEPTH) and
            len(set(final)) == len(final) == min(len(shortlist), 10) and
            set(final) <= set(shortlist) <= set(candidates), "changed candidate window")
    counts = [len(set(teacher).intersection(ids)) for ids in (candidates, shortlist, final)]
    return dict(missed_route=10-counts[0], lost_filter=counts[0]-counts[1],
                lost_final=counts[1]-counts[2], retained=counts[2])


def audit(source, raw, work, name, with_qrels=False):
    native = work / f"native-{name}-3"
    training, layers = work / "training-1", work / "layers-1"
    frozen_identity(training, layers, work / "routes-1" / f"{name}.routes", native, name)
    receipt = Path(__file__).resolve().parents[2] / "guides/experiments/r4-routing-recomposition.receipt.json"
    logs = native / "rows.txt"
    require(sha(logs) == json.loads(receipt.read_bytes())["artifacts_sha256"][native.name+"/rows.txt"],
            "unapproved routing windows")
    evaluate = decode(source, raw, layers, name, native)
    n = len(matrix(source, name))
    queries = matrix(source, name, True)
    skip = frozen_skips(work / "routes-1" / f"{name}.routes", name, n, len(queries))
    if with_qrels:
        _, _, gold, excluded = read_collection(source, name)
        require(skip == excluded, "route and corpus exclusions differ")
    streams = []
    for seed in SEEDS:
        with np.load(training / f"{name}-{n}-w8" / f"{seed}-layout.npz") as layout:
            streams.append(dict(layout))
    norms = float_column(np.fromfile(native / "side64.bin", "u1").reshape(-1, 64)[:, 60:])
    stats = {key: Counter() for key in ARMS}
    hashes = {key: hashlib.sha256() for key in ARMS}
    rows = read_rows(logs, n, skip)
    for i, _, paths, short, scores in rows:
        values = evaluate(queries[i])
        truth = scores["flat", 0, "fp"][0][:10]
        eligible = np.setdiff1d(np.arange(n), list(skip[i])).astype(int)
        require(truth == order(values["fp"], eligible, 10), "teacher drift")
        for arm in ARMS:
            ids, counters = paths[arm]
            visits, refused = counters[5:7]
            require(len(ids) <= visits <= 4096 and refused in (0, 1) and
                    (not refused or not ids), "route work")
            if arm != "r4_ivf":
                # First n entries are documents (FP32 FF32); only the
                # trailing K1 cell means change. K1 PQ is dot, not cosine.
                mixed = values["fp"].copy()
                if arm == "coarse_pq":
                    mixed[n:] = values["pq"][n:] * norms[n:]
                if arm == "coarse_thq":
                    mixed[n:] = values["thq"][n:]
                require(selected({"fp": mixed}, "r4", streams, skip[i]) == ids,
                        f"{i}: {arm} K1-only replay drift")
            keep = order(values["thq"], ids, DEPTH)
            direct = order(values["fp"], ids, 10)
            pq = order(values["pq"], ids, 10)
            exact = order(values["fp"], keep, 10)
            final = order(values["pq"], keep, 10)
            require(direct == scores[arm, 0, "fp"][0][:10] and
                    pq == scores[arm, 0, "pq"][0][:10], "native direct rerank drift")
            if arm == "r4":
                require(short[arm, DEPTH][0] == keep and
                        exact == scores[arm, DEPTH, "fp"][0][:10] and
                        final == scores[arm, DEPTH, "pq"][0][:10], "native filtered rerank drift")
            loss = separate(truth, ids, keep, final)
            require(set(truth) & set(ids) == set(truth) & set(direct) and
                    set(truth) & set(keep) == set(truth) & set(exact), "FP32 subset drift")
            stats[arm].update(loss)
            stats[arm].update(queries=1, candidates=len(ids), visits=int(visits), refusals=int(refused),
                              direct_pq=len(set(truth) & set(pq)))
            if with_qrels:
                for key, ranking in zip(("direct", "direct_pq", "filtered", "filtered_pq"),
                                        (direct, pq, exact, final), strict=True):
                    stats[arm]["ndcg_"+key] += metrics(ranking, gold[i], set(truth))[0]
            for group in (ids, keep, direct, pq, exact, final):
                hashes[arm].update(np.asarray([i, len(group), *group], "<u4").tobytes())
    for arm, result in stats.items():
        require(result["queries"] == len(queries), "missing query")
        for key in result:
            if key.startswith("ndcg_"):
                result[key] /= len(queries)
        result["windows_sha256"] = hashes[arm].hexdigest()
    observed = {tag: {k: v for k, v in counts.items() if not k.startswith("ndcg_")}
                for tag, counts in stats.items()}
    require(observed == frozen_receipt()["windows"][name], "window counts or ranking drift")
    return stats


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "raw", "work"):
        cli.add_argument(key, type=Path)
    cli.add_argument("name", choices=("cran", "arg"))
    cli.add_argument("--with-qrels", action="store_true", help="also check exclusions and compute nDCG@10")
    args = cli.parse_args()
    with threadpool_limits(1):
        output = audit(**vars(args))
    print(json.dumps(output, sort_keys=True, allow_nan=False))
