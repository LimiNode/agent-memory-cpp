"""Cross-check experimental ledgers against per-query arrays. Never open confirmation data."""
import argparse
import itertools
import json
from pathlib import Path

import numpy as np

from r4_match_cascade import ARMS, DEPTH, FAMILIES
from r4_match_codes import WINDOWS, windows
from r4_match_quality import graded, loss, survival
from r4_matched_sweep import DEPTHS, PIN, TARGETS, controls
from r4_reconstruct_heads import CORPUS, SEEDS
from r4_screen_inputs import require, sha


def read(path):
    return json.loads(path.read_bytes())


def eq(a, b):
    require(a.keys() == b.keys() and all(abs(a[k]-v) < 1e-12 for k, v in b.items()), "loss drift")


def summarize_route(z, depth, streams, target):
    sel = (z["target"] == target) & (z["streams"] == streams) & (z["depth"] == depth)
    require(np.array_equal(z["q"][sel], np.arange(152)), "missing or reordered request")
    reached, unique, visits, duplicate, coarse, hits, clipped = (
        z[k][sel] for k in ("reached", "unique", "visits", "duplicate", "coarse", "hits", "clipped"))
    require(np.array_equal(visits, unique+duplicate) and (duplicate >= 0).all() and
            np.array_equal(reached, unique >= target) and (coarse <= 10).all() and
            ((0 <= clipped) & (clipped <= hits) & (hits <= coarse)).all() and
            ((unique > 0) & (visits <= streams*1_000_000)).all(), "impossible route ledger")
    if depth == 8192 and streams == 3 and target == 5000:
        for i, size in enumerate(unique):
            row = z[f"q{i}"]
            require(row.shape == (size,) and len(np.unique(row)) == size and
                    row.min() >= 0 and row.max() < 1_000_000, "wrong window")
    return [int(v.sum()) for v in (reached, coarse, clipped, hits, z["refine"][sel],
                                    visits, unique, z["postings"][sel])]


def replay(directory, family, seed, binary):
    matrices = []
    for tag in ("k1", "k2"):
        parent = directory / f"{tag}-{family}-{seed}"
        record = read(parent / "receipt.json")
        require(record["queries"] == PIN["queries.f32"] == sha(parent / "queries") and
                record["means"] == sha(parent / "means") and record["sha256"] == sha(parent / "rows")
                and 0 <= record["max_pq_error"] < 2e-6 and 0 < record["rows"] <= 65536
                and (parent / "rows").stat().st_size == record["rows"]*(160 + 152*12)
                and (parent / "means").stat().st_size == record["rows"]*384*4,
                "changed address scores or inputs")
        matrices.append(record)
    a, b = matrices
    require(all(a[k] == b[k] for k in ("queries", "means", "sha256", "rows")) and
            b["binary"] == binary and b["interval_queries"] == 152, "incomplete K1 replay")
    return dict(**b, first_binary=a["binary"], first_error=a["max_pq_error"])


def routes(work, population, widths, raw):
    directory = work / "rebuilt"
    head = read(directory / "assignments.json")
    with np.load(work/"prototype-1/comparison.npz") as prototype:
        held = prototype["matched"]
    require(head["de1m"] == CORPUS and len(head["training_positions"]) == 153 and len(held) == 152
            and set(held) | set(head["training_positions"]) == set(range(305)),
            "assignment lineage")
    cells = read(work / population)
    joint = read(work / "joint-1/summary.json")
    supplied = read(work / "oldwindows-1/history.json")
    require(supplied["binary"] == joint["binary"] and
            supplied["output"] == sha(work / "oldwindows-1/scores"), "changed supplied-window replay")
    _, _, teacher, positive = controls(raw)
    truth = graded(teacher, positive)
    matrices = {f"{family}-{seed}": replay(directory, family, seed, joint["binary"])
                for family, seed in itertools.product(FAMILIES, SEEDS)}
    result = {}
    seen = 0
    for family, bits in itertools.product(FAMILIES, widths):
        prefix = f"{family}-{bits}"
        inputs = [cells[f"{prefix}-{seed}"]["layout"] for seed in SEEDS]
        labels = ["fp32"]
        if bits == 16:
            labels += [f"k1-{c}-{f}" for c in ("fp32", "thq", "tqpq") for f in ("int8", "fp16", "fp32")]
        for label in labels:
            path = directory / (prefix+"-"+label)
            info = read(path.with_suffix(".json"))
            require(info["inputs"] == inputs and info["family"] == family and
                    info["bits"] == bits and info["corpus"] == CORPUS and info["controls"] == PIN and
                    info["label"] == label and info["sha256"] == sha(path.with_suffix(".npz")),
                    "foreign topology")
            native = label != "fp32"
            if native:
                require(info["sha256"] == joint["source"][family+"-"+label], "rerank source")
                repeat = directory / path.name.replace("-k1-", "-k2-")
                pair = read(repeat.with_suffix(".json"))
                require(pair["label"] == label.replace("k1-", "k2-") and all(pair[k] == info[k]
                        for k in ("bits", "family", "inputs", "controls", "corpus", "count", "sha256"))
                        and pair["sha256"] == sha(repeat.with_suffix(".npz")), "route replay mismatch")
            with np.load(path.with_suffix(".npz")) as stored:
                z = dict(stored)
            axes = itertools.product([8192] if native else DEPTHS, [3] if native else (1, 2, 3), TARGETS)
            totals = [list(ax)+summarize_route(z, *ax) for ax in axes]
            require(len(z["q"]) == info["count"] == len(totals)*152, "incomplete sweep")
            result[path.name] = dict(input=info["sha256"], totals=totals)
            seen += len(z["q"])
    scores = {}
    changes = {arm: {cut: 0 for cut in DEPTH[1:]} for arm in ARMS}
    for name, digest in joint["files"].items():
        require(sha(work / "joint-1" / name) == digest, "changed joint output")
    with np.load(work / "joint-1/rankings.npz") as orders:
        for tag in joint["source"]:
            scores[tag] = []
            for n, arm in itertools.product(DEPTH, ARMS):
                top = orders[f"{tag}/{n}/{arm}"]
                require(top.shape == (152, 10) and (top < 1_000_000).all() and (top >= 0).all()
                        and np.all(np.diff(np.sort(top.astype("i8")), axis=1) > 0), "invalid top ten")
                s = joint["results"][tag][str(n)][arm]
                candidate = graded(top, positive)
                ref = graded(orders[f"{tag}/{n}/fp"], positive)
                eq(loss(ref, candidate), s["paired"])
                eq(loss(truth, candidate), s["total"])
                require(abs(candidate.mean()-s["ndcg"]) < 1e-12 and
                        abs(survival(top, teacher).mean()-s["survival"]) < 1e-12, "wrong ranking metrics")
                if n:
                    direct = orders[f"{tag}/0/{arm}"]
                    changes[arm][n] += int(np.any(top != direct, axis=1).sum())
                scores[tag].append([n, arm, s["survival"], s["ndcg"], s["paired"]["mean"],
                                    s["paired"]["worst"], s["total"]["worst"]])
        require(len(joint["source"]) == 20 and len(orders.files)*152 == joint["comparisons"] == 45600,
                "missing paired results")
    legacy = read(work / "replay407-2/receipt.json")
    address = read(work / "address-1/comparison.json")
    require(address["replay"] == legacy["replayed_address_stage"], "different historical executable")
    for family, data in address["comparison"].items():
        require(data["fp"] == result[family+"-16-fp32"]["input"], "different native comparison")
    return dict(observations=seen, training=head, population=cells, historical=legacy, native=address,
                matrices=matrices, changed_order=changes, supplied=supplied,
                side=read(work / "full-side-1/manifest.json"),
                visits=read(work / "paired-visits-1.json"), prototype=read(work / "prototype-1/comparison.json"),
                sweep_columns="A,streams,target,reached,coarse,clipped,hits,refine,visits,unique,postings",
                sweep=result, joint_columns="cut,arm,survival,ndcg,paired_mean,paired_max,total_max",
                joint={k: v for k, v in joint.items() if k != "results"}, scores=scores)


def final(work, name):
    root = work / "quality-3" / name
    meta = read(root.with_suffix(".json"))
    keys, sealed = windows(work / "windows-1", name)
    n = {"cran": 225, "arg": 1401, "de": 152}[name]
    require(meta["windows"] == WINDOWS[name] and meta["rows"] == len(keys) and
            meta["queries"] == n and meta["samples"] == sha(root.with_suffix(".npz")),
            "unpaired results")
    with np.load(root.with_suffix(".npz")) as stored:
        z = dict(stored)
    require(all(v.shape == (n,) and np.isfinite(v).all() and (v >= 0).all() and
                (v <= 1+1e-12).all() for v in z.values()), "invalid nDCG")
    data = {}
    cases = {}
    combos = sorted(k[:-4] for k in sealed if k.endswith("_ids"))
    require(sorted(meta["results"]) == combos, "missing route")
    expected = {"fp", "fp16", "int8", "int16", "ip8", "centroid", "rslm1", "rslm1cos", "tq"}
    for prefix in ("", "new_", "matched_") if name == "de" else ("", "new_"):
        expected.update(prefix+k for k in ("pq", "lsq32", "lsq48", "plsq4", "plsq6"))
    for route, depth in itertools.product(combos, DEPTH[1:]):
        item = meta["results"][route][str(depth)]
        require(set(item["arms"]) == expected, "missing arm")
        prefix = f"{route}_{depth}_"
        teacher, direct, ref = (z[prefix+k] for k in ("teacher", "route", "prefilter"))
        stage = item["stages"]
        eq(loss(teacher, direct), stage["route_loss"])
        eq(loss(direct, ref), stage["filter_loss"])
        require(np.array_equal(ref, z[prefix+"fp"]), "changed FP32 window")
        rows = {}
        for arm, v in item["arms"].items():
            current = z[prefix+arm]
            delta = loss(ref, current)
            eq(delta, v["paired"])
            eq(loss(teacher, current), v["total"])
            q = v["worst"]["ordinal"]
            require(int((ref-current).argmax()) == q and ref[q] == v["worst"]["before"]
                    and current[q] == v["worst"]["after"], "wrong counterexample")
            rows[arm] = [v["overlap"], v["ndcg"], *[delta[k] for k in
                ("mean", "p95", "p99", "worst", "above_05", "better", "worse")],
                *[v["absolute_error"][k] for k in ("mean", "p99", "worst")],
                v["changed_set"], v["changed_rank10"], v["flip_10_11"], v["worst"]["query"]]
            if depth == 128 and route in ("flat", "legacy") and arm != "fp":
                cases[arm] = v["worst"]
            if arm != "fp":
                for tag, size in (("half", 768), ("exact", 1536)):
                    cost = v[tag]
                    eq(loss(ref, z[prefix+arm+"_"+tag]), cost["paired"])
                    require(0 <= cost["calls"] <= n and cost["extra_bytes"] == cost["calls"]*20*size,
                            "unaccounted reads")
                    rows[arm].extend([cost["calls"], cost["paired"]["worst"]])
        data[f"{route}_{depth}"] = dict(stages=stage, rows=rows)
    return dict(corpus=name, n=n, ordinals=len(keys), source=meta["samples"], cases=cases,
                reconstruction_l2=meta["reconstruction_l2"], runner=meta["runner"],
                windows=WINDOWS[name], results=data, books=read(work/"fit-v1"/name/"training.json"),
                new=read(work/"fit-codes-1"/name/"recoded.json"),
                transfer=read(work/"transfer-3"/name/"recoded.json") if name == "de" else None)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("work", type=Path)
    cli.add_argument("part", choices=("routing", "quality"))
    cli.add_argument("output", type=Path)
    cli.add_argument("--raw", type=Path, help="frozen input root, required for routing")
    args = cli.parse_args()
    if args.part == "routing":
        if args.raw is None:
            cli.error("--raw is required for routing")
        summary = routes(args.work, "verified-population.json", [12, 14, 16, 18], args.raw)
    else:
        summary = dict(columns="overlap,ndcg,loss_mean,p95,p99,worst,above05,better,worse,"
                       "err_mean,p99,max,changed,rank10,flip,worst_id[,fp16_calls,worst,fp32_calls,worst]",
                       intervals=read(args.work/"intervals-1.json"),
                       datasets={name: final(args.work, name) for name in WINDOWS})
    with args.output.open("x", encoding="utf-8") as file:
        json.dump(summary, file, allow_nan=False, sort_keys=True, separators=(",", ":"))
