"""Fixture-only fusion. Every fifth NFCorpus topic calibrates, never scores."""
import argparse
from pathlib import Path
import collections
import json
import time
import numpy as np
from analyze import summary, write
from audit import quality
from layout_lab import record
from prepare_nf import collection, require, sha

DEPTHS = (10, 16, 32, 64, 128, 256)


def fit(rankings, truth):
    # Regularized logistic map per source, one input feature (raw score).
    z = np.array([(score, truth[i].get(k, 0) > 0) for i in range(0, 323, 5)
                  for k, score in rankings[i]], dtype=float)
    mean, std = np.mean(z[:, 0]), np.std(z[:, 0])
    x = np.column_stack((np.ones(len(z)), (z[:, 0]-mean)/std))
    params = np.zeros(2)
    for _ in range(24):
        p = 1/(1+np.exp(-x @ params))
        hessian = (x.T * (p*(1-p))) @ x + np.eye(2)
        params -= np.linalg.solve(hessian, x.T @ (p-z[:, 1])+params)
    return [float(params[0]-mean*params[1]/std), float(params[1]/std)]

def fuse(local, depth, kind, mode, params):
    require(kind in ("raw", "calibrated", "rrf", "replica_control") and (kind != "raw" or mode == "exact"),
            "incompatible raw scores")
    start = time.perf_counter_ns()
    scores = {}
    seen = collections.defaultdict(list)
    for s, hits in enumerate(local):
        for i, (k, score) in enumerate(hits[:depth]):
            seen[k].append(s)
            if kind == "rrf":
                scores[k] = scores.get(k, 0.)+1/(61+i)
            elif kind == "replica_control":
                # Post-hoc attribution, not an independent vote for a replica.
                scores[k] = max(scores.get(k, 0.), 1/(61+i))
            else:
                if kind == "calibrated":
                    a, b = params[s]
                    score = a+b*score  # monotone log-odds
                scores[k] = max(score, scores.get(k, -np.inf))
    out = sorted(scores, key=lambda k: (-scores[k], k))
    return out, seen, (time.perf_counter_ns()-start)/1000


def contract_controls():
    # State labels below describe fixture outputs, not new completion enums.
    def compose(action, entries, limit):
        active, status = [], []
        for i, (required, authorized, trusted, fresh, pending, payload) in enumerate(entries):
            if not authorized or not trusted:
                state = "not eligible"
            elif not fresh:
                state = "stale"
            elif pending:
                state = "timeout"
            elif payload is None:
                state = "unavailable"
            elif len(active) >= limit:
                state = "fan-out exhausted"
            else:
                active.append((i, payload))
                state = "complete"
            status.append(state)
        missing = [row[0] for row, m in zip(entries, status) if m != "complete"]
        if not active or (missing and (any(missing) or action == "fail")):
            return ("unavailable", [], status)
        return ("partial" if missing else "complete", active, status)
    ok = [True, True, True, True, False, [3, 5]]
    tests = []
    for field, value, reason in ((1, False, "not eligible"), (2, False, "not eligible"),
                                 (3, False, "stale"), (4, True, "timeout"), (5, None, "unavailable"),
                                 (None, None, "fan-out exhausted")):
        bad = ok.copy()
        budget = 2 if field else 1
        if field:
            bad[field] = value
        require(compose("allow", [ok, bad], budget)[:2] == ("unavailable", []), "required failure")
        bad[0] = False
        result, active, status = compose("allow", [ok, bad], budget)
        require(result == "partial" and active == [(0, ok[5])] and status[1] == reason,
                "unexpected partial")
        require(compose("fail", [ok, bad], budget)[:2] == ("unavailable", []), "fail closed")
        tests.append(status)
    # Idempotent placement and direct lookup independent of search fan-out.
    placement = {}
    allowed = (0, 1)
    profiles = {0: np.array([1., 0]), 1: np.array([0., 1])}
    cursor = 0

    def choose(key, policy, generation, request):
        nonlocal cursor
        if key in placement:
            target, serial = placement[key]
            require(serial == generation and target in allowed, "invalid binding")
            return target
        if policy == "Explicit":
            k = request
        elif policy == "TagMatch":
            k = {"text": 1, "graph": 0}.get(request)
        elif policy == "RoundRobin":
            k = allowed[cursor % len(allowed)]
            cursor += 1
        elif policy == "SemanticMatch":
            k = max(allowed, key=lambda x: profiles[x] @ request)
        else:
            require(policy == "External", "unknown policy")
            k = request(allowed)
        require(k in allowed, "not eligible")
        placement[key] = (k, generation)
        return k

    require(choose("1", "Explicit", 7, 1) == 1 and
            choose("2", "RoundRobin", 7, None) == 0 and
            choose("2", "RoundRobin", 7, None) == 0 and
            choose("3", "RoundRobin", 7, None) == 1 and
            choose("4", "TagMatch", 7, "text") == 1 and
            choose("5", "SemanticMatch", 7, [1., 0.1]) == 0 and
            choose("6", "External", 7, min) == 0 and
            choose("6", "Explicit", 7, 1) == 0, "placement changed")
    for op in (lambda: choose("7", "External", 7, lambda _: 2),
               lambda: choose("8", "TagMatch", 7, "unknown"),
               lambda: choose("6", "Explicit", 8, 1),
               lambda: fuse([], 16, "raw", "mixed", []),
               lambda: fuse([], 16, "raw", "hetero", [])):
        try:
            op()
        except ValueError:
            continue
        raise AssertionError("invalid compatibility accepted")
    return dict(status=tests, placements=placement)


def evaluate(cfg):
    raw = cfg.folder
    receipt = json.loads((raw/"receipt.json").read_bytes())
    require(receipt["results"] == sha(raw/"samples.json") and receipt["rejected_stale"] and
            receipt["request"] == sha(raw/"request.json"), "foreign inputs")
    memberships = [set(x["members"]) for x in json.loads((raw/"request.json").read_bytes())["shards"]]
    require(set.union(*memberships) == set(range(3633)), "uncovered corpus")
    disjoint = receipt.get("disjoint", False)
    require(list(map(len, memberships))==([2650,680,303] if disjoint else [2650,980,483]),
            "unexpected placement")
    samples = json.loads((raw/"samples.json").read_bytes())["queries"]
    if cfg.projected:
        # Text-free replay only; topics.py validates this projection
        # against both independent per-topic result files.
        nf = json.loads(cfg.corpus.read_bytes())["nf"]
        truth = [{int(k):v for k,v in pairs.items()} for pairs in nf["grades"]]
        require(len(set(nf["ids"])) == len(nf["ids"]) == 323, "wrong topics")
    else:
        _, _, truth = collection(cfg.corpus)
    with np.load(cfg.oracle) as ref:
        teacher = ref["all_0_fp"][:, 5:15].astype(int)
        require(len(samples) == len(truth) == len(teacher) == 323 and
                np.array_equal(quality(teacher, truth), ref["all_0_fp"][:, 16:18]),
                "foreign federation labels")
    out = cfg.out
    out.mkdir(exist_ok=False)
    controls = contract_controls()
    # This invariant uses no relevance labels. Check all 323 queries,
    # including those reserved for calibration (not evaluation).
    for i, sample in enumerate(samples):
        for mode in ("mixed", "exact", "hetero"):
            for shard, allowed in zip(sample[mode], memberships, strict=True):
                ranked = shard["ranked"]
                keys = {k for k,_ in ranked}
                require(len(keys) == len(ranked) == 256 and keys <= allowed and
                        all(np.isfinite(score) for _,score in ranked) and
                        ranked == sorted(ranked,key=lambda p:(-p[1],p[0])), "invalid local list")
        hits = [shard["ranked"] for shard in sample["exact"]]
        top, _, _ = fuse(hits,10,"raw","exact",[])
        require(top[:10] == teacher[i].tolist(),"local top K cannot reconstruct global order")
    controls["exact_all"] = len(samples)
    evaluation = [i for i in range(len(samples)) if i % 5]
    qrels = [truth[i] for i in evaluation]
    gold = teacher[evaluation]
    target = quality(gold, qrels)
    result, raw_out, local_quality, fitted = [], {}, [], {}
    for mode in ("exact", "mixed", "hetero"):
        ranks = [[x["ranked"] for x in sample[mode]] for sample in samples]
        for rows in ranks:
            for s, ranking in enumerate(rows):
                require(len(ranking) == len(set(k for k, _ in ranking)) == 256 and
                        set(k for k, _ in ranking) <= memberships[s] and
                        sorted(ranking, key=lambda x: (-x[1], x[0])) == ranking, "invalid source results")
        params = [fit([r[s] for r in ranks], truth) for s in range(3)]
        fitted[mode] = params
        for s in range(3):
            use = [i for i in evaluation if any(k in memberships[s] and v > 0 for k, v in truth[i].items())]
            labels = [{k: v for k, v in truth[i].items() if k in memberships[s]} for i in use]
            scores = quality(np.array([[k for k, _ in ranks[i][s][:10]] for i in use]), labels)
            local = dict(mode=mode, shard=s, docs=len(memberships[s]), judged=len(use),
                         ndcg=scores[:, 0].mean(), mrr=scores[:, 1].mean())
            for metric in ("us", "bytes"):
                summary(local, metric, [samples[i][mode][s][metric] for i in evaluation])
            local_quality.append(local)

        for depth in DEPTHS:
            cases = ["rrf", "calibrated", "replica_control"]
            if mode == "exact":
                cases.append("raw")
            if mode == "mixed":
                cases.extend(["fp", "int8"])
                if depth > 16:
                    cases.extend(["fp64", "int864"])
            for case in cases:
                workspace = case not in ("rrf", "calibrated", "raw", "replica_control")
                rows, timings = [], []
                for i, labels in zip(evaluation, qrels, strict=True):
                    sample = samples[i]
                    ordering, provenance, us = fuse(ranks[i], depth, "rrf" if workspace else case, mode, params)
                    length = len(ordering)
                    values = dict(local=sum(r["us"] for r in sample[mode]), fusion=us,
                                  extra_read=0., score=0., payload=0, exposed=0)
                    if workspace:
                        cap = 64 if case.endswith("64") else depth*3
                        slot, = [v for v in sample["workspace"] if v["limit"] == cap and v["depth"] == depth]
                        pool = slot["ids"]
                        require(len(pool) == len(set(pool)) and set(pool) == set(ordering[:cap]),
                                "workspace identity or cap")
                        item = slot["fp" if case.startswith("fp") else "int8"]
                        top = item["top"]
                        values.update(fusion=slot["fusion_us"], extra_read=item["read_us"],
                                      score=item["score_us"], payload=item["workspace"], exposed=item["bytes"])
                    else:
                        pool, top = ordering, ordering[:10]
                    require(len(set(top)) == 10 and set(top) <= set(pool), "invalid merged results")
                    hits = len(set(top) & set(teacher[i]))
                    if case == "raw":
                        require(top == teacher[i].tolist(), "same-space raw top K insufficient")
                    positives = {k for k, v in labels.items() if v>0}
                    include = len(set(pool) & set(teacher[i]))
                    if case.startswith("fp"):
                        require(include == hits, "exact common lost teacher")
                    values.update(union=length, considered=len(pool),
                                  repeated_in_top=sum(len(provenance[k])>1 for k in top),
                                  repeated_in_union=sum(len(v)>1 for v in provenance.values()),
                                  diversity=len({s for k in top for s in provenance[k]}),
                                  teacher=include, final=hits,
                                  qrel_coverage=len(set(pool) & positives)/len(positives))
                    values["serial"]=sum(values[k] for k in ("local", "fusion", "extra_read", "score"))
                    timings.append(values)
                    rows.append(top)
                grades = quality(np.array(rows), qrels)
                if disjoint and case == "replica_control":
                    require(np.array_equal(rows, raw_out[f"{mode}_{depth}_rrf"][:, 1:11]),
                            "duplicate voting in partition")
                delta = grades-target
                raw_out[f"{mode}_{depth}_{case}"] = np.column_stack((evaluation, rows, grades, delta,
                                                 np.array([list(r.values()) for r in timings])))
                stat = dict(mode=mode, depth=depth, case=case, queries=len(grades),
                            ndcg=grades[:, 0].mean(), mrr=grades[:, 1].mean(),
                            ordered=int((gold==rows).all(axis=1).sum()),
                            worse=int((delta[:, 0]<-1e-12).sum()), large=int((delta[:, 0]<=-.1+1e-12).sum()))
                for k in timings[0]:
                    vals = [row[k] for row in timings]
                    if k in ("local", "fusion", "extra_read", "score", "serial"):
                        summary(stat, k, vals)
                    else:
                        stat[k] = np.mean(vals)
                result.append(stat)
    write(out/"merged.csv", result)
    write(out/"sources.csv", local_quality)
    np.savez_compressed(out/"topics.npz", **raw_out)
    record(out/"audit.json", dict(controls=controls, params=fitted, calibration=65,
           eval_count=len(evaluation), evaluation=evaluation,
           inputs=receipt, baseline=target.mean(axis=0).tolist(),
           columns=["topic"]+["id"+str(i) for i in range(10)]+["ndcg", "mrr", "delta", "delta_rr"]+
           list(timings[0]), script=sha(Path(__file__))))
    print(len(result), len(raw_out), len(evaluation), target.mean(axis=0))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("folder", "corpus", "oracle", "out"):
        p.add_argument(key, type=Path)
    p.add_argument("--projected", action="store_true", help="use topics.py projection as corpus")
    evaluate(p.parse_args())
