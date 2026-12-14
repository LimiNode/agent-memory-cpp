#!/usr/bin/env python3
"""Deterministic, model-free mechanism controls; not a Product Search benchmark."""

import argparse
from collections import Counter
from dataclasses import dataclass, field
from fractions import Fraction
import hashlib
import json
from pathlib import Path
import re


ROOT = Path(__file__).resolve().parent
TOKEN = re.compile(r"[a-z0-9]+(?:[._-][a-z0-9]+)*")
ARMS = ("one_shot", "multi_query", "fixed", "adaptive", "selective", "population_scan")


def tokens(text):
    return set(TOKEN.findall(text.lower()))


def ref_key(reference):
    return f"{reference[0]}@{reference[1]}"


def facts_bytes(facts):
    return json.dumps(facts, ensure_ascii=False, sort_keys=True).encode()


def reference(doc):
    return doc["id"], doc["revision"], hashlib.sha256(facts_bytes(doc["facts"])).hexdigest()


def build_index(docs):
    # Offline fixture indexing reads fact payloads once to build digests.
    # Discovery receives only this prebuilt metadata, not fact bodies.
    return [(reference(doc), tokens(doc["terms"])) for doc in docs]


@dataclass
class Operation:
    docs: list
    index: list
    task: dict
    cap: dict
    work: Counter = field(default_factory=Counter)
    opened: dict = field(default_factory=dict)
    refusals: Counter = field(default_factory=Counter)
    exhausted: bool = False

    def charge(self, key, amount):
        if self.exhausted:
            return False
        if self.work[key] + amount > self.cap[key]:
            self.exhausted = True
            return False
        self.work[key] += amount
        return True

    def discover(self, query):
        if not self.charge("searches", 1):
            return []
        wanted = tokens(query)
        identifiers = {t for t in wanted if "-" in t and t.rsplit("-", 1)[-1].isdigit()}
        matches = []
        for ref, terms in self.index:
            if ref[0] in self.task.get("denied", []):
                continue
            self.work["ranked_documents"] += 1
            overlap = len(terms & wanted)
            if overlap and identifiers <= terms:
                matches.append((-overlap, ref))
        return [ref for _, ref in sorted(matches)[:self.cap["window"]]]

    def open(self, ref):
        if not self.charge("open_checks", 1):
            return
        doc_id, revision, digest = ref
        doc = next(d for d in self.docs if d["id"] == doc_id)
        if doc_id in self.task.get("denied", []):
            self.refusals["denied"] += 1
            return
        observed_revision = doc["revision"] + (doc_id in self.task.get("changed", []))
        if observed_revision != revision:
            self.refusals["changed_revision"] += 1
            return
        if doc_id in self.task.get("unavailable", []):
            self.refusals["unavailable"] += 1
            return
        if ref in self.opened:
            self.work["dedup_hits"] += 1
            return
        data = facts_bytes(doc["facts"])
        if doc_id in self.task.get("corrupt", []):
            data += b" "
        if not self.charge("decoded_bytes", len(data)):
            return
        if hashlib.sha256(data).hexdigest() != digest:
            self.refusals["digest_mismatch"] += 1
            return
        self.opened[ref] = json.loads(data)


def plan_context(opened, facets, byte_limit, complementary):
    """Compare packing only on the supplied opened pool, with owning facts."""
    picked, remaining, covered, used = {}, dict(opened), set(), 0
    while remaining:
        if complementary:
            # Prefer currently missing facets supplied by the task, not gold.
            ref = max(remaining, key=lambda r: len(remaining[r].keys() & (facets - covered)))
        else:
            ref = next(iter(remaining))
        facts = remaining.pop(ref)
        cost = len(facts_bytes(facts))
        if used + cost <= byte_limit:
            used += cost
            covered.update(facts)
            picked[ref] = facts
    return picked, used


def extract(opened, facets):
    values = {facet: {facts[facet] for facts in opened.values() if facet in facts} for facet in facets}
    if not values or any(len(v) != 1 for v in values.values()):
        return None
    return {f: next(iter(v)) for f, v in values.items()}


def fuse(branches, original, limit):
    """Each family contributes at most one reciprocal rank per revision."""
    per_family = {}
    for family, refs in branches:
        ranks = per_family.setdefault(family, {})
        for i, ref in enumerate(refs, 1):
            ranks[ref] = min(i, ranks.get(ref, i))
    scores = Counter()
    for ranks in per_family.values():
        for ref, rank in ranks.items():
            scores[ref] += Fraction(1, 60 + rank)
    # Reserve one slot for the original's lead instead of letting correlated
    # transformations push it out of the allowed window.
    ranked = list(original[:1])
    return (ranked + sorted(scores.keys() - set(ranked), key=lambda r: (-scores[r], r)))[:limit]


def execute(task, docs, index, cap, arm):
    op = Operation(docs, index, task, cap)
    cues = task["cues"]
    facets = set(cues)
    if arm == "population_scan":
        # A lower-layer counterexample, not an LLM long-context baseline.
        # No labels inform ordering; common open/byte caps still apply.
        eligible = [ref for ref, _ in index if ref[0] not in task.get("denied", [])]
        for ref in sorted(eligible):
            op.open(ref)
            if op.exhausted:
                break
    elif arm == "multi_query":
        original = op.discover(task["original"])
        branches = [("original", original)]
        for q in list(dict.fromkeys(cues.values()))[:cap["searches"] - 1]:
            if q != task["original"]:
                branches.append(("derived", op.discover(q)))
        for ref in fuse(branches, original, cap["open_checks"]):
            op.open(ref)
            if op.exhausted:
                break
    else:
        used = set()
        for query in dict.fromkeys([task["original"], *cues.values()]):
            used.add(query)
            for ref in op.discover(query):
                op.open(ref)
                if op.exhausted:
                    break
                if arm == "selective" and extract(op.opened, facets) is not None:
                    break
            if (op.exhausted or arm == "one_shot"
                    or (arm in ("adaptive", "selective") and extract(op.opened, facets) is not None)
                    or len(used) >= cap["searches"]):
                break
    pack, size = plan_context(op.opened, facets, cap["context_bytes"], arm == "selective")
    if op.exhausted:
        pack, size = {}, 0
    answer = extract(pack, facets)
    if answer != extract(op.opened, facets):
        # Packing cannot hide the fact that already-opened evidence disagreed.
        answer = None
    return {
        "answer": answer,
        "packed_evidence": [ref_key(r) for r in pack],
        "opened_evidence": [ref_key(r) for r in op.opened],
        "context_bytes": size,
        "coverage": "work_refused" if op.exhausted else "bounded_plan",
        "work": dict(op.work),
        "open_refusals": dict(op.refusals),
    }


def assess(result, gold):
    """External task oracle: no API back into search, packing or stopping."""
    packed = set(result["packed_evidence"])
    sufficient = any(set(roots) <= packed for roots in gold["support"])
    correct = result["answer"] == gold["answer"]
    if result["coverage"] == "work_refused":
        return "work_refused", False, None
    elif result["answer"] is None:
        outcome = "correct_unknown" if correct else "missed_closure"
    else:
        outcome = "verified_closure" if correct and sufficient else "false_closure"
    return outcome, sufficient, correct


def fixture_controls(fixture, index):
    docs, cap = fixture["records"], fixture["budget"]
    tasks = {t["id"]: t for t in fixture["tasks"]}
    task = tasks["identifier"]
    operation = Operation(docs, index, task, cap)
    original = operation.discover(task["original"])
    rewrite = operation.discover(task["rewrite"])
    hypothesis = operation.discover(task["hypothesis"])
    branches = [("original", original), ("derived", hypothesis)]
    fusion = fuse(branches, original, 1)
    assert [ref_key(x) for x in original] == ["nova-2@2"]
    assert Operation([], index, task, cap).discover(task["original"]) == original
    assert "nv-2" not in tokens(task["rewrite"]) and len(rewrite) == 2
    assert [ref_key(x) for x in hypothesis] == ["nova-20@1"]
    assert fusion == original and fuse(branches + [branches[-1]], original, 2) == fuse(branches, original, 2)

    selected_ids = {"quartz-command", "quartz-copy", "quartz-rule", "quartz-exception"}
    opened = {reference(d): d["facts"] for d in docs if d["id"] in selected_ids}
    facets = set(tasks["multi"]["cues"])
    # Same pool, whole-source bytes; tight cap admits three but not four.
    budget = sum(len(facts_bytes(f)) for f in opened.values()) - len(facts_bytes(next(iter(opened.values()))))
    relevance, _ = plan_context(opened, facets, budget, False)
    complement, _ = plan_context(opened, facets, budget, True)
    assert extract(relevance, facets) is None
    answer = extract(complement, facets)
    assert answer and answer["exception"] == "Do not upgrade a replica"
    assert extract(dict(reversed(list(complement.items()))), facets) == answer

    denied = Operation(docs, index, tasks["denied"], cap)
    private = next(d for d in docs if d["id"] == "ember-private")
    assert denied.discover(tasks["denied"]["original"]) == []
    denied.open(reference(private))
    assert not denied.opened and denied.refusals["denied"] == 1
    expected_size = len(facts_bytes(next(d["facts"] for d in docs if d["id"] == "lumen-id")))
    short_cap = {**cap, "decoded_bytes": expected_size - 1}
    short = execute(tasks["single"], docs, index, short_cap, "adaptive")
    assert short["coverage"] == "work_refused" and not short["opened_evidence"]
    assert short["answer"] is None and not short["packed_evidence"]

    # A deliberately overconfident stopping rule suppresses the contradiction.
    # The independent oracle must mark this as false closure, not success.
    risky = execute(tasks["conflict"], docs, index, fixture["budget"], "selective")
    assert risky["coverage"] == "bounded_plan" and risky["answer"] is not None
    narrow = execute(tasks["conflict"], docs, index, {**cap, "context_bytes": 16}, "adaptive")
    assert narrow["answer"] is None and len(narrow["opened_evidence"]) == 2 and len(narrow["packed_evidence"]) == 1
    cap_probe = Operation(docs, index, tasks["multi"], {**cap, "decoded_bytes": 1})
    # The next operation must not touch the index or evidence after refusal.
    hit = cap_probe.discover(tasks["multi"]["original"])[0]
    cap_probe.open(hit)
    before = cap_probe.work.copy()
    cap_probe.open(hit)
    assert cap_probe.exhausted and cap_probe.discover(tasks["multi"]["original"]) == []
    assert cap_probe.work == before and not cap_probe.opened
    return {"loss_of_identifier": True, "synthetic_branch_drift": True, "correlated_fusion_bound": True,
            "complementary_selection": True, "same_content_order_only": True, "refuse_denied": True,
            "one_short_decoded_budget": True, "latched_budget_refusal": True, "pack_cannot_hide_conflict": True,
            "discovery_without_source_reader": True,
            "premature_closure_counterexample": risky}


def main():
    if not __debug__:
        raise SystemExit("fixture assertions must stay enabled; run without -O")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fixture", type=Path, default=ROOT / "adaptive-evidence-fixture.json")
    parser.add_argument("--oracle", type=Path, default=ROOT / "adaptive-evidence-oracle.json")
    args = parser.parse_args()
    raw_fixture = args.fixture.read_bytes()
    raw_oracle = args.oracle.read_bytes()
    fixture, oracle = json.loads(raw_fixture), json.loads(raw_oracle)
    task_ids = [t["id"] for t in fixture["tasks"]]
    doc_ids = [d["id"] for d in fixture["records"]]
    if len(set(task_ids)) != len(task_ids) or set(task_ids) != oracle.keys() or len(set(doc_ids)) != len(doc_ids):
        raise ValueError("fixture IDs must be unique and task IDs must exactly match the oracle")
    index = build_index(fixture["records"])
    controls = fixture_controls(fixture, index)
    assert assess(controls["premature_closure_counterexample"], oracle["conflict"])[0] == "false_closure"
    report = {}
    for arm in ARMS:
        outcomes, work, errors, coverages = Counter(), Counter(), Counter(), Counter()
        sufficient = correct = assessed = 0
        for task in fixture["tasks"]:
            result = execute(task, fixture["records"], index, fixture["budget"], arm)
            outcome, support, accurate = assess(result, oracle[task["id"]])
            outcomes[outcome] += 1
            work.update(result["work"])
            errors.update(result["open_refusals"])
            coverages[result["coverage"]] += 1
            sufficient += support
            if accurate is not None:
                assessed += 1
                correct += accurate
        report[arm] = {"outcomes": outcomes, "support_sufficient": sufficient,
                       "extractor_correct": correct, "extractor_evaluated": assessed,
                       "execution_coverage": coverages, "work": work, "open_refusals": errors}
    assert report["adaptive"]["outcomes"] == {"verified_closure": 4, "correct_unknown": 6}
    assert report["selective"]["outcomes"]["false_closure"] == 1
    for reason in ("changed_revision", "unavailable", "digest_mismatch"):
        assert report["adaptive"]["open_refusals"][reason] > 0
    print(json.dumps({"scope": "MECHANISM_ONLY", "fixture_sha256": hashlib.sha256(raw_fixture).hexdigest(),
                      "oracle_sha256": hashlib.sha256(raw_oracle).hexdigest(),
                      "offline_index_payload_bytes": sum(len(facts_bytes(d["facts"])) for d in fixture["records"]),
                      "task_count": len(fixture["tasks"]), "controls": controls, "arms": report}, sort_keys=True))


if __name__ == "__main__":
    main()
