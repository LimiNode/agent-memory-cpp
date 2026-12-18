"""Long frozen-assignment stress. Semantic judgments are invalid for these edits."""
import argparse
import hashlib
from pathlib import Path
import time

import numpy as np
from threadpoolctl import threadpool_limits

from r4_matched_k1 import native
from r4_matched_sweep import controls
from r4_screen_build import load, matrix
from r4_screen_inputs import read_collection, require, sha
from r4_screen_maintenance import (advance, changed_lists, compare, elapsed, means, membership,
                                   partitions, rebuild, recover, rollover, stage)
from r4_screen_routes import unit
from r4_screen_stream import (DELETE, DIM, EVENTS, FLUSH, INSERT, LOCK, UPDATE,
                              prefix_models, receipt)

FLUSHES = 128
CHECKS = {1, 16, 32, 33, 48, 64, 80, 96, 97, 112, 128}


def edits(pool, live):
    rng = np.random.default_rng(20261215)
    neighborhood = np.argsort(-(pool.astype("f8") @ pool[0]), kind="stable")[:128]
    next_uid = len(pool)
    slots = sorted(live)
    for batch in range(FLUSHES):
        # Distinct updated UIDs within a flush, but allow repeated revisions
        # and deletion of a replacement across successive flushes.
        touched = rng.choice(len(slots), 192, replace=False)
        basis = neighborhood if 32 <= batch < 96 else np.arange(len(pool))
        anchors = rng.choice(basis, 192, replace=True)
        other = rng.integers(len(pool), size=192)
        vectors = unit(.8 * pool[anchors] + .2 * pool[other])
        for i in range(0, 192, 3):
            yield slots[touched[i]], UPDATE, vectors[i]
            yield slots[touched[i+1]], UPDATE, vectors[i+1]
            yield next_uid, INSERT, vectors[i+2]
            yield slots[touched[i+2]], DELETE, np.zeros(DIM, dtype="<f4")
            slots[touched[i+2]] = next_uid
            next_uid += 1

def extend(args):
    old, records, hashes = recover(args.edits, args.journal)
    heads = {}
    advance(heads, records, 0, EVENTS)
    require(len(heads) == 8403, "recovery")
    pool = matrix(args.source, "arg")
    events = list(edits(pool, heads))
    require(len(events) == FLUSHES * FLUSH, "event count")
    uid, op, new = (np.array(x) for x in zip(*events, strict=True))
    alive = op != DELETE
    values = new[alive].astype("<f4")
    require(sha(args.edits / "centres") == LOCK["journal"]["frozen"]["centres"], "IVF identity")
    centres = np.fromfile(args.edits / "centres", "<f4").reshape(64, DIM)
    labels = np.zeros((len(events), 4), dtype="<u4")
    module = load("run-neuroute-width-scale-budget")
    t = time.perf_counter()
    labels[alive, 0] = (values @ centres.T).argmax(axis=1)
    for i, (params, median, *_) in enumerate(prefix_models(args.training), 1):
        output = module.scale.infer_batched(values, params)
        labels[alive, i] = module.addresses_from_logits(output - median)
    infer = elapsed(t)
    _, query, *_ = controls(args.root)
    # Native packing plus the independent score control. The DE query
    # matrix is only a codec self-test; drift uses ArguAna labels and vectors.
    native(args, "versions", values, query)
    path = args.work / "versions" / "rows"
    base = np.fromfile(path, "u1", len(values)*96).reshape(-1, 96)
    side = np.fromfile(path, "u1", len(values)*64, offset=len(values)*96).reshape(-1, 64)
    new_hashes = np.zeros((len(events), 32), "u1")
    new_hashes[alive] = [np.frombuffer(hashlib.sha256(v).digest(), "u1")
                         for v in np.column_stack((base, side))]

    log = np.vstack((records, np.column_stack((uid, op, labels))))
    require(np.array_equal(records, log[:EVENTS]), "old assignments changed")
    journal = args.work / "extension.npz"
    with journal.open("xb") as file:
        np.savez(file, labels=log[EVENTS:], hashes=new_hashes, vectors=new)
    return (np.vstack((old, new)), log, np.vstack((hashes, new_hashes)), centres,
            heads, dict(infer_us=infer, journal=sha(journal), native=sha(path),
                        checkpoint=LOCK["journal"]["dump"], binary=sha(args.binary)))


def histogram(labels, live):
    return np.stack([np.bincount(column, minlength=256) for column in labels[live].T])


def audit_overlay(streams, live, active, overlay, uids):
    # Independent visibility, separate from the ten scored winners.
    for stream in streams:
        visible = np.concatenate([g[active[g]] for g in stream.values()] + [overlay])
        require(np.array_equal(np.sort(visible), np.sort(live)) and
                len(np.unique(uids[visible])) == len(live), "duplicate or stale revision")


def run(args):
    args.work.mkdir()
    vectors, log, codes, centres, heads, report = extend(args)
    uids, labels = log[:, 0], log[:, 2:]
    require(np.array_equal(np.any(codes, axis=1), log[:, 1] != DELETE), "wrong code extent")
    _, _, _, suppressed = read_collection(args.source, "arg")
    query = matrix(args.source, "arg", True)[:64]
    live = np.array(list(heads.values()))
    stable, setup = rebuild(None, vectors, uids, labels[:, 1:], live, live)
    fixed = partitions(labels[:, 0], live)
    empty = np.zeros(0, "i8")
    initial = histogram(labels, live)
    pages = []
    observed = {}
    # The independent replay tracks logical UID -> latest physical version.
    expected = heads.copy()
    last_uid = int(max(uids[:EVENTS]))

    for batch in range(FLUSHES + 1):
        lo = EVENTS + (batch-1)*FLUSH
        hi = EVENTS + batch*FLUSH
        if batch:
            for i in range(lo, hi):
                uid, op = log[i, :2]
                if op == INSERT:
                    require(uid > last_uid, "reused UID")
                    last_uid = uid
                else:
                    require(uid in expected, "missing head")
                if op == DELETE:
                    del expected[uid]
                else:
                    expected[uid] = i
            dirty, removed = advance(heads, log, lo, hi)
            live = np.array(list(heads.values()))
            require(heads == expected and len(live) == 8403, "incorrect materialized map")
        active = np.zeros(len(log), dtype=bool)
        active[live] = True
        if not batch:
            observed = compare(vectors, uids, live, query, suppressed[:64], {
                "r4": (stage(stable, uids, vectors, active), empty, True),
                "ivf": (stage([fixed], uids, vectors, active, centres), empty, False)})
            continue
        overlay = live[live >= lo]
        require(not active[removed].any() and len(overlay) == 192 and len(removed) == 192,
                "delta shape")
        audit_overlay([fixed, *stable], live, active, overlay, uids)
        profiles = {}
        if batch in CHECKS:
            profiles["r4_delta"] = stage(stable, uids, vectors, active), overlay, True
            profiles["ivf_delta"] = stage([fixed], uids, vectors, active, centres), overlay, False
        stable, cost = rebuild(stable, vectors, uids, labels[:, 1:], live, dirty)
        for key, group, _ in list(changed_lists(fixed, labels[:, 0], active, dirty)):
            if len(group):
                fixed[key] = group
            else:
                fixed.pop(key, None)
        membership(fixed, labels[:, 0], live)

        current = histogram(labels, live)
        tv = abs(current - initial).sum(axis=1)/(2 * len(live))
        pressure = current.max(axis=1) / initial.max(axis=1)
        page = dict(batch=batch, fold=cost, max_cell=current.max(axis=1).tolist(),
                    total_variation=tv.tolist(), load_ratio=pressure.tolist(),
                    investigate=[bool(a > .20 or b > 2) for a, b in zip(tv, pressure, strict=True)])
        if batch in CHECKS:
            profiles["r4"] = stage(stable, uids, vectors, active), empty, True
            profiles["ivf"] = stage([fixed], uids, vectors, active, centres), empty, False
            if batch == FLUSHES:
                next_labels, meta = rollover(vectors, live, args.training, labels, codes)
                next_streams, timing = rebuild(None, vectors, uids, next_labels[:, 1:], live, live)
                for i, old in enumerate([fixed, *stable]):
                    try:
                        membership(old, next_labels[:, i], live)
                    except ValueError as exc:
                        require(str(exc) == "stale assignment or mixed generation", "wrong refusal")
                    else:
                        raise ValueError("unrepaired assignment accepted")
                new_ivf = partitions(next_labels[:, 0], live)
                profiles["r4_fresh"] = stage(next_streams, uids, vectors, active), empty, True
                profiles["ivf_fresh"] = (stage([new_ivf], uids, vectors, active,
                                               means(vectors, new_ivf)), empty, False)
                require(hashlib.sha256(codes[live].tobytes()).hexdigest() == meta["hash"], "mutated rows")
                page["rollover"] = dict(**meta, ff=timing, refused=4)
            page["refusals"] = {}
            page["quality"] = compare(vectors, uids, live, query, suppressed[:64], profiles,
                                      refusals=page["refusals"])
            page["review_quality"] = {k: observed[k]["teacher10"] - page["quality"][k]["teacher10"] > .05
                                      for k in observed}
            print(batch, page["quality"]["r4"], {k: len(v) for k, v in page["refusals"].items()}, flush=True)
        pages.append(page)
    report.update(initial=observed, setup=setup, pages=pages, runner=sha(Path(__file__)))
    receipt(args.work / "results.json", report)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "training", "edits", "journal", "root", "binary", "work"):
        cli.add_argument(key, type=Path)
    with threadpool_limits(1):
        run(cli.parse_args())
