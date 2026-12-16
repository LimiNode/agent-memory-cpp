"""Independent score and coverage checks on native live query output."""
from collections import defaultdict
from pathlib import Path
import argparse
import json
import math
import time
from fractions import Fraction

import numpy as np
from threadpoolctl import threadpool_limits

from r4_screen_build import matrix
from r4_screen_inputs import read_collection, require, sha


FULL = {"r4", "ivf", "k16", "pq", "r4int8", "flat"}
METHODS = {"fp", "pq", "tq", "lsq32", "lsq48", "plsq4", "plsq6", "int8", "ip8",
           "rslm1", "rslm1cos", "thq", "direct384", "historical392"}
PROFILES = set(("ivf r4 k16 all16 k8 r4_ivf rp5 r4int8 cos8 int4 int5 int6 power5 mu5 "
                "thq thq_dense thq_hot tq pq lsq tq_cos pq_cos lsq_cos "
                "coarse_thq coarse_tq coarse_pq coarse_lsq fine_thq fine_tq fine_pq fine_lsq "
                "fine_thq16 fine_pq16 one two ordinal round").split())
DISCOUNT = [1 / math.log2(i+2) for i in range(10)]


def read_rows(path, n, suppressed):
    current = -1
    with path.open(encoding="ascii") as file:
        metadata = next(file).split()
        copies = next(file).split()
        require(metadata[0] == "M" and copies[0] == "B", "missing header")
        for line in file:
            group, seq, *parts = line.split()
            i = int(seq)
            if group == "P":
                require(i == current + 1 and len(parts) == 9, "query order")
                if current != -1:
                    yield current, prep, routes, short, scores
                current = i
                prep = list(map(float, parts))
                require(all(0 <= x < math.inf for x in prep), "nonfinite preparation")
                routes, short, scores = {}, {}, {}
                continue
            require(i == current and group in ("R", "S", "F"), "orphan row")
            tag = parts[0]
            key = tag
            if group == "R":
                target, offset, counters = routes, 9, parts[1:9]
            elif group == "S":
                key = tag, int(parts[1])
                target, offset, counters = short, 3, parts[2:3]
            else:
                key = tag, int(parts[1]), parts[2]
                target, offset, counters = scores, 4, parts[3:4]
            ids = list(map(int, parts[offset:]))
            require(key not in target and len(set(ids)) == len(ids), "duplicate row")
            require(not (set(ids) & suppressed[i]) and all(0 <= j < n for j in ids), "forbidden ID")
            counts = list(map(float, counters))
            require(all(0 <= x < math.inf for x in counts), "invalid accounting")
            target[key] = ids, counts
        require(current == len(suppressed)-1, "incomplete native screen")
        yield current, prep, routes, short, scores


def metrics(ids, gold, teacher):
    ok = [j in gold for j in ids[:10]]
    return (sum(w*b for w, b in zip(DISCOUNT, ok)) / sum(DISCOUNT[:min(10, len(gold))]),
            sum(ok) / len(gold), len(teacher.intersection(ids[:10])) / 10)


def hybrid(sparse, dense):
    # Integer tie-break over exact ordinals, not number-like text.
    rrf = defaultdict(Fraction)
    for branch in [sparse, dense]:
        for i, j in enumerate(branch[:100], 1):
            rrf[j] += Fraction(1, 60+i)
    return sorted(rrf, key=lambda x: (-rrf[x], x))[:10]


def sparse_rows(path, q, n, suppressed):
    first, cost = {}, {}
    for line in path.read_text().splitlines():
        pos, variant, _, daat, count, _, *pairs = line.split()
        i = int(pos)
        if int(variant):
            continue
        ids = [int(x.split(":")[0])-1 for x in pairs]
        require(i not in first and len(ids) == len(set(ids)) == min(100, int(count)) and
                all(0 <= j < n and j not in suppressed[i] for j in ids), "bad lexical input")
        first[i] = ids
        cost[i] = float(daat)
        require(0 <= cost[i] < math.inf, "invalid DAAT time")
    require(first.keys() == set(range(q)), "incomplete lexical input")
    return first, cost


def percent(values):
    return np.percentile(values, [50, 95, 99], axis=0).T.round(3).tolist()


def preparation(tag, method, depth, times):
    # Build each distinct table once for the query. These are isolated
    # component measurements in a shared screen, not wall-clock latency.
    keys = {"thq": (0,), "pq": (1,), "lsq32": (2,), "tq": (3, 4),
            "rslm1": (3, 5), "rslm1cos": (5,), "lsq48": (3, 6),
            "plsq4": (3, 7), "plsq6": (3, 8)}
    parts = set(keys.get(method, ()))
    if depth or "thq" in tag:
        parts.add(0)
    if "tq" in tag:
        parts.update((3, 4))
    if "pq" in tag:
        parts.add(1)
    if "lsq" in tag:
        parts.add(2)
    return sum(times[i] for i in parts)


def verify(args):
    name = args.name
    source = args.source
    docs = matrix(source, name)
    queries = matrix(source, name, True)
    n, q = len(docs), len(queries)
    _, texts, positive, suppressed = read_collection(source, name)
    path = args.native / "rows.txt"
    dense = docs.astype(np.float64)
    routes_by_name, final, prep_rows, hybrid_rows = defaultdict(list), defaultdict(list), [], defaultdict(list)
    if args.lexical:
        sparse, sparse_us = sparse_rows(args.lexical, q, n, suppressed)
    fusion_us = defaultdict(list)
    methods = {(t, depth, m) for t in PROFILES | {"flat"}
               for depth in ([0, 64, 128, 256] if t in FULL else [0])
               for m in (METHODS if t in FULL else {"fp", "pq"}) if not depth or m != "thq"}
    for i, prep, routes, shortlist, rows in read_rows(path, n, suppressed):
        require(routes.keys() == PROFILES and rows.keys() == methods and
                shortlist.keys() == {(t, depth) for t in FULL for depth in (64, 128, 256)}, "missing arms")
        prep_rows.append(prep)
        exact = dense @ queries[i].astype(np.float64)
        exact[list(suppressed[i])] = -np.inf
        top = np.argsort(-exact, kind="stable")[:100].tolist()
        require(rows["flat", 0, "fp"][0] == top, f"exact control {i}")
        teacher = set(top[:10])
        gold = positive[i]
        ref = metrics(top, gold, teacher)[0]
        require(routes["thq"][0] == routes["thq_hot"][0] == routes["thq_dense"][0], "cache mismatch")
        if args.lexical:
            hybrid_rows["bm25"].append(metrics(sparse[i], gold, teacher))
        for t, (ids, counters) in routes.items():
            coarse, fine, posting, evaluated, opened, visited, refusal, high = counters
            require(all(value.is_integer() for value in counters[3:]) and refusal in (0, 1)
                    and len(ids) <= min(1024, visited) and visited <= 4096 and high <= 10, "bad work")
            require((not refusal or not ids) and len(teacher.intersection(ids)) <= high, "unqualified candidates")
            routes_by_name[t].append((high/10, len(teacher.intersection(ids))/10, len(gold.intersection(ids))/len(gold),
                                      len(ids), max(0, len(ids)-512), len(teacher.intersection(ids[512:])),
                                      visited, opened, evaluated, refusal, len(ids) < 512, coarse, fine, posting))
        for (t, depth), (ids, _) in shortlist.items():
            parent = routes[t][0] if t != "flat" else range(n)
            require(len(ids) == min(depth, len(parent)) and set(ids) <= set(parent), "bad THQ subset")
            require(ids[:10] == rows[t, 0, "thq"][0], "THQ prefix mismatch")
            if depth > 64:
                earlier = shortlist[t, depth//2][0]
                require(ids[:len(earlier)] == earlier, "shortlist drift")
        for (t, depth, method), (ids, latency) in rows.items():
            parent = routes[t][0] if t != "flat" else range(n)
            before = shortlist[t, depth][0] if depth else parent
            require(len(ids) == min(len(before), 100 if t in FULL and method in ("fp", "pq") else 10)
                    and (t == "flat" and not depth or set(ids) <= set(before)), "bad rerank window")
            if method == "fp" and (t != "flat" or depth):
                expected = sorted(before, key=lambda x: (-exact[x], x))[:len(ids)]
                require(expected == ids, f"FP32 subset {i}/{t}/{depth}")
            key = f"{t}:{depth}:{method}"
            if t in FULL and method in ("pq", "fp") and not depth and args.lexical:
                started = time.perf_counter_ns()
                merged = hybrid(sparse[i], ids)
                fusion_us[key].append((time.perf_counter_ns()-started)/1000)
                hybrid_rows[key].append(metrics(merged, gold, teacher))
            values = metrics(ids, gold, teacher)
            route_cost = sum(routes[t][1][:3]) if t != "flat" else 0
            scan = shortlist[t, depth][1][0] if depth else 0
            final[key].append((*values, ref-values[0], (1 if t == "flat" and not depth else len(teacher.intersection(before))/10),
                               latency[0], scan, latency[0]+scan+route_cost,
                               latency[0]+scan+route_cost+preparation(t, method, depth, prep)))
    route_table = {}
    for key, items in routes_by_name.items():
        arr = np.asarray(items)
        row = dict(zip(("coarse_teacher", "teacher", "qrel_recall", "unique", "overshoot",
                        "teacher_in_overshoot", "visits", "lists", "reps", "refused_rate", "short_rate"),
                       arr.mean(axis=0).round(8), strict=False))
        row["refused"] = int(arr[:, 9].sum())
        row["coarse_fine_open_us"] = percent(arr[:, -3:])
        row["route_us"] = percent(arr[:, -3:].sum(axis=1))
        route_table[key] = row
    table = {}
    for key, items in final.items():
        arr = np.asarray(items)
        t = key.split(":")[0]
        worst = int(np.argmax(arr[:, 3]))
        good = (arr[:, 3].mean() <= .01 and arr[worst, 3] <= .25 and
                arr[:, 4].mean() >= .95 and (t == "flat" or route_table[t]["refused"] == 0))
        table[key] = {**dict(zip(("ndcg10", "recall10", "teacher10", "mean_loss", "pre_final_teacher"),
                                arr.mean(axis=0).round(8))),
                      "worst_loss": arr[worst, 3], "worst_id": texts[worst][0],
                      "score_shortlist_sum_us": percent(arr[:, 5:8]),
                      "with_shared_preparation_us": percent(arr[:, 8]), "quality_only_pass": bool(good)}
    combined = {}
    for key, items in hybrid_rows.items():
        results = np.array(items)
        delay = np.array([sparse_us[i] for i in range(q)])
        if key != "bm25":
            delay += np.array(final[key])[:, 8] + fusion_us[key]
        losses = np.asarray(final["flat:0:fp"])[:, 0] - results[:, 0]
        worst = int(np.argmax(losses))
        combined[key] = {"ndcg_recall_teacher": results.mean(axis=0).round(8).tolist(),
                         "worst_loss": losses[worst], "worst_id": texts[worst][0],
                         "serial_components_us": percent(delay),
                         "python_fusion_us": percent(fusion_us[key]) if key != "bm25" else None}
    return {"scope": "native live in-memory; no Product or release pass", "dataset": name,
            "q": q, "n": n, "sha": sha(path), "code": sha(Path(__file__)),
            "lexical_sha": sha(args.lexical) if args.lexical else None, "prepare_us": percent(prep_rows),
            "routes": route_table, "final": table, "rrf": combined}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("name")
    parser.add_argument("native", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--lexical", type=Path)
    args = parser.parse_args()
    with threadpool_limits(1):
        report = verify(args)
    with args.out.open("x", encoding="utf-8") as file:
        json.dump(report, file, sort_keys=True, indent=2, allow_nan=False)
    print(report["q"], len(report["routes"]), len(report["final"]), report["final"]["r4:0:pq"])
