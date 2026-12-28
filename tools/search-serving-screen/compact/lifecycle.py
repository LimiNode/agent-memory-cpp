"""Bounded model and reassignment probes. No automatic lossy migration."""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import sys
import time
import numpy as np
from prepare_nf import sha, require

METHODS = ("fp", "half", "int8", "thq")
SEEDS = (2026082701, 2026082702, 2026082703)


def digest(x):
    return hashlib.sha256(np.ascontiguousarray(x)).hexdigest()


class Vectors:
    def __init__(self, path):
        self.cfg = json.loads(path.read_bytes())
        c = self.cfg
        require(c["n"] == 10**6, "DE population")
        self.sources = {k: sha(Path(c[k])) for k in ("fp", "int8", "adc", "queries")}
        self.fp = np.memmap(c["fp"], "<f4", "r").reshape(-1, 384)
        self.quant = np.memmap(c["int8"], "i1", "r").reshape(-1, 388)
        self.base = np.memmap(c["adc"], "u1", "r").reshape(-1, 96)
        self.levels = np.fromfile(Path(c["books"])/"base", "<f4").reshape(384, 4)
        self.sources["base"] = digest(self.levels)
        expected = json.loads((Path(c["books"])/"de.json").read_bytes())
        require([self.sources[k] for k in ("fp", "queries", "adc")] == expected["source"] and
                self.sources["base"] == expected["hashes"]["base"], "source order")

    def get(self, name, ids):
        if name == "fp":
            return np.asarray(self.fp[ids])
        if name == "half":
            # Round trip simulates the decode boundary, including denormals.
            return self.fp[ids].astype("<f2").astype("<f4")
        if name == "int8":
            rows = self.quant[ids]
            return rows[:, :384] * rows[:, 384:].view("<f4")
        require(name == "thq", "unavailable reconstruction")
        groups = self.base[ids]
        y = np.empty((len(groups), 384), "<f4")
        for j in range(4):
            y[:, j::4] = self.levels[np.arange(j, 384, 4), (groups >> (2*j)) & 3]
        return y/np.linalg.norm(y, axis=1, keepdims=True)

def r4(cfg, data, result):
    loader = importlib.util.spec_from_file_location("width", cfg.bench/"run-neuroute-width-scale-budget.py")
    width = importlib.util.module_from_spec(loader)
    loader.loader.exec_module(width)
    old = json.loads((cfg.live/"orders.json").read_bytes())
    require(all(sha(cfg.bench/k) == v for k, v in old["dependencies"].items()), "replay source mismatch")
    result["replay"] = sha(cfg.live/"orders.json")
    result["heads"] = []
    models, original = [], []
    for seed, entry in zip(SEEDS, old["seeds"], strict=True):
        p = cfg.models/f"model-raw-euclidean-16bit-{seed}.npz"
        post = cfg.live/str(seed)/"postings.npz"
        require(sha(p) == entry["model"] and sha(post) == entry["layout"]["files"]["postings.npz"],
                "unexpected model/postings")
        arrays, meta = width.trainer.read_model(p)
        models.append(arrays)
        with np.load(post) as a:
            codes = np.empty(10**6, "<u4")
            codes[a["order"]] = np.repeat(a["occupied"], a["counts"])
            original.append(codes)
        require(meta["seed"] == seed and digest(codes) == entry["addresses"], "invalid input")
        result["heads"].append(dict(seed=seed, model=sha(p), address=digest(codes),
                                   parameter_bytes=sum(v.nbytes for v in arrays.values())))

    truth = np.stack(original)
    thresholds = None
    for name in (("fp",) if cfg.reference else METHODS):
        start = time.perf_counter()
        raw = np.empty((len(models), 10**6, 16), "<f4")
        for i in range(0, 10**6, 65536):
            rows = data.get(name, slice(i, i+65536))
            for j, model in enumerate(models):
                raw[j, i:i+len(rows)] = width.scale.infer_batched(rows, model)
        fitted = [np.median(a, axis=0).astype("<f4") for a in raw]
        if thresholds is None:
            thresholds = fitted
            result["median"] = [digest(v) for v in fitted]
        changes = {}
        for tag, medians in [("fixed", thresholds), ("recentered", fitted)]:
            assigned = np.stack([width.addresses_from_logits(v-m) for v, m in zip(raw, medians, strict=True)])
            moved = assigned != truth
            changes[tag] = dict(moved=moved.sum(axis=1).tolist(),
                                changed_heads=np.bincount(moved.sum(axis=0), minlength=4).tolist(),
                                hash=digest(assigned))
            print(name, tag, changes[tag]["changed_heads"], flush=True)
            if name == "fp":
                require(not moved.any(), "could not reproduce the original addresses")
        result[name] = dict(seconds=time.perf_counter()-start, **changes)
        del raw


def assign(rows, centers):
    return np.concatenate([np.argmax(x @ centers.T, axis=1)
                           for x in np.array_split(rows, len(rows)//4096)])


def ivf(data, result):
    import faiss
    faiss.omp_set_num_threads(1)
    result["faiss"] = faiss.__version__
    spec = data.cfg["ivf"]
    fixed = np.fromfile(spec["mean"], "<f4").reshape(2048, 384)
    reference = np.empty(10**6, "<u4")
    reference[np.fromfile(spec["order"], "<u4")] = np.repeat(
        np.arange(2048), np.fromfile(spec["counts"], "<u4"))
    sample = np.random.default_rng(20261221).choice(10**6, 65536, replace=False)
    train = np.arange(16384)
    result["sample"] = digest(sample)
    result["training"] = len(train)
    docs = {name: data.get(name, sample) for name in METHODS}
    queries = np.fromfile(data.cfg["queries"], "<f4").reshape(152, 384)
    score = queries @ docs["fp"].T
    exact = np.argsort(-score, axis=1, kind="stable")[:, :10]
    result["fixed"] = {}
    for kind, values in docs.items():
        labels = assign(values, fixed)
        moves = labels != reference[sample]
        result["fixed"][kind] = dict(changed=int(moves.sum()), hash=digest(labels))
        print("fixed", kind, moves.sum(), flush=True)
    # Independent sensitivity factors: fixed centers vs refit on the same
    # limited sample, and original vs approximate posting assignment. Compare
    # teacher containment only, never raw centroid labels across refits.
    result["training_grid"] = {}
    for training, values in docs.items():
        template = faiss.Kmeans(384, 256, niter=12, seed=20261220, spherical=True,
                                min_points_per_centroid=1)
        template.train(values[train])
        centers = template.centroids
        ranks = np.argsort(-(queries @ centers.T), axis=1, kind="stable")
        for assignment in dict.fromkeys(["fp", training, *METHODS] if training == "fp" else ["fp", training]):
            labels = assign(docs[assignment], centers)
            order = np.argsort(labels, kind="stable")
            starts = np.r_[0, np.bincount(labels, minlength=256).cumsum()]
            item = dict(center=digest(centers), assignment=digest(labels), cells=int(len(np.unique(labels))))
            for budget in (512, 2048, 5000):
                memberships = []
                for i, ranked in enumerate(ranks):
                    pool = []
                    for cell in ranked:
                        pool.extend(order[starts[cell]:starts[cell+1]])
                        if len(pool) >= budget:
                            break
                    require(len(pool) >= budget, "IVF underfill")
                    memberships.append(int(np.isin(exact[i], pool[:budget]).sum()))
                item[str(budget)] = memberships
            result["training_grid"][training+"-"+assignment] = item
            print(training, assignment, sum(item["5000"]), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("config", "out", "models", "live", "bench"):
        parser.add_argument(key, type=Path)
    parser.add_argument("--ivf", action="store_true")
    parser.add_argument("--reference", action="store_true")
    args = parser.parse_args()
    require(not args.out.exists(), "preserve receipt")
    data = Vectors(args.config)
    result = dict(script=sha(Path(__file__)), inputs=data.sources, python=sys.version, numpy=np.__version__,
                  threads=os.environ.get("OPENBLAS_NUM_THREADS", "unset"))
    if args.ivf:
        ivf(data, result)
    else:
        r4(args, data, result)
    with args.out.open("x") as f:
        json.dump(result, f, indent=2, allow_nan=False)


if __name__ == "__main__":
    main()
