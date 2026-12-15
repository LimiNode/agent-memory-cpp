"""Route the recovered event log at every flush. No product authority claim."""
from pathlib import Path
import argparse
import hashlib
import json
import time

import numpy as np
from threadpoolctl import threadpool_limits

from r4_screen_build import SEEDS, matrix, load, require, sha
from r4_screen_inputs import read_collection
from r4_screen_routes import train_ivf, unit
from r4_screen_stream import (PREFIX, FLUSH, EVENTS, WIDTH, DIM, HEADER, INSERT, DELETE,
                              LOCK, receipt, elapsed, prefix_models)


def recover(edits, journal):
    identity = json.loads((journal / "physical.json").read_bytes())
    dump = journal / "journal" / "dump"
    require(sha(dump) == identity["journal_sha"] == LOCK["journal"]["dump"] and
            sha(edits / "events") == identity["events"] == LOCK["journal"]["frozen"]["events"],
            "unrelated journal")
    raw = (edits / "events").read_bytes()
    require(len(raw) == EVENTS*WIDTH, "event count")
    vectors = np.ndarray((EVENTS, DIM), "<f4", raw, HEADER.size, (WIDTH, 4))
    records = []
    digest = np.zeros((EVENTS, 32), dtype=np.uint8)
    with dump.open("rb") as file:
        for i in range(EVENTS):
            event = raw[i*WIDTH:(i+1)*WIDTH]
            meta = file.read(HEADER.size)
            require(meta == event[:HEADER.size] and hashlib.sha256(event).digest() == file.read(32),
                    "wrong event identity")
            records.append(HEADER.unpack(meta))
            if records[-1][1] != DELETE:
                code = file.read(160)
                require(len(code) == 160, "truncated layer")
                digest[i] = np.frombuffer(hashlib.sha256(code).digest(), np.uint8)
        require(not file.read(1), "trailing versions")
    return vectors, np.array(records), digest


def leading(scores, ids, k):
    return np.lexsort((ids, -scores))[:k]


def ff(vectors, uids, members, cap):
    # Local centroid-first and farthest-first control, binary64 reductions.
    # A bottom-priority reservoir only limits representative selection;
    # neither exact membership nor its live tail is sampled.
    ordered = members[np.argsort(uids[members], kind="stable")]
    sample = ordered
    if cap and len(sample) > cap:
        h = (uids[sample]*2654435761 + 1013904223) % 2**32
        sample = sample[np.argsort(h, kind="stable")[:cap]]
    x = vectors[sample].astype(np.float64)
    index = leading(x @ x.mean(axis=0), uids[sample], 1)[0]
    best = np.full(len(sample), -np.inf)
    chosen = []
    for _ in range(min(32, len(sample))):
        chosen.append(sample[index])
        best = np.maximum(best, x @ x[index])
        best[index] = np.inf
        index = leading(-best, uids[sample], 1)[0]
    order = np.r_[chosen, np.setdiff1d(ordered, chosen, assume_unique=True)].astype(np.int64)
    require(len(order) == len(members) == len(set(order)), "FF permutation")
    return order


def changed_lists(prior, assignment, live, changed, previous=None):
    """Touch old/new cells only. Version IDs are physical and never reused."""
    previous = assignment if previous is None else previous
    dirty = set(previous[changed])
    dirty.update(assignment[changed])
    updated = {key: [] for key in dirty}
    for i in changed:
        if live[i]:
            updated[assignment[i]].append(i)
    remove = set(changed)
    for key in dirty:
        previous_group = prior.get(key, ())
        retained = [i for i in previous_group if i not in remove]
        yield key, np.array(retained + updated[key], dtype=np.int64), len(previous_group)


def membership(stream, assignment, live):
    require(np.array_equal(np.sort(np.concatenate(list(stream.values()))), np.sort(live)),
            "incomplete partition")
    for label, rows in stream.items():
        require(np.all(assignment[rows] == label), "stale assignment or mixed generation")


def rebuild(prior, vectors, uids, labels, live, changed, cap=None, previous=None):
    result = []
    touched = cells = read = 0
    active = np.zeros(len(labels), dtype=bool)
    active[live] = True
    begin = time.perf_counter()
    for s, assignment in enumerate(labels.T):
        stream = prior[s].copy() if prior else {}
        old = previous[:, s] if previous is not None else assignment
        for label, ids, examined in changed_lists(stream, assignment, active, changed, old):
            cells += 1
            read += examined
            if len(ids):
                stream[label] = ff(vectors, uids, ids, cap)
                touched += len(ids)
            else:
                stream.pop(label, None)
        result.append(stream)
    info = {"rows": touched, "cells": cells, "read_previous": read, "us": elapsed(begin)}
    for stream, assignment in zip(result, labels.T, strict=True):
        membership(stream, assignment, live)
    return result, info


def partitions(assignments, ids):
    return {i: ids[assignments[ids] == i] for i in np.unique(assignments[ids])}


def means(vectors, cells):
    return {i: unit(vectors[group].mean(axis=0, dtype=np.float64)) for i, group in cells.items()}


def split_merge(vectors, labels, live):
    start = time.perf_counter()
    cells = partitions(labels, live)
    minimum = min(cells, key=lambda x: (len(cells[x]), x))
    maximum = max(cells, key=lambda x: (len(cells[x]), -x))
    require(minimum != maximum, "degenerate population")
    current = means(vectors, cells)
    neighbor = min((i for i in cells if i not in (minimum, maximum)),
                   key=lambda i: (-current[i] @ current[minimum], i))
    # Local control, not a reproduction of SPFresh. Merge the smallest;
    # split the largest. Reassign only those three affected cells.
    touched = np.concatenate([cells[i] for i in (maximum, minimum, neighbor)])
    merged = np.concatenate((cells[minimum], cells[neighbor]))
    far = cells[maximum][np.argmin(vectors[cells[maximum]] @ current[maximum])]
    new = np.stack([current[maximum], vectors[far], unit(vectors[merged].mean(axis=0))])
    data = vectors[touched]
    for _ in range(3):
        choice = np.argmax(data @ new.T, axis=1)
        for i in np.unique(choice):
            new[i] = unit(data[choice == i].mean(axis=0, dtype=np.float64))
    changed = labels.copy()
    changed[touched] = np.array([maximum, minimum, neighbor])[choice]
    return changed, {"us": elapsed(start), "rows": len(touched),
                     "reassigned": int((labels[touched] != changed[touched]).sum())}


def stage(streams, uids, vectors, eligible, centres=None):
    ready = []
    for stream in streams:
        ids = sorted(stream)
        groups = [stream[i][eligible[stream[i]]] for i in ids]
        ids = [i for i, g in zip(ids, groups, strict=True) if len(g)]
        groups = [g for g in groups if len(g)]
        if centres is None:
            coarse = np.stack([vectors[g[:16]].mean(axis=0, dtype=np.float64) for g in groups])
        else:
            coarse = np.stack([centres[i] for i in ids])
        index = {uids[x]: j for j, g in enumerate(groups) for x in g}
        require(len(index) == sum(map(len, groups)), "duplicate live unit")
        ready.append((np.array(ids), groups, coarse.astype(np.float64), index))
    return ready


def route(q, prepared, uids, vectors, scores, skip, delta, neural):
    # Reference scores for the FF prefix come from a shared dense oracle.
    # No latency claims for these in-memory diagnostic routes.
    frontier = []
    for s, (labels, groups, coarse, lookup) in enumerate(prepared):
        override = {}
        for uid in skip:
            if uid in lookup:
                i = lookup[uid]
                ids = override.get(i, groups[i])
                override[i] = ids[uids[ids] != uid]
        ranking = coarse @ q
        for i, ids in override.items():
            if not len(ids):
                ranking[i] = -np.inf
            elif neural:
                ranking[i] = vectors[ids[:16]].mean(axis=0, dtype=np.float64) @ q
        for i in leading(ranking, labels, 64 if neural else 32):
            if not np.isfinite(ranking[i]):
                continue
            ids = override.get(i, groups[i])
            best = scores[ids[:32]].max() if neural else ranking[i]
            frontier.append((-best, s, labels[i], ids))

    found = {}
    visits = 0
    for _, _, _, group in sorted(frontier, key=lambda x: x[:3]):
        visits += len(group)
        require(visits <= 4096, "base posting budget")
        for i in group:
            found[i] = None
        if len(found) >= 512:
            break
    require(512 <= len(found) <= 1024 and len(delta) <= FLUSH, "base or overlay budget")
    # Delta is a separately charged scan; never truncate it at the base K.
    for i in delta:
        if uids[i] not in skip:
            found[i] = None
    ids = np.fromiter(found, dtype=np.int64)
    require(512 <= len(ids) <= 1024+FLUSH and np.isfinite(scores[ids]).all(), "candidate window")
    return ids, visits


def compare(vectors, uids, live, queries, skipped, profiles, *, refusals=None):
    out = {name: [] for name in profiles}
    exact = queries.astype(np.float64) @ vectors[live].astype(np.float64).T
    for i, (q, skip) in enumerate(zip(queries, skipped, strict=True)):
        scores = np.full(len(vectors), -np.inf)
        scores[live] = exact[i]
        for uid in skip:
            scores[live[uids[live] == uid]] = -np.inf
        teacher = set(live[leading(scores[live], uids[live], 10)])
        for name, (streams, delta, neural) in profiles.items():
            try:
                ids, visits = route(q.astype(np.float64), streams, uids, vectors, scores, skip, delta, neural)
            except ValueError as exc:
                # The original control remains strict. In stress mode keep
                # every refused request in the denominator with zero hits.
                if refusals is None or str(exc) not in ("base posting budget", "base or overlay budget"):
                    raise
                refusals.setdefault(name, []).append((i, str(exc)))
                out[name].append((0., 0, 0))
                continue
            top = set(ids[leading(scores[ids], uids[ids], 10)])
            require(teacher.intersection(ids) == teacher.intersection(top), "ranking discrepancy")
            out[name].append((len(teacher & top)/10, len(ids), visits))
    return {key: {"teacher10": round(float(np.mean(a, axis=0)[0]), 6),
                  "mean_candidates": round(float(np.mean(a, axis=0)[1]), 3),
                  "peak_base_visits": max(row[2] for row in a),
                  "worst_teacher10": min(pair[0] for pair in a)} for key, a in out.items()}


def advance(heads, records, lo, hi):
    changed = []
    removals = []
    for version in range(lo, hi):
        uid, kind = records[version, :2]
        before = heads.get(uid)
        require((before is None) == (kind == INSERT), "wrong transition")
        if before is not None:
            changed.append(before)
            removals.append(before)
        if kind == DELETE:
            del heads[uid]
        else:
            changed.append(version)
            heads[uid] = version
    return np.array(changed), np.array(removals, dtype=int)


def rollover(vectors, live, training, labels, codes):
    original = hashlib.sha256(codes[live].tobytes()).hexdigest()
    module = load("run-neuroute-width-scale-budget")
    t = time.perf_counter()
    _, ivf = train_ivf(vectors[live], SEEDS[0])
    new = np.zeros_like(labels)
    new[live, 0] = ivf
    ivf_time = elapsed(t)
    t = time.perf_counter()
    for j, (params, old, *_) in enumerate(prefix_models(training), 1):
        logits = module.scale.infer_batched(vectors[live], params)
        fresh = np.median(logits, axis=0).astype("<f4")
        # Never change thresholds in place. The complete next assignment
        # vector has a different identity even under the same network.
        require(not np.array_equal(old, fresh), "ineffective median control")
        new[live, j] = module.addresses_from_logits(logits-fresh)
    require(hashlib.sha256(codes[live].tobytes()).hexdigest() == original, "codec was changed")
    return new, {"hash": original, "new_ivf_us": ivf_time, "new_median_us": elapsed(t),
                 "moved": (new[live] != labels[live]).sum(axis=0).tolist()}


def allowed(representation, candidate):
    # The residual control depends on the specific centroid, not the
    # mutable local number. Independent packed document rows have no such
    # dependency. The request *must* match every input to the encoder.
    return all(candidate.get(field) == digest for field, digest in representation.items())


def guards(centres, codes):
    from r4_screen_inputs import MODEL
    from r4_screen_layers import INPUTS
    identity = json.loads(Path(__file__).with_name("r4_screen_identity.json").read_bytes())
    source = {"space": "multilingual-e5-small:" + MODEL + ":passage:mean:l2",
              "thresholds": INPUTS["thresholds"][1], "base": INPUTS["base"][1],
              "producer": identity["models"]["pq"], "revision": codes[0].tobytes().hex()}
    base = {**source, "centroid": hashlib.sha256(centres[0].tobytes()).hexdigest()}
    changed = {**source, "centroid": hashlib.sha256(centres[1].tobytes()).hexdigest()}
    require(allowed(source, changed) and not allowed(base, changed) and not allowed(base, source)
            and not allowed(source, {**base, "producer": "changed"}), "illegal code reuse")
    for component in source:
        require(not allowed(source, {**base, component: "stale"}), "unexpected cross-version reuse")
    # Explicitly demonstrate that an actual centroid-relative residual
    # decodes to a different point with the wrong centroid.
    residual = centres[2] - centres[0]
    require(np.allclose(centres[0]+residual, centres[2], atol=1e-6) and
            not np.allclose(centres[1]+residual, centres[2], atol=1e-6), "wrong residual counterexample")


def run(source, training, edits, journal):
    vectors, log, codes = recover(edits, journal)
    _, _, _, skipped = read_collection(source, "arg")
    queries = matrix(source, "arg", True)[:64]
    uids, labels = log[:, 0], log[:, 2:]
    centres = np.fromfile(edits / "centres", dtype="<f4").reshape(64, DIM)
    raw = json.loads((edits / "prefix.json").read_bytes())["frozen"]
    require(sha(edits / "centres") == raw["centres"] == LOCK["journal"]["frozen"]["centres"],
            "IVF identity")
    guards(centres, codes)
    heads = {}
    advance(heads, log, 0, PREFIX)
    live = np.arange(PREFIX)
    clean, setup = rebuild(None, vectors, uids, labels[:, 1:], live, live)
    sample, _ = rebuild(None, vectors, uids, labels[:, 1:], live, live, cap=32)
    fixed = partitions(labels[:, 0], live)
    report = {"initial": setup, "checkpoints": []}
    empty = np.zeros(0, dtype=np.int64)
    for lo in range(PREFIX, EVENTS, FLUSH):
        hi = min(EVENTS, lo+FLUSH)
        changed, removals = advance(heads, log, lo, hi)
        live = np.array(list(heads.values()))
        eligible = np.zeros(EVENTS, dtype=bool)
        eligible[live] = True
        delta = live[live >= lo]
        require(not eligible[removals].any() and len(delta) <= FLUSH, "mask before representative scoring")
        profiles = {
            "ivf_delta": (stage([fixed], uids, vectors, eligible, centres), delta, False),
            "r4_delta": (stage(clean, uids, vectors, eligible), delta, True),
        }
        clean, rebuild_info = rebuild(clean, vectors, uids, labels[:, 1:], live, changed)
        sample, reservoir = rebuild(sample, vectors, uids, labels[:, 1:], live, changed, cap=32)
        old = fixed
        started = time.perf_counter()
        fixed = old.copy()
        dirty = set()
        for i, group, _ in changed_lists(old, labels[:, 0], eligible, changed):
            dirty.add(i)
            if len(group):
                fixed[i] = group
            else:
                fixed.pop(i, None)
        ivf_us = elapsed(started)
        membership(fixed, labels[:, 0], live)
        started = time.perf_counter()
        moved = means(vectors, fixed)
        mean_us = elapsed(started)
        rebalance, split = split_merge(vectors, labels[:, 0], live)
        cells = partitions(rebalance, live)
        # A separate one-step local overlay, not a change to the frozen
        # encoder. Old and new labels both need representative repair.
        adjusted = labels[:, 1:].copy()
        localized = []
        for j in range(3):
            adjusted[:, j], local = split_merge(vectors, adjusted[:, j], live)
            localized.append(local)
        revised = live[np.any(adjusted[live] != labels[live, 1:], axis=1)]
        promoted, local_ff = rebuild(clean, vectors, uids, adjusted, live, revised, previous=labels[:, 1:])
        profiles.update({
            "r4_local": (stage(promoted, uids, vectors, eligible), empty, True),
            "r4_dirty": (stage(clean, uids, vectors, eligible), empty, True),
            "r4_reservoir": (stage(sample, uids, vectors, eligible), empty, True),
            "ivf_frozen": (stage([fixed], uids, vectors, eligible, centres), empty, False),
            "ivf_move": (stage([fixed], uids, vectors, eligible, moved), empty, False),
            "ivf_local": (stage([cells], uids, vectors, eligible, means(vectors, cells)), empty, False),
        })
        page = {"seq": hi, "local_ff": local_ff, "r4_local": localized, "population": len(live), "removed_heads": len(removals),
                "flat_delta": len(delta), "dirty": rebuild_info, "reservoir": reservoir,
                "ivf_dirty_cells": len(dirty), "ivf_us": ivf_us, "all_means_us": mean_us, "local": split}
        if hi == EVENTS:
            future, meta = rollover(vectors, live, training, labels, codes)
            replacement, build = rebuild(None, vectors, uids, future[:, 1:], live, live)
            next_ivf = partitions(future[:, 0], live)
            profiles["r4_fresh_median"] = (stage(replacement, uids, vectors, eligible), empty, True)
            profiles["ivf_fresh"] = (stage([next_ivf], uids, vectors, eligible, means(vectors, next_ivf)),
                                     empty, False)
            page["rollover"] = {**meta, "rebuild": build}
            for i, stream in enumerate([fixed, *clean]):
                # Feed old, complete membership to the new assignment
                # epoch. Same live population and row count must not pass.
                try:
                    membership(stream, future[:, i], live)
                except ValueError as error:
                    require(str(error) == "stale assignment or mixed generation", "wrong refusal")
                else:
                    raise ValueError("accepted stale postings for rollover")
            page["rollover"]["mixed_epoch_refusals"] = 1 + len(clean)
            require(hashlib.sha256(codes[live].tobytes()).hexdigest() == meta["hash"],
                    "routed postings modified the document layer")
        page["quality"] = compare(vectors, uids, live, queries, skipped[:64], profiles)
        print(hi, len(live), page["quality"]["r4_delta"], flush=True)
        report["checkpoints"].append(page)
    require(len(heads) == 8403, "unexpected final population")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "training", "edits", "journal", "out"):
        parser.add_argument(key, type=Path)
    args = parser.parse_args()
    with threadpool_limits(1):
        output = run(args.source, args.training, args.edits, args.journal)
    receipt(args.out, output)
