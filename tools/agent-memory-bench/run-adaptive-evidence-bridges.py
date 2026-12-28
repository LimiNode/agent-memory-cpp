#!/usr/bin/env python3
"""Synthetic mechanism control for offline bridges vs online semantic expansion.

No product API, external model, graph store, ranking quality or storage claim.
"""

import json
import re
from collections import Counter, deque
from dataclasses import dataclass, field, replace
from typing import Dict, FrozenSet, Tuple


Ref = Tuple[str, int]
Claim = Tuple[str, str]
AdjacencyKey = Tuple[Ref, str]
ENGINE = ("engine", 1)
OVERVIEW = ("overview", 1)
FORMAT = ("format", 1)
REPLACEMENT = ("format", 2)
SUMMARY = ("summary", 1)
BRIDGE = ("bridge", 1)
REVIEW = ("audit", 1)
QUERY = "quartz sync AMXR release 9"
REQUIRED_ASPECTS = {"engine", "format"}


@dataclass(frozen=True)
class Document:
    kind: str
    text: str
    claims: Tuple[Claim, ...] = ()
    inputs: Tuple[Ref, ...] = ()


@dataclass(frozen=True)
class Corpus:
    documents: Dict[Ref, Document]
    current: Dict[str, int]
    permitted: FrozenSet[Ref]
    edges: Dict[AdjacencyKey, Tuple[Ref, ...]]


@dataclass
class Work:
    metadata: int = 64
    edges: int = 6
    openings: int = 4
    used: Counter = field(default_factory=Counter)

    def charge(self, unit):
        if self.used[unit] >= getattr(self, unit):
            raise BudgetExceeded(unit)
        self.used[unit] += 1


class BudgetExceeded(Exception):
    pass


def fixture():
    documents = {
        ENGINE: Document("original", "quartz sync release implements a fast selector",
                         (("engine", "selector present"),)),
        OVERVIEW: Document("original", "quartz sync release historical overview"),
        FORMAT: Document("original", "AMXR version 9 needs typed fields",
                         (("format", "typed fields required"),)),
        SUMMARY: Document("summary", "quartz sync release 9 overview", inputs=(ENGINE,)),
        BRIDGE: Document("bridge", "quartz sync AMXR release 9 bridge", inputs=(ENGINE, FORMAT)),
    }
    return Corpus(documents, {unit: revision for unit, revision in documents}, frozenset(documents), {
        (ENGINE, "semantic"): (FORMAT,),
        (ENGINE, "technical_lineage"): (SUMMARY,),
        (ENGINE, "evidence"): (OVERVIEW,),
        (FORMAT, "semantic"): (ENGINE,),
    })


def metadata(corpus, ref, work, current=True):
    work.charge("metadata")
    if ref not in corpus.permitted or (current and corpus.current.get(ref[0]) != ref[1]):
        return None
    return corpus.documents.get(ref)


def roots(corpus, ref, work, path=frozenset()):
    document = metadata(corpus, ref, work)
    if document is None or ref in path:
        return None
    if document.kind == "original":
        return {ref}
    if not document.inputs:
        return None
    result = set()
    for source in document.inputs:
        resolved = roots(corpus, source, work, path | {ref})
        if resolved is None:
            return None
        result.update(resolved)
    return result


def words(text):
    return set(re.findall(r"[a-z0-9._-]+", text.casefold()))


def discover(corpus, query, kinds, work, limit=2):
    terms = words(query)
    candidates = []
    for ref, record in corpus.documents.items():
        if record.kind not in kinds or roots(corpus, ref, work) is None:
            continue
        relevance = len(terms & words(record.text))
        if relevance:
            candidates.append((-relevance, ref))
    return [ref for _, ref in sorted(candidates)[:limit]]


def walk(corpus, initial, work, channel="semantic", depth=2):
    queue = deque((ref, 0) for ref in initial)
    seen = set(initial)
    discovered = []
    while queue:
        ref, level = queue.popleft()
        if level == depth:
            continue
        work.charge("metadata")  # Typed outgoing adjacency lookup.
        for target in corpus.edges.get((ref, channel), ()):
            work.charge("edges")  # Includes repeated and rejected typed targets.
            if target in seen:
                continue
            seen.add(target)
            if roots(corpus, target, work) is None:
                continue
            discovered.append(target)
            queue.append((target, level + 1))
    return discovered


ARMS = {
    "original": ({"original"}, False),
    "summary": ({"original", "summary"}, False),
    "bridge": ({"original", "bridge"}, False),
    "bounded_semantic": ({"original"}, True),
    "combined": ({"original", "bridge"}, True),
}


def execute(corpus, arm, work):
    kinds, expand = ARMS[arm]
    result = {"execution": "FINISHED_WINDOW", "evidence": "UNKNOWN",
              "candidates": [], "opened_roots": [], "conflicts": []}
    try:
        candidates = discover(corpus, QUERY, kinds, work)
        if expand:
            candidates.extend(walk(corpus, candidates, work))
        opened = {}
        for candidate in candidates:
            resolved = roots(corpus, candidate, work)
            if resolved is None:
                continue
            for root in sorted(resolved):
                if root in opened:
                    continue
                work.charge("openings")
                opened[root] = corpus.documents[root].claims
        values = {}
        for claim_set in opened.values():
            for aspect, value in claim_set:
                values.setdefault(aspect, set()).add(value)
        conflicts = sorted(aspect for aspect, distinct in values.items() if len(distinct) > 1)
        result.update(candidates=candidates, opened_roots=sorted(opened), conflicts=conflicts)
        if conflicts:
            result["evidence"] = "CONTRADICTORY"
        elif REQUIRED_ASPECTS <= values.keys():
            result["evidence"] = "SUFFICIENT"
    except BudgetExceeded:
        result["execution"] = "BUDGET_EXCEEDED"
    result["work"] = dict(sorted(work.used.items()))
    return result


def expect(condition, message):
    if not condition:
        raise AssertionError(message)


def assert_result(result, evidence, candidates, opened, conflicts=(), execution="FINISHED_WINDOW"):
    expect(result["evidence"] == evidence and result["execution"] == execution and
           result["opened_roots"] == sorted(opened) and result["candidates"] == list(candidates) and
           result["conflicts"] == list(conflicts), repr(result))
    if execution == "FINISHED_WINDOW":
        expect(result["work"].get("openings", 0) == len(opened), "root was opened twice")


def main():
    base = fixture()
    clean = {arm: execute(base, arm, Work()) for arm in ARMS}
    # Hand-written oracle; its expected references and outcomes never enter discovery.
    assert_result(clean["original"], "UNKNOWN", (ENGINE, OVERVIEW), (ENGINE, OVERVIEW))
    assert_result(clean["summary"], "UNKNOWN", (SUMMARY, ENGINE), (ENGINE,))
    assert_result(clean["bridge"], "SUFFICIENT", (BRIDGE, ENGINE), (ENGINE, FORMAT))
    assert_result(clean["bounded_semantic"], "SUFFICIENT", (ENGINE, OVERVIEW, FORMAT), (ENGINE, OVERVIEW, FORMAT))
    assert_result(clean["combined"], "SUFFICIENT", (BRIDGE, ENGINE, FORMAT), (ENGINE, FORMAT))
    expect(clean["bounded_semantic"]["work"]["edges"] == 2, "wrong channel or cycle handling")

    stale = Corpus({**base.documents, REPLACEMENT: Document("original", "format revision two")},
                   {**base.current, "format": 2}, base.permitted | {REPLACEMENT},
                   {**base.edges, (FORMAT, "supersession"): (REPLACEMENT,)})
    stale_result = execute(stale, "combined", Work())
    assert_result(stale_result, "UNKNOWN", (ENGINE, OVERVIEW), (ENGINE, OVERVIEW))
    expect(metadata(stale, FORMAT, Work(), current=False) == base.documents[FORMAT],
           "retained historical reads must not substitute a newer revision")
    expect(walk(stale, [FORMAT], Work(), channel="supersession", depth=1) == [REPLACEMENT],
           "explicit replacement lookup must not masquerade as semantic evidence")
    denied = replace(base, permitted=base.permitted - {FORMAT})
    denied_result = execute(denied, "combined", Work())
    assert_result(denied_result, "UNKNOWN", (ENGINE, OVERVIEW), (ENGINE, OVERVIEW))
    expect(metadata(denied, FORMAT, Work(), current=False) is None, "history bypassed authorization")
    missing = replace(base, documents={ref: doc for ref, doc in base.documents.items() if ref != FORMAT})
    missing_result = execute(missing, "bridge", Work())
    assert_result(missing_result, "UNKNOWN", (ENGINE, OVERVIEW), (ENGINE, OVERVIEW))

    conflicting = Corpus({**base.documents, REVIEW: Document("original", "audit finds a format exception",
                           (("format", "typed fields prohibited"),))}, {**base.current, "audit": 1},
                         base.permitted | {REVIEW}, {**base.edges, (ENGINE, "semantic"): (FORMAT, REVIEW)})
    conflict_result = execute(conflicting, "combined", Work())
    assert_result(conflict_result, "CONTRADICTORY", (BRIDGE, ENGINE, FORMAT, REVIEW),
                  (ENGINE, FORMAT, REVIEW), ("format",))
    # Candidate-local sufficiency is not a corpus-wide absence of conflict.
    missed_conflict = execute(conflicting, "bridge", Work())
    assert_result(missed_conflict, "SUFFICIENT", (BRIDGE, ENGINE), (ENGINE, FORMAT))

    exhausted = {}
    for key in ("metadata", "edges", "openings"):
        work = Work(**{key: 1})
        outcome = execute(base, "combined", work)
        assert_result(outcome, "UNKNOWN", (), (), execution="BUDGET_EXCEEDED")
        expect(outcome["work"][key] == 1, "wrong allowance was exhausted")
        exhausted[key] = outcome
    print(json.dumps({"scope": "synthetic_mechanism_only", "clean": clean, "stale": stale_result,
                      "denied": denied_result, "missing": missing_result, "contradiction": conflict_result,
                      "bridge_without_conflict_discovery": missed_conflict, "exhausted": exhausted,
                      "not_run": {"answer_correctness": "no model or answerer",
                                  "separate_reference_holdout": "run adaptive_reference_holdout.py for link controls",
                                  "real_corpus": "synthetic mechanism control only"}}, indent=2, sort_keys=True))


if __name__ == "__main__":
    main()
