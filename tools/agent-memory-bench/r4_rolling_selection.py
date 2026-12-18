"""Unsealed dynamic diagnostic. Rebuild live FF32, never reassign stored labels."""
from collections import Counter
import hashlib
import json
from pathlib import Path
import tempfile

import numpy as np

from r4_drift_full_pass import last_versions
from r4_matched_k1 import frozen
from r4_screen_inputs import require
from r4_screen_maintenance import rebuild, route, stage
from r4_screen_stream import DELETE, EVENTS, FLUSH
from r4_screen_verify_codecs import normalized, pq_vectors, thq_cost
from r4_selection_audit import DEPTH, FINAL, attribute, choose, groups, order, replay


# First paired replay, before timing or judging any new configuration.
# The two digests cover ordered physical IDs and per-cut accounting.
PINS = ("1ad86599434ca2c94a1f837bf1b1b820f2ac756bf2faaecad469f467d04f40bf",
        "c371bf45a85d498a16094464e0e917bbf99c3d0f2d0a5346ce12c96edb07290e")


def verify_timeline(cuts, digest, pins=PINS):
    rows = json.dumps(cuts, sort_keys=True, separators=(",", ":"), allow_nan=False)
    require((digest, hashlib.sha256(rows.encode()).hexdigest()) == pins, "rolling selection drift")


def live_heads(streams, live, uids, vectors, query, skip, exact):
    """Filter before recomputing K1. Convert to UID-ordered dense positions."""
    ids = uids[live]
    require(np.all(ids[1:] > ids[:-1]), "unordered or duplicate live ID")
    eligible = np.zeros(len(uids), dtype=bool)
    eligible[live] = ~np.isin(ids, list(skip))
    partitions, means = [], []
    for _, rows, centres, _ in stage(streams, uids, vectors, eligible):
        partitions.append(([np.searchsorted(ids, uids[row]) for row in rows], centres))
        means.append(centres @ query)
    return groups(partitions, np.concatenate(means), exact, 32, 64)


def compact(raw, checked, physical, vectors, queries):
    # Decode all non-tombstones once, then look up only by verified row.
    thresholds = np.fromfile(frozen(raw, "thresholds"), "<f4").reshape(384, 3)
    table = np.fromfile(frozen(raw, "base"), "<f4").reshape(384, 4)
    levels = ((checked[:, :96, None] >> np.arange(0, 8, 2, dtype="u1")) & 3).reshape(-1, 384)
    x = vectors[physical]
    require(np.array_equal(levels, (x[:, :, None] > thresholds).sum(axis=2)), "ordinal drift")
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        (path/"pq").write_bytes(frozen(raw, "tq").read_bytes()[-393216:])
        pq, norms, _ = pq_vectors(table[np.arange(384), levels], checked[:, 96:], path)
    scales = np.max(np.abs(x), axis=1)/np.float32(127)
    ints = np.rint(x/scales[:, None]).astype(np.float64)
    by_row = np.full(len(vectors), -1, dtype=int)
    by_row[physical] = np.arange(len(physical))
    q64 = queries.astype(np.float64)
    return by_row, {"pq": q64 @ normalized(pq, norms).T,
                    "int8": q64 @ normalized(ints, np.linalg.norm(ints, axis=1).astype("<f4")).T,
                    "thq": np.stack([thq_cost(levels, q, thresholds) for q in queries])}


def rolling(records, vectors, queries, skipped, checked, raw, expected):
    uids = records[:, 0]
    stored = np.flatnonzero(records[:, 1] != DELETE)
    offsets, scores = compact(raw, checked, stored, vectors, queries)
    teacher, ranking = hashlib.sha256(), hashlib.sha256()
    timeline, totals = [], {}
    for stop in range(EVENTS, len(records)+1, FLUSH):
        live = last_versions(records[:stop])
        require(len(live) == 8403 and np.all(offsets[live] >= 0), "invalid live rows")
        streams, _ = rebuild(None, vectors, uids, records[:, 3:], live, live)
        staged = stage(streams, uids, vectors, np.isin(np.arange(stop), live))
        exact = queries.astype(np.float64) @ vectors[live].astype(np.float64).T
        cut, end = {}, hashlib.sha256()
        for i, skip in enumerate(skipped):
            eligible = np.flatnonzero(~np.isin(uids[live], list(skip)))
            truth = order(exact[i], eligible, FINAL)
            teacher.update(np.asarray(live[truth], "<u4").tobytes())
            heads = live_heads(streams, live, uids, vectors, queries[i].astype(np.float64), skip, exact[i])
            ids, _, visits = replay(heads, set())
            base = np.full(stop, -np.inf)
            base[live[eligible]] = exact[i, eligible]
            original, work = route(queries[i].astype(np.float64), staged, uids, vectors, base,
                                   skip, np.empty(0, "i8"), True)
            require(np.array_equal(live[ids], original) and visits == work, "live route drift")
            end.update(np.asarray([i, *live[order(exact[i], ids, FINAL)]], "<u4").tobytes())
            ranking.update(np.asarray([stop, i, *live[truth]], "<u4").tobytes())
            values = {k: v[i, offsets[live]] for k, v in scores.items()}
            values["fp"] = exact[i]
            reachable = set(np.concatenate(heads))
            paid = set(np.concatenate([g[:32] for g in heads]))
            for policy in ("whole", "scan", "tails"):
                if policy == "whole":
                    chosen, steps = ids, visits
                else:
                    chosen, (_, steps) = choose(heads, exact[i], set(), 32, 512, 640,
                                                64 if policy == "tails" else 0)
                    require(steps <= 640 and len(chosen) <= 512, "cut budget")
                keep = order(values["thq"], chosen, DEPTH)
                ranking.update(np.asarray([len(chosen), *live[chosen], *live[keep]], "<u4").tobytes())
                row = cut.setdefault(policy, Counter())
                row.update(queries=1, emitted=len(chosen), visits=steps, underfilled=int(len(chosen)<512),
                           paid_dropped=len((paid & set(truth))-set(chosen)))
                for method in ("fp", "int8", "pq"):
                    top = order(values[method], keep, FINAL)
                    ranking.update(np.asarray(live[top], "<u4").tobytes())
                    coarse, selection, adc, rerank, retained = attribute(truth, reachable, chosen, keep, top)
                    if method == "fp":
                        require(not rerank, "lost exact leader")
                        row.update(k1=coarse, selection=selection, thq=adc)
                    row.update({method+"_loss": rerank, method+"_hits": retained})
        timeline.append(cut)
        for tag, row in cut.items():
            totals.setdefault(tag, Counter()).update(row)
    require(teacher.hexdigest() == expected["exact_sha256"] and end.hexdigest() == expected["r4_sha256"]
            and len(timeline) == expected["snapshots"], "changed reference")
    verify_timeline(timeline, ranking.hexdigest())
    return dict(cuts=timeline, totals=totals, rolling_sha256=ranking.hexdigest(), checked_rows=len(stored))
