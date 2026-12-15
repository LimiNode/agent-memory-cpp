"""Paired independent checks for the --prepared C++ screen; no acceptance selection."""
import argparse
import hashlib
import json
from pathlib import Path
import runpy
import subprocess

import numpy as np

from compare_selected_lexical import FIXTURES, FIXTURE_SHA, INPUT_SHA, NAMES, model, ranks, require, send, sha, technical
from profile_selected_baseline import DIGEST

POLICIES = (*NAMES, "bm25_plus_log_n")
METHODS = ("reference", "linear", "heap", "dense")


def parse(path, words, n, df, prior):
    rows = {}
    for line in path.read_text().splitlines():
        fields = line.split()
        i, k, terms, count, visits, physical, unique = map(int, fields[:7])
        require(0 <= i < len(prior) and 0 <= k < len(POLICIES) and (i, k) not in rows, "key")
        query = words[2*n + i]
        found = {token for token in query if df[token]}
        require(terms == len(query) and unique == len(found) and visits == sum(df[query]) and
                physical == sum(df[list(found)]), "wrong term or posting accounting")
        metrics = np.array(fields[7:19], dtype=float).reshape((4, 3))
        require(np.isfinite(metrics).all() and (metrics >= 0).all() and
                (metrics[:, 1] >= count).all() and
                np.all(metrics[:, 1:] == np.floor(metrics[:, 1:])), "work ledger")
        pairs = [hit.split(":") for hit in fields[19:]]
        ids = [int(doc) - 1 for doc, score in pairs]
        scores = [float(score) for doc, score in pairs]
        require(len(set(ids)) == len(ids) == min(count, 100) and count <= n and
                all(0 <= j < n for j in ids) and all(0 < s < np.inf for s in scores), "hit")
        order = list(zip((-score for score in scores), ids, strict=True))
        require(order == sorted(order), "rank order")
        if k < len(NAMES):
            require((ids, scores, count, visits) == prior[i][k][:4], "pre-change regression")
        rows[i, k] = ids, scores, count, metrics, (terms, unique, visits, physical)
    require(len(rows) == len(prior)*len(POLICIES), "missing rows")
    return rows


def summary(values):
    return dict(zip(("p50", "p95", "p99", "max"),
                    np.percentile(values, [50, 95, 99, 100], axis=0).tolist(), strict=True))


def audit(data, work, baseline, name, suffix):
    docs, queries, positives, excluded = data
    n, q = len(docs), len(queries)
    original = send(baseline, name, data, None, 1.2, 0.5, verify=True)
    require(original[name+".input"] == DIGEST[name], "pre-change collection")
    output = work / f"{name}-{suffix}.rows"
    tokens = output.with_suffix(".words")
    require(sha(tokens) == sha(baseline / f"{name}.words"), "parser drift")
    words = [list(map(int, row.split())) for row in tokens.read_text().splitlines()]
    require(len(words) == 2*n + q, "query or corpus drift")
    tf, matrices, df = model(words, n, arms=POLICIES)
    prior = ranks(baseline / f"{name}.rows", n, q)
    rows = parse(output, words, n, df, prior)
    discount = 1 / np.log2(np.arange(2, 12))
    result = {"baseline": original, "sha256": sha(output), "tokens": sha(tokens), "rows": len(rows),
              "terms_distinct_visits_physical": summary([rows[i, 0][4] for i in range(q)])}
    # Retrospective cost stratum over genuine queries, without changing
    # either the judged population or the synthetic three-word control.
    if name == "cran":
        selected = [i for i in range(q) if rows[i, 0][4][0] <= 8]
        require(len(selected) == 19, "changed short-query cohort")
        times = np.stack([rows[i, 0][3] for i in selected])
        result["natural_short"] = dict(positions=[i+1 for i in selected],
            work=summary([rows[i, 0][4] for i in selected]),
            classic={m: summary(times[:, j]) for j, m in enumerate(METHODS)})
    for k, name in enumerate(POLICIES):
        metric, ndcg = [], []
        swaps, max_error = 0, 0.
        for start in range(0, q, 32):
            full = (tf[start:start+32] @ matrices[k]).toarray()
            for i, scores in enumerate(full, start):
                ids, actual, count, measured, _ = rows[i, k]
                metric.append(measured)
                scores[list(excluded[i])] = 0
                present = np.flatnonzero(scores > 0)
                require(len(present) == count and not set(ids).intersection(excluded[i]), "eligibility")
                expected = present[np.lexsort((present, -scores[present]))][:100]
                tolerance = max(2e-6, 2 * len(words[2*n+i]) * 2.0**-24)
                for j, score, e in zip(ids, actual, expected, strict=True):
                    err = max(abs(score - scores[j]), abs(score - scores[e])) / max(1., score)
                    require(err < tolerance, f"FP64 mismatch {i} {name} {err} >= {tolerance}")
                    max_error = max(max_error, float(err))
                swaps += int(list(expected[:10]) != ids[:10])
                gold = positives[i]
                if gold:
                    rel = np.array([j in gold for j in ids[:10]])
                    ndcg.append((discount[:len(rel)] @ rel) / discount[:min(10, len(gold))].sum())
                else:
                    require(not ids, "no-answer control")
        result[name] = {"FP64_top10_changed": swaps, "FP64_max_relative_error": max_error,
                        "ndcg10": float(np.mean(ndcg)), "judged": len(ndcg),
                        "us_capacity_scratch": {m: summary(np.asarray(metric)[:, idx, :])
                                                for idx, m in enumerate(METHODS)}}
    return result


def allocations(root, name, suffix, work, samples):
    """Match the isolated allocation probe to the uninstrumented old binary."""
    path = root / f"{name}-{suffix}.log"
    records = np.loadtxt(path, ndmin=2)
    counts = 8 if name == "tech" else 32
    require(records.shape == (counts, 21) and np.isfinite(records).all() and (records >= 0).all()
            and np.array_equal(records[:, 0], np.arange(counts)), "allocation rows")
    require((records[:, :15] == np.floor(records[:, :15])).all(), "invalid byte counters")
    hits = records[:, 1]
    require(np.array_equal(records[:, 2], hits - np.ceil(hits/7)), "admitted window")
    for pos in range(3, 15, 3):
        calls, size, largest = records[:, pos:pos+3].T
        require((size >= largest).all() and (calls*largest >= size).all(), "allocation ledger")
    require(sha(root / f"{name}-{suffix}.words") == sha(root / f"{name}-wall.words"), "cost tokens")
    baseline = [r.split() for r in (root / f"{name}-wall.rows").read_text().splitlines()]
    probes = [r.split() for r in (root / f"{name}-{suffix}.rows").read_text().splitlines()]
    keys = {(q, k) for q in range(counts) for k in range(4)}
    old = {(int(r[0]), int(r[1])): r[4:] for r in baseline}
    require(len(baseline) == len(keys) and set(old) == keys, "missing reference cost")
    seen = set()
    for r in probes:
        q, k = map(int, r[:2])
        require(0 <= q < counts and 0 <= k < 5 and (q, k) not in seen, "cost key")
        seen.add((q, k))
        if k < 4:
            require(old[q, k] == r[3:5] + r[19:], "cost probe changed rankings")
        if k == 0:
            require(hits[q] == int(r[3]), "allocation population")
    require(len(seen) == 5*counts, "missing cost")
    result = {"rows": counts, "sha256": sha(path), "hit_admit_allocations_and_k": summary(records[:, 1:])}
    if samples:
        wall = work / f"{name}.rows"
        measured = [r.split() for r in wall.read_text().splitlines()]
        require(sha(wall.with_suffix(".words")) == sha(root / f"{name}-wall.words"), "wall tokens")
        require(len(measured) == len(probes) and all(a[:7]+a[19:] == b[:7]+b[19:]
                for a, b in zip(measured, probes, strict=True)), "wall or probe drift")
        times = np.asarray([r[7:19] for r in measured if r[1] == "0"], dtype=float)
        require(times.shape == (counts, 12) and np.isfinite(times).all() and (times >= 0).all(),
                "invalid Classic timing")
        result["classic_us_capacity_scratch"] = {m: summary(times[:, 3*i:3*i+3])
                                                  for i, m in enumerate(METHODS)}
        result["timing_sha256"] = sha(wall)
    return result


def product(path):
    """Only uninstrumented full facade calls; warmup is not a recorded sample."""
    arms = ("stock", "taat", "daat", "linear", "heap", "dense")
    ledger = {(terms, k): {arm: [] for arm in arms} for terms in (3, 30) for k in (1, 10)}
    lines = path.read_text().splitlines()
    require(len(lines) == len(ledger) * 24 * len(arms), "incomplete facade run")
    for pos, record in enumerate(lines):
        block, column = divmod(pos, len(arms))
        group, trial = divmod(block, 24)
        terms, k = tuple(ledger)[group]
        arm = arms[(trial + 1 + column) % len(arms)]
        fields = record.split(",")
        require(len(fields) == 5 and fields[:4] == [str(terms), str(k), str(trial + 1), arm],
                "different facade trial")
        value = float(fields[-1])
        require(np.isfinite(value) and value > 0, "invalid facade timing")
        ledger[terms, k][arm].append(value)
    return dict(sha256=sha(path), samples=len(lines),
                us={f"{t}-K{k}": {m: summary(v) for m, v in trials.items()}
                    for (t, k), trials in ledger.items()})


def collect(args):
    """Write only new measurements. Keep baseline and telemetry separate."""
    args.work.mkdir(parents=True, exist_ok=False)

    def run(exe, source, prefix, log):
        require(not prefix.with_suffix(".rows").exists() and
                not prefix.with_suffix(".words").exists(), "refuse to overwrite")
        with log.open("xb") as file:
            subprocess.run([exe, source, prefix.with_suffix(".rows"), prefix.with_suffix(".words"),
                            "1.2", "0.5", "--prepared"], stdout=file, check=True)

    for i, facade in enumerate(args.facade or []):
        path = args.work / f"facade-{i}.csv"
        with path.open("xb") as file:
            subprocess.run([facade, "compare"], check=True, stdout=file)
        product(path)
        args.product.append(path)
    if args.samples:
        require(args.cost is not None, "missing allocation executable")
        for name in ("tech", "short", "arg"):
            source = args.allocations / f"{name}.input"
            prefix = args.allocations / f"{name}-{args.suffix}"
            run(args.cost, source, prefix, prefix.with_suffix(".log"))
            run(args.run, source, args.work / name, args.work / (name+".log"))
    for name in args.names:
        source = args.baseline / f"{name}.input"
        require(sha(source) == DIGEST[name], "pre-change collection")
        prefix = args.work / (name + ("-new" if name == "tech" else "-all"))
        run(args.run, source, prefix, prefix.with_suffix(".log"))


def main(args):
    require(not args.samples or args.allocations is not None, "paired probes missing")
    raw = args.reader.read_bytes().replace(b"\r\n", b"\n")
    require(hashlib.sha256(raw).hexdigest() == INPUT_SHA, "collection reader drift")
    read = runpy.run_path(str(args.reader))["read_collection"]
    for file, digest in FIXTURE_SHA.items():
        raw = (FIXTURES / file).read_bytes().replace(b"\r\n", b"\n")
        require(hashlib.sha256(raw).hexdigest() == digest, "fixture drift: " + file)
    require(len(set(args.names)) == len(args.names), "duplicate dataset")
    require(not (args.facade or args.cost) or args.run is not None, "executable without --run")
    require(args.suffix.isalnum(), "invalid measurement suffix")
    if args.run:
        collect(args)
    report = {}
    for name in args.names:
        data = technical() if name == "tech" else read(args.source, name)
        report[name] = audit(data, args.work, args.baseline, name, "new" if name == "tech" else "all")
    if args.product:
        report["facade"] = [product(path) for path in args.product]
    if args.allocations:
        report["allocations"] = {name: allocations(args.allocations, name, args.suffix, args.work, args.samples)
                                 for name in ("tech", "short", "arg")}
    print(json.dumps(report, indent=2, allow_nan=False, sort_keys=True))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for key in ("baseline", "work", "reader", "source"):
        cli.add_argument("--" + key, required=True, type=Path)
    cli.add_argument("--allocations", type=Path)
    cli.add_argument("--product", type=Path, action="append", default=[], help="compare-mode CSV; repeat per build")
    cli.add_argument("--run", type=Path, help="execute a prepared screen before auditing a new workspace")
    cli.add_argument("--cost", type=Path, help="separate allocation probe executable")
    cli.add_argument("--facade", type=Path, action="append", help="run full compare mode; repeat per build")
    cli.add_argument("--suffix", default="alloc2")
    cli.add_argument("--samples", action="store_true", help="pair allocation probes with uninstrumented samples")
    cli.add_argument("names", choices=["tech", "cran", "arg"], nargs="+")
    main(cli.parse_args())
