"""Build disposable screen inputs. No qrels, fitting queries or scored pools in routing."""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import re
import sys
import time

import numpy as np
from threadpoolctl import threadpool_limits

from prepare_nf import collection, require, sha


# First 32 rows of the fixed 152-query DE order, not an outcome-selected subset.
DE = "d4f67ebe91faa159eaaeb7884281ad0d0057c27cdb67c4007f260c6442636007"
DE_Q = "fa6c467e01bbe8a8e725d75fd5ac84c90008235be921c4a4d360d756d0d0d7b2"
HOLD = "94c1c40d12bd9c2291f6375993c0b82fb4f43c25f1d3d670b8f7d58033d3db93"
NF = "be1b7b6681726a9c0b1217272d4910208b8c97d9c174f82e4479cf7c4884d149"
NF_Q = "7b85f791619e06b11e864d8188d2a6cbc44de1033e82e73cf99f7592c56dae06"
LIVE = json.loads(Path(__file__).with_name("live_inputs.json").read_bytes())
ORIGINAL_MEANS = {
    2026082701: "0695dbf80776ed1168edfb928e77084eab34525647e59d3b6c550931af852896",
    2026082702: "4e125a151697b9ba5a4f884c920e7a6d5c7e8709b78129ee25b63947785d1d4b",
    2026082703: "96aed5b3c10f9b4c334b11c68c8fd43e0c4612ed28d39689be05b1d9c3cf543c",
}


def duration(t):
    return round(time.perf_counter()-t, 6)


def check_order(order):
    # Bind qrel lookup to the first 32 held ordinals, not merely to
    # another manifest repeating a (possibly reordered) index array.
    require(len(order) == 32 and all(type(i) is int and 0 <= i < 305 for i in order) and
            hashlib.sha256(np.asarray(order, dtype="<u4")).hexdigest() ==
            "745f080cad9995a0ae9af47e2afb1024f165799df974e54345059f50854a721c",
            "wrong held ordinals")


def dump(root, name, data):
    path = root / name
    with path.open("xb") as f:
        data.tofile(f)
    return path.as_posix()


def checked(path, expected):
    require(sha(path) == expected, str(path))
    return path


def tokens(text):
    return re.findall(r"\w+", text.casefold())


def lexical(root, inputs):
    docs, queries, _ = collection(inputs)
    lists = defaultdict(list)
    total = 0
    for i, doc in enumerate(docs):
        words = tokens(doc)
        for word, count in Counter(words).items():
            lists[word].append((i, count, len(words)))
        total += len(words)
    with (root/"lexical.bin").open("xb") as f:
        for term in sorted(lists):
            data = term.encode("utf-8")
            f.write(len(data).to_bytes(4, "little"))
            f.write(data)
            f.write(len(lists[term]).to_bytes(4, "little"))
            np.asarray(lists[term], dtype="<u4").tofile(f)
    return dict(total=total, terms=[tokens(s) for s in queries], vocab=len(lists))


def build_ivf(docs, cells):
    import faiss

    # Same fitting policy as the transfer control, blocked assignment to
    # bound the scratch size instead of forming an N x cells matrix.
    model = faiss.Kmeans(384, cells, niter=12, seed=20261220, spherical=True,
                         min_points_per_centroid=1)
    model.train(docs)
    centers = model.centroids.copy()
    assignment = np.concatenate([(docs[i:i+4096] @ centers.T).argmax(axis=1)
                                 for i in range(0, len(docs), 4096)])
    return dict(order=assignment.argsort(kind="stable"), counts=np.bincount(
                assignment, minlength=cells), mean=centers)


def write_table(out, label, table):
    counts = table["counts"].astype("<u4")
    order = table["order"].astype("<u4")
    require(counts.sum() == len(order) and np.array_equal(np.sort(order), np.arange(len(order))),
            "wrong population")
    return dict(counts=dump(out, label+".counts", counts),
                order=dump(out, label+".order", order),
                cells=len(counts), longest=int(counts.max()))


def make_routes(args, docs, nf):
    import r4_transfer_controls as transfer
    from r4_screen_build import SEEDS

    out = args.out
    n = len(docs)
    bits = 8 if nf or n <= 10000 else 16
    cells = 256 if nf else min(2048, max(8, n // 32))
    t = time.perf_counter()
    ivf = build_ivf(docs, cells)
    ivf_fit = duration(t)
    flat = write_table(out, "ivf", ivf)
    flat.update(mean=dump(out, "ivf.mean", ivf["mean"]), fit_s=ivf_fit, total_s=duration(t))
    print("IVF", ivf_fit, flush=True)
    seeds = []
    layouts = transfer.tables(args, "nf" if nf else "de", docs, f"transfer{bits}")
    for seed in SEEDS:
        t = time.perf_counter()
        if n == 1000000:
            # The full-scale layout already exists and is pinned by #818.
            old = args.run / str(seed)
            for name, digest in LIVE[str(seed)].items():
                checked(old/name, digest)
            with np.load(old/"postings.npz") as p:
                table = dict(p)
            a = np.empty(n, "<u4")
            a[table["order"]] = np.repeat(table["occupied"], table["counts"])
            table["addresses"] = a
        else:
            table = next(layouts)
        fit = duration(t)
        label = str(seed)
        item = write_table(out, label, table)
        if n == 1000000:
            item.update(coarse=(old/"coarse.i8").as_posix(), scale=(old/"scale.f32").as_posix(),
                        fine=(old/"ff32.u8").as_posix(), reuse=True)
            # Paired format control. Keep the same groups, representative IDs
            # and posting order as the packed replay. No fitting on queries.
            timing = time.perf_counter()
            counts = np.minimum(table["counts"].astype(np.int64), 16)
            ids = np.concatenate([table["order"][i:i+c]
                                  for i,c in zip(table["starts"],counts,strict=True)])
            first = np.r_[0, counts[:-1].cumsum()]
            mean = (np.add.reduceat(docs[ids], first, axis=0)/counts[:, None]).astype("<f4")
            require(hashlib.sha256(mean).hexdigest() == ORIGINAL_MEANS[seed], "changed coarse centers")
            item.update(mean=dump(out, label+".mean", mean), control_s=duration(timing))
        else:
            item.update(mean=dump(out, label+".mean", table["mean"]), reuse=False)
        item.update(load_or_fit_s=fit, total_s=duration(t))

        t = time.perf_counter()
        idx = transfer.width.scale.build_index(table["addresses"], bits)
        occupied, prototypes, effective, _ = transfer.multi.build_nested_prototypes(
            docs, table["addresses"], idx, 8)
        require(np.array_equal(occupied, table["occupied"]) and
                np.array_equal(effective, np.minimum(8, table["counts"])), "wrong K8 bank")
        bank_fit = duration(t)
        with (out / (label+".bank")).open("xb") as output:
            for i in range(0, len(effective), 4096):
                keep = np.arange(8) < effective[i:i+4096, None]
                prototypes[:, i:i+4096].transpose(1, 0, 2)[keep].tofile(output)
        del prototypes
        item.update(bank=(out/(label+".bank")).as_posix(), k8_fit_s=bank_fit, k8_total_s=duration(t))
        seeds.append(item)
        print(label, fit, bank_fit, flush=True)
    return dict(ivf=flat, seeds=seeds, bits=bits)


def prepare(args):
    import faiss

    sys.path.insert(0, str(args.bench))
    root = args.out
    root.mkdir(exist_ok=False)
    nf = args.n == 0
    n = args.n or 3633
    require(100 <= n <= 1000000, "unsupported population")
    faiss.omp_set_num_threads(args.threads)
    inputs = args.input
    report = dict(n=n, nf=nf, script=sha(Path(__file__)), threads=args.threads)
    if nf:
        require(json.loads((inputs/"overlap.json").read_bytes())["queries"] == NF_Q, "missing check")
        vectors = checked(inputs/"nf-e5/docs.f32", NF)
        query = checked(inputs/"nf-e5/queries.f32", NF_Q)
        report.update(q=323, queries=query.as_posix(), docs_sha=NF)
        t = time.perf_counter()
        report["lexical"] = lexical(root, inputs/"nf")
        report["lexical_s"] = duration(t)
    else:
        vectors = inputs/"e5/evaluation-document-vectors.f32"
        checked(vectors, DE)
        query = checked(inputs/"e5/evaluation-query-vectors.f32", DE_Q)
        with np.load(checked(args.run/"candidates.npz", HOLD)) as frozen:
            held = frozen["held"][:32]
        check_order(held.tolist())
        q = np.fromfile(query, "<f4").reshape(305, 384)[held]
        report.update(q=len(held), queries=dump(root, "queries.f32", q),
                      ordinals=held.tolist(), docs_sha=DE)
    report["docs"] = vectors.as_posix()
    docs = np.memmap(vectors, "<f4", mode="r", shape=(n, 384))
    report["prefix_sha"] = hashlib.sha256(docs).hexdigest()
    report["query_sha"] = sha(Path(report["queries"]))
    require(np.isfinite(docs).all(), "non-finite")
    t = time.perf_counter()
    if nf:
        thresholds = np.quantile(docs, [.25, .5, .75], axis=0).T.astype("<f4")
        require((np.diff(thresholds) > 0).all(), "tied thresholds")
        report["thresholds"] = dump(root, "thresholds.f32", thresholds)
    else:
        report["thresholds"] = checked(args.thresholds,
            "ceaa7ed312525bfa81a96b9f53aa79fb7f210387eb190a752051165dbdbd37a4").as_posix()
        report["codes"] = checked(args.codes,
            "0a0c825720bccef97a0fd1af5c7727671b5e0a79be09b643e0fcb558236e2b70").as_posix()
    report["threshold_seconds"] = duration(t)
    with threadpool_limits(limits=args.threads):
        report.update(make_routes(args, docs, nf))
    report["hashes"] = {p.name: sha(p) for p in root.iterdir()}
    with (root/"manifest.json").open("x", encoding="utf-8") as f:
        print(json.dumps(report, indent=2, allow_nan=False), file=f)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("bench", "input", "out", "width", "codes", "run", "thresholds"):
        parser.add_argument("--"+key, type=Path, required=key in ("bench", "input", "out", "width"))
    parser.add_argument("--n", type=int, default=0, help="zero for NFCorpus, otherwise a DE prefix")
    parser.add_argument("--threads", type=int, default=4)
    prepare(parser.parse_args())
