"""Audit #467 and compare the same 152 requests, inputs and admitted IDs."""
import argparse
import hashlib
import json
from pathlib import Path
import runpy
import zipfile

import numpy as np
from threadpoolctl import threadpool_limits

from r4_match_cascade import encode, inverse
from r4_match_prototype import FILES, judgments
from r4_match_quality import graded, loss, survival
from r4_match_windows import order
from r4_matched_sweep import controls
from r4_reconstruct_heads import CORPUS
from r4_screen_inputs import require, sha

T = Path(__file__).resolve().parent
RECEIPT = T.parents[1] / "guides/experiments/2026-10-03-fresh-packed-quality.result.json"
ROUTES = {"prototype_ivf": "prototype-ivf", "modern_r4": "modern-r4-prototype"}


def compare_teacher(source, names, old, current, order_key):
    require(old.shape == current.shape == (305, 128) and
            np.array_equal(np.sort(old), np.sort(current)) and
            np.array_equal(old[:, :10], current[:, :10]), "different full-corpus teacher")
    docs = np.memmap(source/"evaluation-document-vectors.f32", "<f4", mode="r").reshape(-1, 384)
    queries = np.fromfile(source/"evaluation-query-vectors.f32", "<f4").reshape(-1, 384)
    changed = {}
    for i in np.flatnonzero((old != current).any(axis=1)):
        # Reproduce the original full FP32 GEMV shape, not a dot on the
        # differing pair. Never let a tied cutoff drop a candidate.
        score = docs @ queries[i]
        top = np.flatnonzero(score >= np.partition(score, -128)[-128])
        ranked = sorted(top, key=lambda j: (-score[j], order_key(names[j])))[:128]
        require(np.array_equal(old[i], ranked), "cannot replay historical exact order")
        ix = np.flatnonzero(old[i] != current[i])
        union = np.union1d(old[i, ix], current[i, ix])
        precise = docs[union].astype("f8") @ queries[i]
        require(np.array_equal(order(union, precise)[:len(ix)], current[i, ix]), "FP64 order")
        changed[int(i)] = dict(ranks=(ix+1).tolist(), old=old[i, ix].tolist(),
                               current=current[i, ix].tolist(), ids=union.tolist(),
                               f32=score[union].tolist(), f64=precise.tolist())
    return changed


def inputs(args):
    source = args.raw / "legacy-tmp/native-ann-confirmation-v1/de-1m/e5"
    positives = judgments(source)
    receipt = json.loads(RECEIPT.read_bytes())
    archive = args.work / "old467/fresh-packed-quality-v9.zip"
    require(sha(archive) == receipt["bundle_sha256"] ==
            "5776eadb9c224ef776bddbf1c8470525337848f293d589e22a4ced025b1f2bd3", "archive lineage")
    queries, docs = ([json.loads(line)["id"] for line in (source/f"evaluation-{kind}-ids.jsonl")
                     .read_bytes().splitlines()] for kind in ("query", "document"))
    ordinal = {v: i for i, v in enumerate(docs)}
    require(len(ordinal) == 1_000_000 and len(set(queries)) == 305, "invalid IDs")
    labels = {q: {docs[j]: 1 for j in row if j >= 0}
              for q, row in zip(queries, positives, strict=True)}
    audit = runpy.run_path(str(T/"audit-fresh-packed-quality.py"))
    known = set(docs)

    def verify(stage, summary, count):
        actual = audit["check_stage"](stage, queries, known, labels, count)
        require(actual.keys() == summary.keys() and all(
            abs(v-summary[k]) <= 1e-12 if isinstance(v, float) else v == summary[k]
            for k, v in actual.items()), "aggregate mismatch")
        if count:
            return np.array([[ordinal[v] for v in r["ranked_ids"]] for r in stage["per_query"]])

    def take(name, pin):
        value = z.read("fresh-packed-quality-v9/"+name)
        require(hashlib.sha256(value).hexdigest() == pin, "mismatched release member")
        return value

    result = {}
    with zipfile.ZipFile(archive) as z:
        data = json.loads(take("fresh-packed-quality.result.json", receipt["result_sha256"]))
        src = data["source"]
        require(src == receipt["source"] and src["documents_sha256"] == CORPUS and
                src["queries_sha256"] == FILES["evaluation-query-vectors.f32"], "lineage mismatch")
        verify(data["exact_oracle"], receipt["exact_oracle"], None)
        exact = json.loads(take("fresh-exact.result.json", src["exact_result_sha256"]))
        require([r["query_id"] for r in exact["per_query"]] == queries, "exact query order")
        oracle = np.array([[ordinal[v] for v in r["top128_ids"]] for r in exact["per_query"]])
        check = args.work/"prototype-1/comparison.npz"
        require(sha(check) == "b584a5290b03440690fdc72d74ffdeba14ee074051e55df721ed318b273ec2bc",
                "different exact comparison")
        with np.load(check) as frozen:
            held = frozen["matched"]
            teacher = frozen["truth"]
        changed = compare_teacher(source, docs, oracle, teacher, audit["document_order_key"])
        for key, path in ROUTES.items():
            meta = src["candidate_streams"][key]
            manifest = json.loads(take(path+".route.manifest.json", meta["manifest_sha256"]))
            route = np.frombuffer(take(path+".candidates.i4", meta["sha256"]), "<i4").reshape(305, 5000)
            require(manifest["output_sha256"] == meta["sha256"] and
                    manifest["source_hashes"]["documents"] == CORPUS, "unbound candidate stream")
            stage, record = data["stages"][key], receipt["stages"][key]
            routed = verify(stage["route_exact_fp32"], record["route_exact_fp32"], 5000)
            short = verify(stage["thq_top128_exact_fp32"], record["thq_top128_exact_fp32"], 128)
            require(np.array_equal(np.sort(routed), np.sort(route)) and
                    all(np.isin(a, b).all() for a, b in zip(short, route, strict=True)), "wrong admitted IDs")
            outputs = {"route": routed[:, :10], "fp": short[:, :10]}
            for codec, summary in record["packed"].items():
                orders = verify(stage["packed"][codec], summary, 128)
                require(np.array_equal(np.sort(orders), np.sort(short)), "foreign finalist")
                outputs[codec] = orders[:, :10]
            print(key, "verified 305 original rankings per stage", flush=True)
            result[key] = (route, short, outputs, meta["sha256"])
    return held, positives, result, teacher, changed


def report(arms, population, labels, teacher):
    answer = {}
    for key, ids in arms.items():
        scores = graded(ids, labels)
        answer[key] = dict(ndcg=float(scores.mean()), survival=float(survival(ids, teacher).mean()),
                           paired=loss(graded(arms["fp"], labels), scores))
    return dict(n=len(teacher), emitted=float(survival(population, teacher).mean()), arms=answer)

def run(args):
    match, positives, history, truth, changed = inputs(args)
    docs, queries, full, labels = controls(args.raw)
    require(np.array_equal(truth[match, :10], full), "different matched teacher")
    routes = {k: v[0][match] for k, v in history.items()}
    keys = [np.union1d(left, right) for left, right in zip(*routes.values(), strict=True)]
    paths = encode(args, queries, keys)
    scores = inverse(args, paths, queries, keys)
    arms = {"fp": "fp", "pq": "tq1-pq8", "lsq32": "lsq32"}
    data = {}
    selected = {k: [] for k in routes}
    for path in routes:
        data[path] = {choice: {arm: [] for arm in arms} for choice in ("same", "updated")}
    for i, (ids, (cost, sides, _)) in enumerate(zip(keys, scores, strict=True)):
        query = queries[i].astype("f8")
        exact = docs[ids].astype("f8") @ query
        for path, population in routes.items():
            previous = history[path][1][match[i]]
            route = population[i]
            now = order(route, cost[np.searchsorted(ids, route)])[:128]
            selected[path].append(now)
            for label, top in (("same", previous), ("updated", now)):
                pos = np.searchsorted(ids, top)
                require(np.array_equal(ids[pos], top), "unknown finalist")
                for name, value in zip(arms, (exact, *sides), strict=True):
                    data[path][label][name].append(order(top, value[pos])[:10])
    output = dict(changed_teacher128=changed, requests=sum(map(len, keys)), modes={},
                  binary=sha(args.binary), runner=sha(Path(__file__)), scores=sha(args.out/"scores"))
    for mode, (route, short, original, digest) in history.items():
        fixed = {k: v[match] for k, v in original.items()}
        same, updated = ({a: np.stack(v) for a, v in group.items()} for group in data[mode].values())
        replaced = np.sort(selected[mode]) != np.sort(short[match])
        output["modes"][mode] = dict(
            input=digest, all=report(original, route, positives, truth[:, :10]),
            matched=report(fixed, route[match], labels, full),
            same=report(same, route[match], labels, full),
            updated=report(updated, route[match], labels, full),
            changed_filter=int(np.any(replaced, axis=1).sum()),
            changed_order={k: int(np.any(same[k] != fixed[v], axis=1).sum()) for k, v in arms.items()},
            changed_with_filter={k: int(np.any(updated[k] != fixed[v], axis=1).sum())
                                 for k, v in arms.items()})
    return output


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for key in ("raw", "work", "binary", "out"):
        cli.add_argument(key, type=Path)
    opt = cli.parse_args()
    with threadpool_limits(4):
        summary = run(opt)
    with (opt.out/"archive.json").open("x", encoding="utf-8") as file:
        json.dump(summary, file, allow_nan=False, sort_keys=True, indent=2)
    for name, result in summary["modes"].items():
        print(name, result["changed_filter"], result["changed_order"], result["changed_with_filter"])
