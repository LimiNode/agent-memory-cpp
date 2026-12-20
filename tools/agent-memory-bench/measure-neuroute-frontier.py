#!/usr/bin/env python3
"""Measure a fixed K8/FF route grid against exact scores and an IVF surrogate."""

import argparse
import importlib.util
from pathlib import Path
import time

import numpy as np
from threadpoolctl import threadpool_limits

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("fusion", HERE / "verify-neuroute-r4-live.py")
fusion = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fusion)
live, require, read, sha = fusion.live, fusion.require, fusion.read, fusion.sha
SEEDS = live.SEEDS
BUDGETS = (128, 512, 528, 1024, 2048, 4096, 5000, 8192, 16384)
IVF_EXTENSION = {"deep": (32768, 65536, 131072, 262144), "tail": (393216,)}


def tick():
    return time.perf_counter_ns(), time.process_time_ns()


def elapsed(start):
    return [(x - y) / 1e6 for x, y in zip(tick(), start)]


def ranked(values, ids, n):
    require(0 < n <= len(values) == len(ids) and np.isfinite(values).all(), "bad top-k input")
    threshold = np.partition(values, len(values) - n)[-n]
    pool = np.flatnonzero(values >= threshold)
    return pool[np.lexsort((ids[pool], -values[pool]))[:n]]


def exact(data, held, teachers, out):
    # The historical oracle orders ties by the external ID, not the ordinal.
    ids = data["document_ids"]
    timings, results = [], []
    with threadpool_limits(limits=1):
        for i in held:
            start = tick()
            scores = data["documents"] @ data["queries"][i]
            results.append(ranked(scores, ids, 10))
            timings.append(elapsed(start))
    results = np.stack(results)
    print("FP32 top-10 unequal ranks", int((teachers != results).sum()), flush=True)
    require(np.array_equal(teachers, results), "exact teacher mismatch")
    np.savez(out / "exact.npz", top=results, timings=timings)


def ivf(data, out, cells=2048):
    import faiss

    # No held queries or teacher ids are used for fitting or assignment.
    seed = 20261220
    docs = data["documents"]
    subset = np.random.default_rng(seed).choice(len(docs), 81920, replace=False)
    start = tick()
    with threadpool_limits(limits=12, user_api="blas"), threadpool_limits(limits=1, user_api="openmp"):
        fit = faiss.Kmeans(384, cells, niter=12, seed=seed, spherical=True,
                           min_points_per_centroid=1)
        fit.train(docs[subset])
        model = fit.centroids.copy()
        train = elapsed(start)
        start = tick()
        owners = np.empty(len(docs), dtype=np.int32)
        for begin in range(0, len(docs), 8192):
            end = min(begin + 8192, len(docs))
            owners[begin:end] = np.argmax(docs[begin:end] @ model.T, axis=1)
    build = elapsed(start)
    counts = np.bincount(owners, minlength=cells)
    np.savez(out / "ivf.npz", model=model, order=np.argsort(owners, kind="stable").astype("<i4"),
             starts=np.r_[0, np.cumsum(counts[:-1])], counts=counts, training_rows=subset,
             train=train, assign=build, version=faiss.__version__)
    print("IVF build ms", train, build, "empty cells", int((counts == 0).sum()), flush=True)


def nested(data, held, args):
    """Time one query at a time; don't publish batched GEMM as latency."""
    multi = live.load("run-neuroute-address-multi-prototype")
    k8 = read(args.k8 / "k8.json")
    require(k8["query_indices"] == held, "K8 split differs")
    require(not any((args.out / f"nested-{seed}.npz").exists() for seed in SEEDS),
            "refusing to overwrite nested measurements")
    for seed, ref in zip(SEEDS, k8["seeds"], strict=True):
        folder = args.run / str(seed)
        table = dict(np.load(folder / "postings.npz"))
        owners = np.empty(len(data["documents"]), dtype="<u4")
        owners[table["order"]] = np.repeat(table["occupied"], table["counts"])
        require(live.k8.digest(owners) == ref["addresses"]["reference"], "bad topology")
        index = live.k8.scale.build_index(owners, 16)
        occupied, prototypes, counts, _ = multi.build_nested_prototypes(
            data["documents"], owners, index, 16)
        require(np.array_equal(occupied, table["occupied"]), "address row mismatch")
        saved = {}
        banks = {1: prototypes[0]}
        for k in (8, 16):
            valid = np.arange(k) < counts[:, None]
            banks[k] = prototypes[:k].transpose(1, 0, 2)[valid]
        require(live.k8.digest(banks[8]) == ref["prototype_sha256"], "K8 prefix changed")
        saved["models"] = np.asarray([live.k8.digest(banks[k]) for k in (1, 8, 16)])
        nested_orders(data["queries"][held], banks, counts, occupied, saved)
        np.savez(args.out / f"nested-{seed}.npz", **saved)
        print(seed, "one-query banks", [len(t) for t in banks.values()], flush=True)
        del banks, prototypes


def nested_orders(queries, banks, counts, occupied, saved):
    # Reuse the same 8,192 coarse rows, then gather only the active prefix
    # of each. Include gather and ordering in refinement; no FP32 shortcut.
    with threadpool_limits(limits=1):
        for k, refine in ((1, False), (8, False), (8, True), (16, True)):
            label = f"nested{k}" if refine else f"bank{k}"
            offsets = np.r_[0, np.cumsum(np.minimum(counts, k), dtype=np.int64)]
            rows, values, timings, work = [], [], [], []
            for i, query in enumerate(queries):
                start = tick()
                if refine:
                    coarse = saved["bank1_rows"][i]
                    spans = np.minimum(counts[coarse], k)
                    packed = (offsets[coarse, None] + np.arange(k))[np.arange(k) < spans[:, None]]
                    maxima = np.maximum.reduceat(banks[k][packed] @ query,
                                                 np.r_[0, np.cumsum(spans[:-1], dtype=np.int64)])
                    permutation = np.lexsort((occupied[coarse], -maxima))
                    top = coarse[permutation]
                    scores = maxima[permutation]
                    work.append(len(packed))
                else:
                    raw = banks[k] @ query
                    maxima = raw if k == 1 else np.maximum.reduceat(raw, offsets[:-1])
                    top = ranked(maxima, occupied, 8192)
                    scores = maxima[top]
                    work.append(len(raw))
                timings.append(elapsed(start))
                rows.append(top)
                values.append(scores)
            saved[label + "_rows"] = np.stack(rows).astype("<u4")
            saved[label + "_values"] = np.stack(values)
            saved[label + "_work"] = np.asarray(work)
            saved[label + "_bytes"] = banks[k].nbytes
            saved[label + "_times"] = np.asarray(timings)


def quality(data, position, top):
    labels = data["qrels"][data["query_ids"][position]]
    ids = data["document_ids"][top]
    score = live.k8.trainer.alignment.german.quality.dcg_at_10(ids, labels)
    mrr = next((1.0 / rank for rank, key in enumerate(ids, 1) if labels.get(key, 0) > 0), 0.)
    return np.array([score, mrr])


def tails(deltas):
    return {"lower_p05": float(np.percentile(deltas, 5)), "minimum": float(deltas.min()),
            "losses": int(np.sum(deltas < -1e-12)), "gains": int(np.sum(deltas > 1e-12)),
            "severe_losses": int(np.sum(deltas <= -0.1))}


def ivf_orders(queries, path):
    with np.load(path) as a:
        model = a["model"]
        table = {k: a[k] for k in ("starts", "order", "counts")}
    ids = np.arange(len(model))
    result, times = [], []
    for q in queries:
        start = tick()
        scores = model @ q
        order = np.lexsort((ids, -scores))
        result.append((order, scores[order]))
        times.append(elapsed(start))
    return [table], [result], np.asarray(times), np.full(len(queries), len(model)), model.nbytes


def routes(args, queries):
    yield "ivf2048", ivf_orders(queries, args.out / "ivf.npz")
    tables = [dict(np.load(args.run / str(s) / "postings.npz")) for s in SEEDS]
    banks = [dict(np.load(args.out / f"nested-{s}.npz")) for s in SEEDS]
    for label in ("bank1", "bank8", "nested8", "nested16"):
        orders = [list(zip(t[label + "_rows"], t[label + "_values"], strict=True)) for t in banks]
        parts = (label, "bank1") if label.startswith("nested") else (label,)
        timings = sum(t[p + "_times"] for t in banks for p in parts)
        work = sum(t[p + "_work"] for t in banks for p in parts)
        size = sum(int(t[p + "_bytes"]) for t in banks for p in parts)
        yield label, (tables, orders, timings, work, size)
    for k in (8, 16, 32):
        files = [args.run / str(s) / f"ff{k}" for s in SEEDS]
        raw = [fusion.pareto.read_orders(p.with_suffix(".order")) for p in files]
        results = [read(p.with_suffix(".json")) for p in files]
        size = sum(int(np.minimum(t["counts"], k).sum()) * 388 +
                   384 * ((len(t["counts"]) + 31) // 32 * 32 + 4)
                   for t in tables)
        for depth in live.DEPTHS:
            samples = [[r for r in result["samples"] if r["addresses_refined"] == depth]
                       for result in results]
            for group in samples:
                require([r["query"] for r in group] == list(range(len(queries))), "timing grid")
            work = np.sum([[len(t["counts"]) + r["representatives_scored"] for r in group]
                           for t, group in zip(tables, samples, strict=True)], axis=0)
            wall = np.sum([[r["coarse_ms"] + r["refine_ms"] for r in group]
                           for group in samples], axis=0)
            times = np.stack([wall, np.full_like(wall, np.nan)], axis=1)
            yield f"ff{k}-A{depth}", (tables, [t[depth] for t in raw], times, work, size)


def summarize(r, baseline):
    result = {"queries": len(r), "hits": int(r[:, 0].sum()), "recall": float(r[:, 0].mean()/10),
              "loss_histogram": np.bincount(10-r[:, 0].astype(int), minlength=11).tolist()}
    for column, name in enumerate(("ndcg", "mrr")):
        result[name] = float(r[:, column+1].mean())
        result[name + "_tail"] = tails(r[:, column+1] - baseline[:, column])
    for column, name in enumerate(("size", "visited", "entries", "route_dots", "pages4k"), 3):
        result[name] = float(r[:, column].mean())
    result["dots"] = float(r[:, 8].mean())
    for name, x in (("route", r[:, 9]), ("fusion", r[:, 10]), ("gather", r[:, 11]),
                    ("final", r[:, 12]), ("total", r[:, 9:13].sum(axis=1))):
        result[name + "_ms"] = np.percentile(x, [50, 95, 99]).tolist()
    result["cpu_ms"] = None if np.isnan(r[:, 13]).any() else float(r[:, 13].mean())
    return result


def evaluate(data, held, teachers, args):
    import psutil

    name = "ivf-" + args.deep_ivf if args.deep_ivf else "frontier"
    require(not (args.out / (name + ".json")).exists() and
            not (args.out / (name + ".npz")).exists(), "refusing to overwrite measurements")
    report = {"teacher_sha256": live.k8.digest(teachers), "source": sha(Path(__file__)),
              "queries": held, "activation": False, "arms": {}, "ivf": sha(args.out / "ivf.npz")}
    baseline = np.array([quality(data, i, row) for i, row in zip(held, teachers, strict=True)])
    doc_ids, docs = data["document_ids"], data["documents"]
    queries = data["queries"][held]
    process = psutil.Process()
    exact = dict(np.load(args.out / "exact.npz"))
    require(np.array_equal(teachers, exact["top"]), "wrong teacher")
    report["exact"] = {"quality": baseline.mean(axis=0).tolist(),
                       "internal": baseline[76:].mean(axis=0).tolist(),
                       "wall_cpu_ms": np.percentile(exact["timings"], [50, 95, 99], axis=0).tolist()}
    frozen = dict(np.load(args.run / "candidates.npz"))
    raw = {"baseline": baseline}
    with threadpool_limits(limits=1):
        for label, (tables, orders, timing, work, model) in routes(args, queries):
            case = {"model_bytes": model, "postings_bytes": sum(
                sum(t[k].nbytes for k in ("order", "counts", "starts")) for t in tables), "rows": {}}
            for limit in IVF_EXTENSION.get(args.deep_ivf, BUDGETS):
                results, matched = [], []
                before = process.io_counters()
                faults = process.memory_info().num_page_faults if hasattr(process.memory_info(), "num_page_faults") else None
                for j, (pos, query) in enumerate(zip(held, queries, strict=True)):
                    sources = [stream[j] for stream in orders]
                    now = tick()
                    pool, visits, entries = fusion.fuse(tables, sources, limit)
                    merge_ms, merge_cpu = elapsed(now)
                    if label.startswith("ff32-") and limit == 5000:
                        depth = label.split("-A")[1]
                        a, b = frozen["offsets_" + depth][j:j+2]
                        require(np.array_equal(pool, frozen["ids_" + depth][a:b]), "pool mismatch")
                    for ids, output in ((pool, results), (pool[:limit], matched)):
                        if len(pool) == limit and output is matched:
                            output.append(results[-1])
                            continue
                        start = tick()
                        vectors = docs[ids]
                        keys = doc_ids[ids]
                        gather, _ = elapsed(start)
                        selected = ids[ranked(vectors @ query, keys, 10)]
                        total, cpu = elapsed(start)
                        begin = ids.astype(np.int64) * 1536
                        pages = np.unique(np.r_[begin // 4096, (begin+1535) // 4096]).size
                        hits = np.intersect1d(selected, teachers[j]).size
                        output.append((hits, *quality(data, pos, selected), len(ids), visits, entries,
                                       work[j], pages, work[j]+len(ids), timing[j, 0], merge_ms,
                                       gather, total-gather, timing[j, 1]+merge_cpu+cpu))
                after = process.io_counters()
                key = str(limit)
                case["rows"][key] = {
                    "timed_window_read_bytes": after.read_bytes-before.read_bytes,
                    "page_faults": None if faults is None else process.memory_info().num_page_faults-faults}
                for mode, rows in (("soft", results), ("hard", matched)):
                    values = np.asarray(rows)
                    raw[label+"_"+key+"_"+mode] = values
                    case["rows"][key][mode] = summarize(values, baseline)
                    case["rows"][key][mode+"_internal"] = summarize(values[76:], baseline[76:])
            report["arms"][label] = case
            print(label, [r["hard"]["hits"] for r in case["rows"].values()], flush=True)
            if args.deep_ivf:
                require(label == "ivf2048", "expected IVF first")
                break
    with (args.out / (name + ".json")).open("xb") as f:
        f.write(live.k8.width.canonical(report))
    with (args.out / (name + ".npz")).open("xb") as f:
        np.savez(f, **raw)


def matched_work(data, held, teachers, args):
    """Match dot counts per query; no timing claim for inferred membership."""
    front = read(args.out / "frontier.json")
    require(front["queries"] == held and front["teacher_sha256"] == live.k8.digest(teachers),
            "different frontier split")
    with np.load(args.out / "ivf.npz") as index:
        cells = len(index["model"])
        sizes, order = index["counts"], index["order"]
        owner = np.empty(len(order), dtype=np.int32)
        owner[order] = np.repeat(np.arange(cells), sizes)
        offset = np.argsort(order) - index["starts"][owner]
    with threadpool_limits(1):
        _, (rankings,), *_ = ivf_orders(data["queries"][held], args.out / "ivf.npz")
    positions = []
    for targets, (rank, _) in zip(teachers, rankings, strict=True):
        starts = np.empty(cells, np.int64)
        starts[rank] = np.r_[0, np.cumsum(sizes[rank][:-1])]
        positions.append(starts[owner[targets]] + offset[targets] + 1)
    positions = np.stack(positions)
    for name in ("frontier", "ivf-deep", "ivf-tail"):
        recorded = read(args.out / (name + ".json"))
        require(recorded["queries"] == held, "wrong IVF measurement")
        for cap, sample in recorded["arms"]["ivf2048"]["rows"].items():
            require(sample["hard"]["hits"] == np.sum(positions <= int(cap)), "IVF grid drift")
    result = {"scope": "teacher membership only, dot slots not equal CPU time",
              "ivf_effective_ranks": np.sort(positions.ravel())[[1443, 1489, 1504]].tolist(),
              "same_slots_at_5000": {}}
    with np.load(args.out / "frontier.npz") as raw:
        for name in front["arms"]:
            if name == "ivf2048":
                continue
            table = raw[name + "_5000_hard"]
            require(np.all(table[:, 3] == 5000) and np.all(table[:, 6]+5000 == table[:, 8]),
                    "invalid logical score bill")
            quota = table[:, 8].astype(int) - cells
            if np.max(quota) > len(order):
                continue  # Exhaustive IVF would use fewer dots than this arm.
            count = np.sum(positions <= quota[:, None], axis=1)
            result["same_slots_at_5000"][name] = {
                "mean_dots": float(np.mean(table[:, 8])), "hits": int(np.sum(table[:, 0])),
                "ivf_reachable": int(np.sum(count)), "ivf_better": int(np.sum(count > table[:, 0])),
                "ivf_worse": int(np.sum(count < table[:, 0]))}
    with (args.out / "matched-work.json").open("xb") as f:
        f.write(live.k8.width.canonical(result))


def main(args):
    data, held = live.dataset_and_split(args.artifacts / "legacy-tmp/native-ann-confirmation-v1")
    report = read(args.run / "verified.json")
    with np.load(live.verified(args.run / "candidates.npz", report["candidates"])) as archive:
        teachers = archive["teachers"]
        require(held == archive["held"].tolist(), "wrong split")
    if args.paired:
        matched_work(data, held, teachers, args)
    elif args.nested:
        nested(data, held, args)
    elif args.prepare:
        args.out.mkdir(parents=True, exist_ok=False)
        exact(data, held, teachers, args.out)
        ivf(data, args.out)
    else:
        evaluate(data, held, teachers, args)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("artifacts", "run", "k8", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--prepare", action="store_true")
    mode.add_argument("--nested", action="store_true")
    mode.add_argument("--paired", action="store_true", help="match IVF and route dot counts")
    mode.add_argument("--deep-ivf", nargs="?", const="deep", choices=IVF_EXTENSION,
                      help="extend only the IVF quality grid")
    main(parser.parse_args())
