"""Blind replay and paired scoring. Only this stage reads evaluation labels."""

import argparse
import gzip
import json
import math
from collections import Counter, defaultdict
from dataclasses import replace
from pathlib import Path

import numpy as np

from corpus import EVENTS, TASKS, frontier, read
from local_model import digest, encode
from projection import extract, possible_links, stories
from receipts import UNKNOWN, norm, parse, references, verify
from run import make, natural, panel
from search import ARMS, CHARS, K


def dist(values):
    a = np.asarray(values, dtype=float)
    return dict(n=len(a), avg=a.mean().item(),
                **{f"p{k}": float(np.percentile(a, k, method="higher")) for k in (50, 95, 99)})


def paired(diff, families):
    # Draw entire families and take the question-weighted mean.
    groups = defaultdict(list)
    for x, cluster in zip(diff, families, strict=True):
        groups[cluster].append(x)
    rng = np.random.default_rng(5150)
    draws = rng.integers(len(groups), size=(10000, len(groups)))
    counts = np.asarray([len(v) for v in groups.values()])
    totals = np.asarray([sum(v) for v in groups.values()], dtype=float)
    means = totals[draws].sum(1) / counts[draws].sum(1)
    return dict(n=len(diff), clusters=len(groups), delta=float(np.mean(diff)),
                ci95=np.percentile(means, [2.5, 97.5]).tolist())


def alternatives(gold):
    return [set(map(int, alt.split("+"))) for alt in gold["supports"].split("/")
            if alt != "-"]


def ranking(ordered, gold):
    """Reward one complete alternative; duplicated evidence does not earn extra gain."""
    candidates = []
    for roots in alternatives(gold):
        ranks = [i for i, key in enumerate(ordered, 1) if key in roots]
        dcg = sum(1 / math.log2(i + 1) for i in ranks)
        ideal = sum(1 / math.log2(i + 2) for i in range(min(K, len(roots))))
        candidates.append((len(ranks) / len(roots), int(roots <= set(ordered)),
                           1 / min(ranks) if ranks else 0., dcg / ideal))
    return dict(zip(("recall", "complete", "rr", "ndcg"),
                    (max(col) for col in zip(*candidates))))


def judge(row, gold):
    q = TASKS[row["id"] - 1]
    answer, ids = parse(row)
    positive = bool(answer) and answer not in UNKNOWN
    known = gold["accepted"] != "?"
    accepted = {norm(a) for a in gold["accepted"].split("|")} if known else UNKNOWN
    correct = answer in accepted
    roots = [slot[1] for slot in row["slots"]]
    result = dict(id=q.id, family=gold["family"], slice=gold["slice"], known=known,
                  correct=int(correct), positive=int(positive), malformed=int(not answer),
                  abstain=int(answer in UNKNOWN))
    if known:
        result.update(ranking(roots, gold))
    if row["mode"] == "C":
        d = references(q, row)
        e = verify(q, row)
        complete = any(r <= {ev.id for ev in d.cited} for r in alternatives(gold))
        for name, admitted in (("C", True), ("D", d.status == "admit"), ("E", e.status == "admit")):
            result[name] = dict(accepted=int(admitted), claim=int(admitted and positive),
                                correct=int(admitted and correct),
                                backed=int(admitted and positive and correct and complete),
                                rejected_correct=int(not admitted and positive and correct),
                                unbacked=int(admitted and positive and not (correct and complete)))
        result.update(ref=d.status, meaning=e.status)
    return result


def rates(samples):
    return {key: sum(r[key] for r in samples) / len(samples) for key in
            ("correct", "malformed", "positive", "abstain")} | {"n": len(samples)}


def retrieval(samples):
    known = [r for r in samples if r["known"]]
    return {k: sum(r[k] for r in known) / len(known) for k in
            ("recall", "complete", "rr", "ndcg")} | {"n": len(known)}


def costs(rows):
    return dict(calls=len(rows), latency_ms=dist([r["ms"] for r in rows]),
                warm_us=dist([r["search_us"] for r in rows]),
                cached=sum(r["cost"]["prompt_tokens_details"]["cached_tokens"] for r in rows),
                tokens_in=sum(r["cost"]["prompt_tokens"] for r in rows),
                tokens_out=sum(r["cost"]["completion_tokens"] for r in rows),
                chars=dist([r["chars"] for r in rows]),
                finish=dict(Counter(r["finish"] for r in rows)))


def load_vectors(folder):
    with np.load(folder / "vectors.npz", allow_pickle=False) as data:
        return dict(zip(data["texts"].tolist(), data["matrix"], strict=True))



def replay(folder, calls, vectors):
    import hashlib
    from local_model import SCHEMA
    expected = Counter((q.id, arm, mode, q.question)
                       for q, arm, mode in list(panel()) + list(natural()))
    expected.update((q.id, "R4", "free_plan", q.question)
                    for q, arm, _ in natural() if arm == "R5" and q.question != TASKS[q.id - 1].question)
    assert Counter((r["id"], r["arm"], r["mode"], r["question"]) for r in calls) == expected
    plans = {}
    for r in calls:
        q = replace(TASKS[r["id"] - 1], question=r["question"])
        arm, mode = r["arm"], r["mode"]
        if mode in {"plan", "free_plan"}:
            plans[q.id, q.question] = r["output"].strip()[:180]
        new = make(q, arm, "plan" if mode == "free_plan" else mode, vectors,
                   plans[q.id, q.question] if arm == "R5" else "")
        assert len(r["slots"]) <= K and r["chars"] <= CHARS
        for key in ("slots", "prompt", "plan", "chars"):
            assert encode(new[key]) == encode(r[key]), (q.id, arm, mode, key)
        request = dict(messages=[dict(role="user", content=r["prompt"])], temperature=0.,
                       seed=2147, max_tokens=64, cache_prompt=False, stream=False,
                       chat_template_kwargs={"enable_thinking": False})
        if mode == "C":
            request["response_format"] = dict(type="json_object", schema=SCHEMA)
        assert hashlib.sha256(encode(request)).hexdigest() == r["request_sha256"]
    return dict(calls=len(calls), plans=len(plans), empty_plans=sum(not v for v in plans.values()),
                files={p.name: digest(p) for p in folder.iterdir() if p.is_file()})



def extraction():
    truth = {int(r["id"]): (tuple(r["subjects"].split(",")), r["origin"], r["topic"], r["state"])
             for r in read("extraction")}
    facts = {e.id: extract(e) for e in EVENTS}
    got = {i: (f.subjects, f.origin, f.topic, f.state) for i, f in facts.items() if f}
    correct = sum(truth.get(i) == row for i, row in got.items())
    pairs = [(43, 44, False), (44, 46, True), (43, 47, False), (46, 47, True),
             (43, 45, None), (44, 45, None), (70, 71, False), (1, 4, True)]
    identity = []
    for i, j, expected in pairs:
        a, b = EVENTS[i - 1].author, EVENTS[j - 1].author
        identity.append((expected, a == b if a and b else None))
    counts = dict(n=len(pairs), unresolved=sum(y is None for x, y in identity),
                  false_merge=sum(x is False and y is True for x, y in identity),
                  false_split=sum(x is True and y is False for x, y in identity),
                  unsafe_bind=sum(x is None and y is not None for x, y in identity))
    return dict(correct=correct, expected=len(truth), predicted=len(got), identity=counts,
                precision=correct / len(got), recall=correct / len(truth),
                f1=2 * correct / (len(got) + len(truth)),
                errors=sorted(i for i in set(truth) | set(got) if truth.get(i) != got.get(i)),
                subjects=sum(i in got and got[i][0] == v[0] for i, v in truth.items()),
                origin=sum(i in got and got[i][1] == v[1] for i, v in truth.items()))



def story_panel():
    targets = {11: ("stage", "open", {8}), 13: ("stage", "done", set()),
               14: ("stage", "reopen", {13}), 15: ("stage", "reopen", set()),
               16: ("thesis", "open", {16, 17}), 17: ("thesis", "delay", {16, 19}),
               18: ("run", "cancel", {19}), 19: ("thesis", "change", set()),
               59: ("loan", "promise", {56}), 60: ("loan", "done", set()),
               61: ("loan", "reopen", {58}), 62: ("study", "done", set()),
               63: ("study", "reopen", {61}), 65: ("driving", "open", set()),
               66: ("trip", "delay", {66}), 67: ("trip", "change", set())}
    results = []
    for i, (topic, state, eligible) in targets.items():
        q = TASKS[i-1]
        facts = list(filter(None, map(extract, frontier(q))))
        actual = stories(facts, q.focus, q.day)
        links = {f.source.id for f in possible_links(facts, q.focus, q.day)}
        results.append((i, actual.get(topic, (None,))[0] == state, links == eligible))
    return dict(n=len(results), state=sum(x for _, x, y in results),
                eligible=sum(y for _, x, y in results),
                errors=[i for i, x, y in results if not (x and y)])



def summarize(calls):
    labels = read("oracle")
    samples, raw = defaultdict(list), defaultdict(list)
    for r in calls:
        key = r["arm"] if r["mode"] == "C" else r["mode"]
        raw[key].append(r)
        if r["mode"] in ("C", "A", "B"):
            samples[key].append(judge(r, labels[r["id"] - 1]))
    for group in samples.values():
        group.sort(key=lambda r: r["id"])
    by_arm = {}
    slices = dict(author={"author", "speaker"}, time={"time", "condition", "modality"},
                  story={"concern", "linkage", "intent", "consent", "outcome", "state"},
                  inference={"proof", "nested"}, identity={"identity", "ambiguity"},
                  forbidden={"denial"})
    for key, group in samples.items():
        stats = {"answer": rates(group), "retrieval": retrieval(group),
                 "positive_tasks": rates([r for r in group if r["known"]]),
                 "unknown_tasks": rates([r for r in group if not r["known"]]),
                 "slices": {k: rates([r for r in group if r["slice"] in tags])
                            for k, tags in slices.items()}}
        if key not in {"A", "B"}:
            for gate in ("C", "D", "E"):
                stats[gate] = dict(sum((Counter(r[gate]) for r in group), Counter()))
            for field in ("ref", "meaning"):
                stats[field] = dict(Counter(r[field] for r in group))
        by_arm[key] = stats
    paired_stats = {}
    for trial, base in (("R0", "same"), ("R0", "none"), ("moved", "R0"), ("R1", "R0"),
                        ("R2", "R0"), ("R3", "R2"), ("D", "R3"), ("R4", "D"), ("R4", "R3"),
                        ("R4", "R0"), ("R5", "R4"), ("formal", "R4"), ("link", "R4"),
                        ("B", "A"), ("R4", "B")):
        stats = {}
        pairs = list(zip(samples[trial], samples[base], strict=True))
        for measure in ("correct", "recall", "complete"):
            deltas = [(a[measure] - b[measure], a["family"]) for a, b in pairs if measure in a]
            stats[measure] = paired(*zip(*deltas))
            stats[measure]["better"] = [a["id"] for a, b in pairs
                                        if measure in a and a[measure] > b[measure]]
            stats[measure]["worse"] = [a["id"] for a, b in pairs
                                       if measure in a and a[measure] < b[measure]]
        paired_stats[trial + "-" + base] = stats
    return dict(by_arm=by_arm, paired=paired_stats, samples=samples,
                costs={k: costs(rows) for k, rows in raw.items()})


def analyze(folder):
    with gzip.open(folder / "calls.jsonl.gz", "rt", encoding="utf-8") as file:
        calls = [json.loads(line) for line in file]
    checked = replay(folder, calls, load_vectors(folder))
    return dict(replay=checked, extraction=extraction(), stories=story_panel(),
                info=json.loads((folder / "inputs.json").read_bytes()),
                cost=json.loads((folder / "cost.json").read_bytes()), **summarize(calls))


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("use ordinary Python; replay assertions required")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("output", type=Path)
    options = parser.parse_args()
    result = analyze(options.folder)
    with options.output.open("xb") as target:
        target.write(encode(result) + b"\n")
    print(result["replay"])
    for name in sorted(result["by_arm"]):
        arm = result["by_arm"][name]
        print(name, round(arm["retrieval"]["recall"], 4),
              round(arm["answer"]["correct"], 4), arm.get("E", {}))
