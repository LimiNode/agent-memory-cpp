"""Distinguish old supplied IDs, old packed bytes and current encodings."""
import argparse
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from r4_match_cascade import encode, inverse
from r4_match_codes import windows
from r4_match_quality import graded
from r4_match_windows import HISTORICAL, order
from r4_matched_k1 import frozen
from r4_matched_sweep import controls
from r4_screen_inputs import require, sha


def read(path, digest):
    require(sha(path) == digest, "changed supplied shortlist")
    rows = [json.loads(line) for line in path.read_bytes().splitlines()]
    require([r["query"] for r in rows] == list(range(152)), "query order")
    ids = np.asarray([r["thq4_top128_ids"] for r in rows])
    require(ids.shape == (152, 128) and np.issubdtype(ids.dtype, np.integer)
            and np.all(np.diff(np.sort(ids.astype("i8")), axis=1) > 0)
            and ids.min() >= 0 and ids.max() < 1_000_000, "shortlist shape")
    return ids, rows


def reencoding(raw, work, selected):
    source = frozen(raw, "tq").read_bytes()
    ids = np.frombuffer(source, "<i4", 18362, 24)
    require(np.array_equal(np.unique(selected), ids), "changed packed ordinals")
    n = len(ids)
    old = np.column_stack([np.frombuffer(source, "u1", width*n, 24+offset*n).reshape(n, width)
                           for offset, width in ((4, 48), (52, 4), (56, 8), (64, 4))])
    side = np.memmap(work/"full-side-1/side64.bin", mode="r", dtype="u1").reshape(-1, 64)[ids]
    require(np.array_equal(side[:, :48], old[:, :48]) and
            np.array_equal(side[:, 52:60], old[:, 52:60]), "different signs or PQ indices")
    result = {}
    for name, lo in (("scale", 48), ("norm", 60)):
        before, now = [a[:, lo:lo+4].copy().view("<f4") for a in (old, side)]
        require(all(np.isfinite(v).all() and (v > 0).all() for v in (before, now)), "invalid scalar")
        result[name] = dict(changed=int((before != now).sum()), maximum=float(abs(before-now).max()),
                            ulp=int(abs(before.view("<i4")-now.view("<i4")).max()))
    return result


def prior_scores(work):
    scores = []
    for path, digest in (
        ("tq/scores.f64le", "188dd9b7afd9943696a977ba744e6d25b1bc1a58ae32ca52f02790577978897c"),
        ("lsq/check/library.scores.f64le", "4bddcb98d2eea9ad22717101a470ffafecd226a6ac022f21e19c66f38bd2e867"),
        ("lsq/check/native.scores.f64le", "4bddcb98d2eea9ad22717101a470ffafecd226a6ac022f21e19c66f38bd2e867"),
    ):
        for build in ("frozen-cpp-gnu", "frozen-cpp-ms"):
            require(sha(work/build/path) == digest, "different native scores")
        scores.append(np.fromfile(work/"frozen-cpp-gnu"/path, "<f8").reshape(152, 128))
    return scores[:2]


def run(args):
    legacy = args.raw / "legacy"
    tq, rows = read(legacy / "codec-serving-closure-output/tq1-pq8-64.native.jsonl",
                    "5a8aa8d4d1e497f4dea625c891a585df8153fdc6b575950a1c1b895d0aeaf591")
    lsq, _ = read(legacy / "fidelity-heavy-batch-v1/native-matched-finalist-serving-v2/lsq32.native.jsonl",
                  "66b7d21e11be91b6db79a979a905ff8bb23e25c098d0b1d2c84b14a2ec2caa85")
    require(np.array_equal(np.sort(tq), np.sort(lsq)), "different historic sets")
    before = prior_scores(args.work)
    require(np.array_equal(before[0], np.asarray([r["tq1_pq8_scores"] for r in rows])), "score drift")
    candidates = legacy/"r4-fused-candidate-materialization-raw/candidate-fused-flat.bin"
    require(sha(candidates) == HISTORICAL, "changed retained prefix")
    prefix = np.memmap(candidates, "<u4", mode="r").reshape(152, 5000, 37)[:, :, 0]
    _, cut = windows(args.work/"windows-1", "de")
    held = cut["legacy_ids"][:, :128]
    combined = [np.union1d(a, b) for a, b in zip(tq, held, strict=True)]
    docs, queries, _, positive = controls(args.raw)
    paths = encode(args, queries, combined)
    scalars = reencoding(args.raw, args.work, tq)
    scores = inverse(args, paths, queries, combined)
    changed, ties = {}, {}
    same_ids = {"fp": [], "pq": [], "lsq32": []}
    clipped = {k: [] for k in same_ids}
    historic = {"pq": [], "lsq32": []}
    differences = {k: [] for k in historic}
    for i, (keys, (negative_cost, sides, _)) in enumerate(zip(combined, scores, strict=True)):
        missing = np.setdiff1d(tq[i], held[i])
        require(np.array_equal(missing, np.setdiff1d(tq[i], prefix[i])) and
                len(missing) <= rows[i]["candidate_count"] - 5000, "inside-prefix mismatch")
        if len(missing):
            changed[i] = missing.tolist()
        # This checks competition among observed IDs only. No inference
        # about lost non-shortlisted members of the last posting.
        replayed = order(keys, negative_cost)[:128]
        require(np.array_equal(replayed, lsq[i]), "different THQ order")
        if not np.array_equal(replayed, tq[i]):
            left = negative_cost[np.searchsorted(keys, tq[i])]
            right = negative_cost[np.searchsorted(keys, replayed)]
            require(np.array_equal(left, right), "not a tie")
            ties[i] = tq[i][tq[i] != replayed].tolist()
        full = docs[keys].astype("f8") @ queries[i]
        for name, ids, values in zip(same_ids, (tq[i], tq[i], lsq[i]), (full, *sides), strict=True):
            current = values[np.searchsorted(keys, ids)]
            same_ids[name].append(order(ids, current)[:10])
            limited = values[np.searchsorted(keys, held[i])]
            clipped[name].append(order(held[i], limited)[:10])
            if name in historic:
                previous = before[int(name == "lsq32")][i]
                differences[name].append(abs(previous-current))
                historic[name].append(order(ids, previous)[:10])
    result = dict(missing=changed, ties=ties, scalar_changes=scalars,
                  old=sum(r["candidate_count"] for r in rows), binary=sha(args.binary),
                  output=sha(args.out/"scores"), runner=sha(Path(__file__)))
    with np.load(args.work/"joint-1/rankings.npz") as rankings:
        for name in same_ids:
            a = np.stack(same_ids[name])
            b = np.stack(clipped[name])
            require(np.array_equal(b, rankings[f"legacy/128/{name}"]), "prefix replay drift")
            field = dict(ndcg=float(graded(a, positive).mean()),
                         clipped_ndcg=float(graded(b, positive).mean()),
                         clipped_order=int(np.any(a != b, axis=1).sum()))
            if name in historic:
                old = np.stack(historic[name])
                field.update(reencoded_order=int(np.any(a != old, axis=1).sum()),
                             prior_ndcg=float(graded(old, positive).mean()),
                             max_score_delta=float(np.max(differences[name])))
            result[name] = field
    return result


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for key in ("raw", "work", "binary", "out"):
        cli.add_argument(key, type=Path)
    opt = cli.parse_args()
    with threadpool_limits(4):
        summary = run(opt)
    with (opt.out/"history.json").open("x", encoding="utf-8") as file:
        json.dump(summary, file, allow_nan=False, sort_keys=True, indent=2)
    print(summary)
