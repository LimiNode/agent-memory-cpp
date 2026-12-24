"""Backend ablation and synthetic non-interference checks on the frozen panel."""

import argparse
import time
from dataclasses import replace
from pathlib import Path

from corpus import EVENTS, TASKS, read
from evaluate import dist, load_vectors, ranking, retrieval
from local_model import encode
from search import K, materialize, retrieve

# Independent fixture ACL, not a call back into the candidate pipeline.
GRANTS = {
    "p": {"family", "stage", "club"}, "p2": {"club"}, "ol": {"club", "stage", "family"},
    "nick": {"office"}, "alex": {"stage"}, "dasha": {"club"}, "nel": {"office"},
    "s1": {"office"}, "s2": {"office"}, "ira": {"family", "stage", "club"},
    "mar": {"stage"}, "lev": {"office"}, "zoya": {"family", "club"},
}


def authorized(q, event):
    if event.deleted or event.seen > q.day:
        return False
    if q.chat == "dm:" + q.viewer:
        return event.chat in GRANTS[q.viewer] | {q.chat}
    return q.chat in GRANTS[q.viewer] and event.chat == q.chat


def ablate(vec):
    import faiss
    faiss.omp_set_num_threads(1)
    oracle = read("oracle")
    summary = {}
    seen = 0
    for backend in ("lexical", "dense", "ann", "hybrid"):
        for arm in ("R0", "R3", "D", "R4", "link", "formal"):
            samples, times = [], []
            for q, gold in zip(TASKS, oracle, strict=True):
                expected = {e.signature for e in EVENTS if authorized(q, e)}
                trace = []
                started = time.perf_counter_ns()
                rows = retrieve(q, arm, vec, backend, trace=trace)
                roots, text = materialize(q, arm, rows)
                times.append((time.perf_counter_ns() - started) / 1000)
                assert set(trace) <= expected
                if arm != "D":
                    assert set(trace) == expected
                assert len(roots) <= K and all(authorized(q, r) for r in roots)
                unseen = replace(EVENTS[0], id=999, chat="closed", text=q.question, seen=1)
                new = retrieve(q, arm, vec, backend, events=(unseen, *EVENTS))
                assert rows == new and materialize(q, arm, new) == (roots, text)
                assert materialize(q, arm, rows, revoked={q.chat}) == ([], "")
                seen += 1
                if gold["accepted"] != "?":
                    samples.append(dict(known=True, **ranking([e.id for e in roots], gold)))
            summary[backend + "/" + arm] = dict(us=dist(times), **retrieval(samples))
    return dict(frontiers=seen, samples=summary)


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("assertions required")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    data = ablate(load_vectors(args.folder))
    with args.out.open("xb") as f:
        f.write(encode(data) + b"\n")
    print("checked", data["frontiers"], "frontiers")
