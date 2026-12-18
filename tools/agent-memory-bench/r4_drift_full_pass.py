"""Audit live exact leaders after every flush and replay the frozen final R4 route."""
import hashlib
import json
from pathlib import Path

import numpy as np

from r4_screen_inputs import require, sha
from r4_screen_maintenance import advance, leading, rebuild, route, stage
from r4_screen_stream import DELETE, EVENTS, FLUSH, LOCK


def receipt():
    path = Path(__file__).resolve().parents[2] / "guides/experiments/r4-frozen-stage.receipt.json"
    data = json.loads(path.read_bytes())
    require(data["profile"] == LOCK["profile"], "unrelated screen")
    return data


def frozen_skips(path, name, size, queries):
    """Use only the original route exclusions; no text or labels required."""
    require(sha(path) == LOCK[name]["routes"], "unrelated routes")
    result = []
    with path.open(encoding="ascii") as stream:
        require(list(map(int, next(stream).split())) == [size, queries], "route dimensions")
        for _ in range(queries):
            length, *ids = map(int, next(stream).split())
            require(length == len(ids) and ids == sorted(set(ids)) and
                    all(0 <= i < size for i in ids), "invalid exclusions")
            result.append(set(ids))
    return result


def last_versions(records):
    # Independent reference, no incremental heads or posting lists.
    _, offsets = np.unique(records[::-1, 0], return_index=True)
    physical = len(records) - 1 - offsets
    return physical[records[physical, 1] != DELETE]


def audit_live(records, physical):
    expected = last_versions(records)
    require(np.array_equal(np.sort(physical), np.sort(expected)), "missing, stale or duplicate head")
    return expected


def winners(scores, uids, rows, skip, k=10):
    eligible = rows[~np.isin(uids[rows], list(skip))]
    require(len(eligible) >= k and np.isfinite(scores[eligible]).all(), "incomplete eligible rows")
    positions = leading(scores[eligible], uids[eligible], k)
    return eligible[positions]


def audit_stream(records, vectors, queries, skipped, final):
    # Original f32 rows, f64 dot reductions, descending score then ascending logical UID.
    # No relevance judgments or model fitting after edits.
    require(len(records) == len(vectors) and len(queries) == len(skipped) == 64 and
            np.isfinite(queries).all() and np.isfinite(vectors).all(), "incomplete replay")
    uids = records[:, 0]
    heads = {}
    counts = []
    digest = hashlib.sha256()
    queries = queries.astype(np.float64)
    for stop in range(EVENTS, len(records) + 1, FLUSH):
        advance(heads, records, stop - FLUSH if heads else 0, stop)
        live = np.array(list(heads.values()))
        ordered = audit_live(records[:stop], live)
        require(len(live) == 8403, "live count")
        exact = queries @ vectors[ordered].astype(np.float64).T
        leaders = []
        visits = 0
        for q, skip in enumerate(skipped):
            scores = np.full(stop, -np.inf)
            scores[ordered] = exact[q]
            top = winners(scores, uids, live, skip)
            # Sort independently on the UID-ordered physical rows, preserving ties.
            rows = ordered[np.argsort(-exact[q], kind="stable")]
            mask = ~np.isin(uids[rows], list(skip))
            require(np.array_equal(top, rows[mask][:10]), "wrong leader or suppression")
            visits += int(mask.sum())
            leaders.append(top)
        digest.update(np.asarray(leaders, dtype="<u4").tobytes())
        counts.append(visits)

    require(stop == len(records), "partial final flush")
    # Rebuild FF32 only from live versions. Keep the same 4096/512..1024
    # posting/candidate gates and retain all refusals in the denominator.
    streams, _ = rebuild(None, vectors, uids, records[:, 3:], ordered, ordered)
    staged = stage(streams, uids, vectors, np.isin(np.arange(stop), ordered))
    results = []
    rejected = []
    ranking = hashlib.sha256()
    for q, skip in enumerate(skipped):
        scores = np.full(stop, -np.inf)
        scores[ordered] = exact[q]
        scores[ordered[np.isin(uids[ordered], list(skip))]] = -np.inf
        try:
            candidates, visits = route(queries[q], staged, uids, vectors, scores,
                                       skip, np.empty(0, "i8"), True)
        except ValueError as exc:
            if str(exc) not in ("base posting budget", "base or overlay budget"):
                raise
            rejected.append([q, str(exc)])
            results.append((0., 0, 0))
            continue
        require(len(np.unique(candidates)) == len(candidates) and
                np.isin(candidates, ordered).all() and np.isfinite(scores[candidates]).all(),
                "invalid candidate")
        top = winners(scores, uids, candidates, skip)
        hits = set(top) & set(leaders[q])
        require(hits == set(candidates) & set(leaders[q]), "rerank lost an exact leader")
        results.append((len(hits) / 10, len(candidates), visits))
        ranking.update(np.asarray([q, *top], dtype="<u4").tobytes())
    means = np.mean(results, axis=0)
    actual = dict(teacher10=round(float(means[0]), 6), mean_candidates=round(float(means[1]), 3),
                  peak_base_visits=max(row[2] for row in results),
                  worst_teacher10=min(row[0] for row in results))
    require(rejected == final["refusals"].get("r4", []) and actual == final["quality"]["r4"],
            "final route drift")
    return dict(snapshots=len(counts), physical=len(records), live=len(live),
                queries=len(counts) * len(queries), eligible=sum(counts),
                exact_sha256=digest.hexdigest(), r4_sha256=ranking.hexdigest(),
                final_hits=sum(round(10 * x[0]) for x in results), refused=rejected, r4=actual)
