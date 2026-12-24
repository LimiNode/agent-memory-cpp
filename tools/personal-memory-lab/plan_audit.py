"""Separate a planner's incremental coverage from a four-slot merge decision."""

import argparse
from collections import Counter
from dataclasses import replace
from pathlib import Path

from corpus import EVENTS, TASKS, read
from evaluate import alternatives, dist, load_vectors, ranking, retrieval
from interruption import read_trace
from local_model import encode
from release import bind, plan_current, plan_dependency, release, staged
from search import K, materialize, retrieve


def dependencies(calls):
    """Test late changes to first-pass-only evidence on the actual R5 panel."""
    planners = {r["id"]: r for r in calls if r["mode"] == "plan"}
    answers = {r["id"]: r for r in calls if r["arm"] == "R5" and r["mode"] == "C"}
    samples, affected = [], []
    counts = Counter()
    for q in TASKS:
        planner, answer = planners[q.id], answers[q.id]
        plan = plan_dependency(q, planner)
        sent = bind(q, answer)
        samples.append(planner["ms"] + answer["ms"])
        baseline = release(q, answer, sent)
        if staged(q, answer, sent, plan) != baseline:
            raise ValueError("no-change replay disagrees")
        missing = set(plan["sources"]) - set(sent["sources"])
        if missing:
            affected.append(q.id)
        for root in missing:
            changed = list(EVENTS)
            changed[root.id - 1] = replace(root, rev=root.rev + 1)
            if plan_current(q, plan, changed) or plan_current(q, plan, revoked={root.chat}):
                raise ValueError("withdrawn plan reusable")
            for mutation in (dict(latest=changed), dict(revoked={root.chat})):
                if staged(q, answer, sent, plan, **mutation).status != "outdated":
                    raise ValueError("stale plan dependency survived")
            counts["roots"] += 1
            counts["last_only_admits_after_edit"] += (release(q, answer, sent, changed).status == "admit")
            counts["last_only_admits_after_scope_revoke"] += (
                release(q, answer, sent, revoked={root.chat}).status == "admit")
    return dict(counts, affected=affected, paired_http_sum_ms=dist(samples))


def compare(folder):
    calls = read_trace(folder)
    plans = {r["id"]: r["output"].strip()[:180] for r in calls if r["mode"] == "plan"}
    vectors = load_vectors(folder)
    stats = {k: [] for k in ("first", "plan_only", "interleave", "R5")}
    new_roots, possible, realized, lost = [], [], [], []
    for q, label in zip(TASKS, read("oracle"), strict=True):
        if label["accepted"] == "?":
            continue
        plan = plans[q.id]
        one = retrieve(q, "R4", vectors)
        two = retrieve(replace(q, question=plan), "R4", vectors) if plan else []
        mix = retrieve(q, "R5", vectors, plan=plan)
        alternate = []
        for left, right in zip(one, two or one, strict=True):
            for row in (left, right):
                if row not in alternate:
                    alternate.append(row)
        orders = {}
        for k, entries in zip(stats, (one, two, alternate[:K], mix)):
            roots = [e.id for e in materialize(q, "R4", entries)[0]]
            orders[k] = set(roots)
            stats[k].append(dict(known=True, **ranking(roots, label)))
        targets = alternatives(label)
        all_roots = orders["first"] | orders["plan_only"]
        if any((roots & orders["plan_only"]) - orders["first"] for roots in targets):
            new_roots.append(q.id)
        if not stats["first"][-1]["complete"]:
            if any(roots <= all_roots for roots in targets):
                possible.append(q.id)
            if stats["R5"][-1]["complete"]:
                realized.append(q.id)
        elif not stats["R5"][-1]["complete"]:
            lost.append(q.id)
    return dict(arms={k: retrieval(group) for k, group in stats.items()},
                dependencies=dependencies(calls),
                plan_adds_a_relevant_root=new_roots,
                union_ceiling_extra_complete=possible,
                fused_extra_complete=realized, fused_lost_complete=lost)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    result = compare(args.folder)
    with args.output.open("xb") as file:
        file.write(encode(result) + b"\n")
    print(result)
