"""Retrieval-only sensitivity analysis; do not infer downstream gains."""

import argparse
from dataclasses import replace
from pathlib import Path

from corpus import EVENTS, TASKS, frontier, read
from evaluate import load_vectors, ranking, retrieval
from local_model import encode
from projection import extract, stories
from search import materialize, retrieve


def pack(q, arm, candidates, k, budget):
    # A shorter transport is a stable prefix with the same root boundaries.
    selected = []
    for row in candidates[:k]:
        _, text = materialize(q, arm, [*selected, row])
        if len(text) > budget:
            break
        selected.append(row)
    sent, _ = materialize(q, arm, selected)
    return [e.id for e in sent]


def coverage(keys, gold):
    return dict(known=True, **ranking(keys, gold))


def restrictive(q):
    # Keep same-chat evidence. Only a verified author can carry their own
    # messages over from a group. This is not a general consent check.
    return tuple(e for e in EVENTS if e.chat == q.chat or e.author == q.viewer)


def controls(vec):
    records = {}
    labels = read("oracle")
    for arm in ("R0", "R2", "R3", "D", "R4", "formal"):
        for q, gold in zip(TASKS, labels, strict=True):
            if gold["accepted"] == "?":
                continue
            base = retrieve(q, arm, vec)
            for k, limit in ((1, 1100), (2, 1100), (4, 1100), (4, 500), (4, 250)):
                label = f"{arm}/{k}/{limit}"
                records.setdefault(label, []).append(coverage(pack(q, arm, base, k, limit), gold))
            for mode in ("self-transfer", "unbound-focus"):
                if mode == "self-transfer":
                    result = retrieve(q, arm, vec, events=restrictive(q))
                else:
                    result = retrieve(replace(q, focus="-"), arm, vec)
                roots = [r.source.id for r in result]
                records.setdefault(f"{arm}/{mode}", []).append(coverage(roots, gold))
    return {k: {m: v for m, v in retrieval(group).items() if m in {"n", "recall", "complete"}}
            for k, group in records.items()}



def expiry():
    anchors = {}
    for qid in [11, 15, 16, 65]:
        q = TASKS[qid - 1]
        facts = list(filter(None, map(extract, frontier(q))))
        anchors[qid] = {limit: [f.source.id for _, ok, f in
                                stories(facts, q.focus, q.day, limit).values() if ok]
                        for limit in (1, 7, 30, 365)}
    return anchors


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    result = controls(load_vectors(args.folder))
    with args.out.open("xb") as file:
        file.write(encode(dict(coverage=result, expiry=expiry())) + b"\n")
    for arm in ("R0", "R2", "R3", "D", "R4", "formal"):
        print(arm, [round(result[f"{arm}/{mode}"]["recall"], 3) for mode in
                    ("4/1100", "4/500", "4/250", "self-transfer", "unbound-focus")])
    print(expiry())
