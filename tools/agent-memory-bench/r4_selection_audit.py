"""Unsealed replay: split K1 from emission, then reuse scored representatives.

The exhaustive scorer is an offline oracle. Only K1 and the explicitly
charged prefix rows may affect routing. Neither truth nor a relevance label
is available to choose(). The alternative changes no published profile.
"""
import argparse
from collections import Counter
from contextlib import ExitStack
import hashlib
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from r4_drift_full_pass import frozen_skips, receipt
from r4_screen_build import matrix
from r4_screen_inputs import read_collection, require, sha
from r4_screen_verify import metrics, read_rows
from r4_screen_verify_codecs import decode, float_column, frozen_identity
from r4_stage_losses import order

DEPTH = 128
FINAL = 10
WINDOWS = {"arg": "32152b7ed19726dd2ac2f90d5cd4aae70115ab79bd5e9adac7a1368b2a4e0855",
           "cran": "f740e89292f047c5b724900d80c528c888a932a6efe3743c3176504154ab8ff2"}


def attribute(truth, reachable, emitted, filtered, final):
    require(len(set(truth)) == len(truth) == FINAL, "teacher")
    previous = set(reachable)
    leaders = set(truth)
    left = [FINAL, len(leaders & previous)]
    for stage, expected in ((emitted, len(emitted)), (filtered, min(DEPTH, len(emitted))),
                            (final, min(FINAL, len(filtered)))):
        current = set(stage)
        require(len(current) == len(stage) == expected and current <= previous, "stage drift")
        left.append(len(leaders & current))
        previous = current
    return tuple(a-b for a, b in zip(left, left[1:]+[0]))


def choose(groups, scores, skip, width, cap, visits, reserve, tails=True):
    """Reuse up to reserve already-paid prefix scores, then visit novel tails.

    With reserve zero this is a strict, prefix-independent posting cap. With
    tails, skip exactly the scored prefixes in the visit pass. Insufficient
    coverage is visible as a shorter result, never padded or silently refilled.
    """
    require(0 <= reserve <= cap and visits >= 0 and width > 0, "selection budget")
    reps = np.concatenate([g[:width] for g in groups])
    selected = {}
    if reserve:
        pool = np.setdiff1d(reps, list(skip)).astype(np.int64)
        selected.update(dict.fromkeys(order(scores, pool, reserve)))
    work = 0
    for group in groups:
        for i in group[width if reserve and tails else 0:]:
            if work == visits or len(selected) == cap:
                return list(selected), (len(reps), work)
            work += 1
            if i not in skip:
                selected[int(i)] = None
    return list(selected), (len(reps), work)


def layouts(path, n, nq, means):
    """Read the three learned and three spherical partitions, including FF order."""
    with path.open(encoding="ascii") as f:
        require(next(f).split() == [str(n), str(nq)], "extent")
        for _ in range(nq):
            next(f)
        def stream(original):
            rows, centres = [], []
            for _ in range(int(next(f))):
                int(next(f))
                if not original:
                    centres.append(np.fromstring(next(f), sep=" ", dtype="<f4"))
                cell = np.fromstring(next(f), sep=" ", dtype=np.int64)
                require(len(cell) > 1 and cell[0] == len(cell)-1, "empty posting")
                rows.append(cell[1:])
            require(np.array_equal(np.sort(np.concatenate(rows)), np.arange(n)), "partition")
            return rows, np.asarray(centres)
        learned = [stream(True)[0] for _ in range(3)]
        stream(False)  # single 64-cell control
        surrogate = [stream(False) for _ in range(3)]
    split = np.cumsum([len(x) for x in learned])
    require(split[-1] == len(means), "K1 extent")
    return dict(r4=list(zip(learned, np.split(means, split[:-1]), strict=True)), ivf=surrogate)


def groups(streams, k1, scores, width, probes):
    heads = []
    at = 0
    for seed, (rows, _) in enumerate(streams):
        section = k1[at:at+len(rows)]
        require(len(section) == len(rows) and np.isfinite(section).all(), "K1 scores")
        for j in np.argsort(-section, kind="stable")[:probes]:
            best = scores[rows[j][:width]].max()
            require(np.isfinite(best), "prefix scores")
            heads.append((-best, seed, j, rows[j]))
        at += len(rows)
    require(at == len(k1), "K1 layout")
    return [h[3] for h in sorted(heads, key=lambda x: x[:3])]


def replay(rows, skip):
    ids = {}
    visits = 0
    for count, group in enumerate(rows, 1):
        visits += len(group)
        require(visits <= 4096, "unhandled native refusal")
        ids.update(dict.fromkeys(int(i) for i in group if i not in skip))
        require(len(ids) <= 1024, "native candidate cap")
        if len(ids) >= 512:
            break
    return list(ids), count, visits


def profile(streams):
    sizes = np.asarray([len(g) for rows, _ in streams for g in rows])
    return dict(cells=len(sizes), mean=float(sizes.mean()), max=int(sizes.max()),
                cv=float(sizes.std()/sizes.mean()), beyond32=int(np.maximum(sizes-32, 0).sum()),
                rows=int(sizes.sum()))


def delta(sums, tag, truth, rows, ids, work, values, gold, rerank="pq"):
    reps, visits = work
    filtered = order(values["thq"], ids, DEPTH)
    output = order(values[rerank], filtered, FINAL)
    exact = order(values["fp"], filtered, FINAL)
    require(set(exact) & set(truth) == set(filtered) & set(truth), "teacher subset drift")
    loss = attribute(truth, np.concatenate(rows), ids, filtered, output)
    row = sums.setdefault(tag, Counter())
    row.update(dict(zip(("k1", "selection", "thq", "rerank", "retained"), loss, strict=True)))
    row.update(queries=1, representatives=reps, visits=visits, emitted=len(ids),
               filtered=len(filtered), underfilled=int(len(ids) < 512))
    for k, count in (("rep", reps), ("visit", visits), ("candidate", len(ids))):
        row[k+"_peak"] = max(row[k+"_peak"], count)
    if gold is not None:
        row["ndcg_sum"] += metrics(output, gold, set(truth))[0]
        for key, pool in (("reachable", np.concatenate(rows)), ("candidate", ids),
                          ("shortlist", filtered), ("final", output)):
            row["positive_"+key] += len(gold.intersection(pool))
        row["positives"] += len(gold)
    return loss, filtered, output


def native_record(line, i, family, tails, memo, work, unique, ids, kept, finals):
    """Verify every ordered ID as well as both representative work counts."""
    data = line.split()
    reps, visits = work
    dots = unique if memo else reps
    header = [i, family, int(tails), int(memo), reps, dots, visits]
    require(data[:7] == list(map(str, header)), f"benchmark work drift {header}")
    times = list(map(float, data[7:14]))
    require(len(times) == 7 and all(0 <= t < float("inf") for t in times), "benchmark times")
    require(list(map(int, data[14:])) == ids + kept + sum(finals, []), f"native ID drift {header}")
    return [dots, *times, sum(times[:2]), sum(times[:3]) + times[4]]


def summarize(samples):
    names = ("dots", "rank", "select", "filter", "fp", "int8", "pq", "lsq32", "route", "route_thq_int8")
    a = np.array(samples)
    m = np.quantile(a, [0.50, 0.95, 0.99], axis=0, method="inverted_cdf")
    return dict(n=len(samples), mean_dots=float(a[:, 0].mean()),
                p50_p95_p99=dict(zip(names, m.T.tolist(), strict=True)))


def run(source, raw, work, name, judgments=None, measured=None):
    with ExitStack() as stack:
        streams = {path: stack.enter_context(path.open(encoding="ascii")) for path in measured or []}
        require(len(streams) == len(measured or []), "duplicate timing input")
        return audit(source, raw, work, name, judgments, streams)


def audit(source, raw, work, name, judgments, streams_in):
    training, layers = work/"training-1", work/"layers-1"
    native = work/f"native-{name}-3"
    routes = work/"routes-1"/f"{name}.routes"
    frozen_identity(training, layers, routes, native, name)
    prior = Path(__file__).resolve().parents[2]/"guides/experiments/r4-routing-recomposition.receipt.json"
    logs = native/"rows.txt"
    require(sha(logs) == json.loads(prior.read_bytes())["artifacts_sha256"][native.name+"/rows.txt"],
            "unapproved native results")
    n, queries = len(matrix(source, name)), matrix(source, name, True)
    skipped = frozen_skips(routes, name, n, len(queries))
    gold = [None]*len(queries)
    if judgments:
        _, _, gold, expected = read_collection(judgments, name)
        require(skipped == expected, "different exclusions")
    eval_row = decode(source, raw, layers, name, native)
    means = np.fromfile(layers/name/"means", "<f4").reshape(-1, 384)
    norms = float_column(np.fromfile(native/"side64.bin", "u1").reshape(-1, 64)[:, 60:])
    plan = layouts(routes, n, len(queries), means)
    ivf = np.vstack([v for _, v in plan["ivf"]]).astype(np.float64)
    stats, strata, differences = {}, {}, {}
    samples = {}
    digest = hashlib.sha256()
    for i, _, paths, short, scores in read_rows(logs, n, skipped):
        batches = {path: {(i+j) % 8: next(source_rows, "") for j in range(8)}
                   for path, source_rows in streams_in.items()}
        q, skip = queries[i], skipped[i]
        values = eval_row(q)
        truth = scores["flat", 0, "fp"][0][:10]
        eligible = np.setdiff1d(np.arange(n), list(skip)).astype(int)
        require(truth == order(values["fp"], eligible, 10), "teacher drift")
        coarse = dict(r4=values["fp"][n:], r4_ivf=ivf @ q,
                      coarse_pq=values["pq"][n:]*norms[n:], coarse_thq=values["thq"][n:])
        for tag, k1 in coarse.items():
            family = "ivf" if tag == "r4_ivf" else "r4"
            streams = plan[family]
            heads = groups(streams, k1, values["fp"], 32, 64)
            native_ids, counters = paths[tag]
            ids, postings, visits = replay(heads, skip)
            charges = sum(min(len(g), 32) for g in heads), visits
            require(ids == native_ids and counters[3:7] == [charges[0], postings, visits, 0],
                    f"{name}/{i}/{tag}: routing drift")
            loss, keep, final = delta(stats, "native/"+tag, truth, heads, ids, charges, values, gold[i])
            require(counters[7] == FINAL-loss[0], "coarse hit drift")
            for method in ("fp", "pq"):
                require(order(values[method], ids, FINAL) == scores[tag, 0, method][0][:FINAL],
                        f"{name}/{i}/{tag}: direct scoring drift")
            if tag == "r4":
                require(keep == short[tag, DEPTH][0] and final == scores[tag, DEPTH, "pq"][0][:FINAL],
                        "native ADC or reranking drift")
            digest.update(np.asarray([i, len(ids), *ids, *keep, *final], "<u4").tobytes())
            if tag not in ("r4", "r4_ivf"):
                continue
            # Diagnostic only. Identify lost leaders that were already scored.
            paid = set(np.concatenate([g[:32] for g in heads]))
            dropped = (set(truth) & paid)-set(ids)
            stats["native/"+tag]["paid_but_dropped"] += len(dropped)
            for method in ("fp", "tq", "lsq32", "int8"):
                delta(stats, f"rerank/{family}/{method}", truth, heads, ids, charges, values, gold[i], method)
            primary = {}
            for probes, width in ((64, 32), (64, 16), (32, 32), (32, 16)):
                if (probes, width) != (64, 32):
                    heads = groups(streams, k1, values["fp"], width, probes)
                for policy in ("scan", "rescue", "tails"):
                    label = f"budget/{family}/{probes}/{width}/{policy}"
                    got, cost = choose(heads, values["fp"], skip, width, 512, 640,
                                       0 if policy == "scan" else 64, policy == "tails")
                    require(not skip.intersection(got) and len(got) <= 512 and
                            cost[0] <= 3*probes*width and cost[1] <= 640, "budget exceeded")
                    _, kept, ranked = delta(stats, label, truth, heads, got, cost, values, gold[i])
                    digest.update(np.asarray([i, len(got), *got, *ranked], "<u4").tobytes())
                    if probes == 64 and width == 32:
                        matched = {"pq": ranked}
                        for method in ("fp", "int8", "lsq32"):
                            _, same, matched[method] = delta(
                                stats, f"matched/{family}/{policy}/{method}", truth, heads, got,
                                cost, values, gold[i], method)
                            require(same == kept, "different rerank input")
                            digest.update(np.asarray(matched[method], "<u4").tobytes())
                        if policy != "rescue":
                            tails = policy == "tails"
                            finals = [matched[key] for key in ("fp", "int8", "pq", "lsq32")]
                            for path, records in batches.items():
                                for memo in (False, True):
                                    code = 4*(family == "ivf") + 2*tails + memo
                                    record = native_record(records.pop(code), i, family, tails, memo,
                                                           cost, len(paid), got, kept, finals)
                                    key = f"{family}/{policy}/{'memo' if memo else 'repeat'}"
                                    samples.setdefault(path, {}).setdefault(key, []).append(record)
                        for method, result in matched.items():
                            hits = len(set(result) & set(truth))
                            if policy == "scan":
                                primary[method] = hits
                            else:
                                paired = differences.setdefault(f"{family}/{policy}/{method}", Counter())
                                paired[hits-primary[method]] += 1
                        # Descriptive strata only; unavailable to choose().
                        reachable = set(np.concatenate(heads))
                        for leader in truth:
                            bucket = "absent" if leader not in reachable else "paid" if leader in paid else "tail"
                            ends = strata.setdefault(f"{family}/{policy}/{bucket}", Counter())
                            ends.update(leaders=1, selected=int(leader in got), kept=int(leader in ranked))
        require(not any(batches.values()), "unverified record")
    require(all(next(rows, None) is None for rows in streams_in.values()), "extra benchmark row")
    for tag, row in stats.items():
        require(row["queries"] == len(queries) and
                sum(row[k] for k in ("k1", "selection", "thq", "rerank", "retained"))
                == FINAL*len(queries), "incomplete attribution")
        if tag.startswith("native/"):
            old = receipt()["windows"][name][tag.split("/")[1]]
            require((row["k1"]+row["selection"], row["thq"], row["rerank"], row["retained"])
                    == tuple(old[k] for k in ("missed_route", "lost_filter", "lost_final", "retained")),
                    "prior screen drift")
    require(all(sum(row.values()) == len(queries) for row in differences.values()), "unpaired queries")
    require(digest.hexdigest() == WINDOWS[name], "ordered selection drift")
    timings = [{"sha256": sha(path), "summary": {k: summarize(v) for k, v in batch.items()}}
               for path, batch in samples.items()]
    return dict(name=name, layouts={k: profile(v) for k, v in plan.items()}, strata=strata,
                native_timings_us=timings,
                paired_hit_deltas_vs_scan=differences,
                judgments=bool(judgments), windows_sha256=digest.hexdigest(), results=stats)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "raw", "work"):
        cli.add_argument(key, type=Path)
    cli.add_argument("name", choices=("cran", "arg"))
    cli.add_argument("--judgments", type=Path)
    cli.add_argument("--measured", type=Path, action="append", help="native selection.txt (repeatable)")
    with threadpool_limits(1):
        print(json.dumps(run(**vars(cli.parse_args())), allow_nan=False, sort_keys=True))
