"""Cross frozen source vs FiQA fits on identical full and conditional denominators.

This is a numerical oracle and assignment study, not online serving. A new
base never changes the fixed candidate IDs in these contrasts.
"""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import time

import faiss
import numpy as np
from threadpoolctl import threadpool_limits

from assignment import encode
from fit_target import METHODS, documents, source, split, thq
from history import decode_lsq
from layout_lab import record
from metrics import intersection, measures, read, ROUTES
from prepare_nf import require, sha
from r4_matched_de import digest
from r4_matched_oracle import float_column
from r4_screen_build import load
from r4_screen_layers import dump, lsq, rslm1

CASES = {
    # (frozen THQ thresholds & base, residual book)
    "transport": ("de", "de"),
    "fixed": ("de", "fixed"),
    "base": ("joint", "de"),
    "joint": ("joint", "joint"),
    "recenter": ("de", "de"),
}
LSQ_SEED = 20260957


def json_at(path):
    return json.loads(path.read_bytes())


def take(values, ids):
    return np.take_along_axis(values, ids, axis=1)


def top(scores, ids=None):
    """Top-10 including every competitor at the boundary, breaking ties by ID."""
    require(np.isfinite(scores).all() and scores.shape[1] >= 10, "bad scores")
    if ids is not None:
        return take(ids, np.lexsort((ids, -scores), axis=1)[:, :10])
    out = []
    for row in scores:
        threshold = np.partition(row, len(row)-10)[-10]
        keep = np.flatnonzero(row >= threshold)
        out.append(keep[np.lexsort((keep, -row[keep]))[:10]])
    return np.asarray(out)


class Observations:
    def __init__(self, root):
        data = root / "fiqa"
        self.root = root
        self.docs = documents(data)
        self.train = np.zeros(len(self.docs), dtype=bool)
        self.train[split()] = True
        cfg = json_at(root / "fiqa.json")
        self.de = Path(cfg["books"])
        source(self.de)
        provenance = json_at(root / "fiqa-provenance.json")
        self.files = {k: sha(Path(cfg[k])) for k in provenance["files"]}
        require(self.files == provenance["files"] and self.files["queries"] ==
                "09b4420833dfcb4c6d52cb6a1b83a90bb5433be22b9712f2f320ef16356870b0",
                "FiQA inputs")
        self.q = np.fromfile(cfg["queries"], "<f4").reshape(648, 384).astype(np.float64)
        sel = json_at(data / "selection.json")
        self.labels, self.ids = sel["qrels"], sel["ids"]
        self.ranks, self.native = read(root, "fiqa", "gnu")
        locks = json_at(root / "fiqa-quality.json")["gnu"]["inputs"]
        require(locks == {k:sha(root / ("fiqa-gnu" + k)) for k in locks}, "native references")
        self.files.update(locks)
        self.fp = self.native["all", 0, "fp"][:, 2:]
        self.scores, self.answers = {}, {}
        self.audit = {}

    def add(self, name, vec, native_norms=None, compare_native=False):
        x = vec.astype(np.float64, copy=False)
        pred = self.q @ x.T
        norms = np.linalg.norm(x, axis=1)
        require(np.isfinite(norms).all() and (norms > 0).all(), "zero norm")
        stats = dict(mse=float(np.mean((self.docs-x)**2)), reconstruction=digest(x))
        self.audit[name] = stats
        self.answers[name + ".dot"] = top(pred)
        cos = pred / norms
        self.answers[name + ".cos"] = top(cos)
        if native_norms is not None:
            require(np.all(native_norms > 0), "invalid sidecar")
            pred /= native_norms
            self.answers[name + ".packed"] = top(pred)
            stats["norm_abs_max"] = float(np.max(np.abs(norms-native_norms)))
        if compare_native:
            stats["native_pq_changed"] = {}
        for j, route in enumerate(ROUTES):
            for w in (128, 2048):
                pick = self.ranks[:, j, :w]
                tag = f"{name}.{route}{w}"
                self.answers[tag] = top(take(cos, pick), pick)
                if compare_native:
                    actual = self.native[route, w, "pq"][:, 2:]
                    reference = top(take(pred, pick), pick)
                    stats["native_pq_changed"][tag] = int(np.any(reference != actual, axis=1).sum())
        stats["assigned_training_top10"] = int(self.train[self.answers[name+".cos"]].sum())
        print(name, int(intersection(self.answers[name+".cos"], self.fp).sum()), flush=True)

    def save(self, out, meta):
        for name, ids in self.answers.items():
            m = measures(ids, self.fp, self.labels, self.ids)
            mask = (ids[:, :, None] == self.fp[:, None, :]).any(axis=1)
            m["hits_train"] = int((mask & self.train[self.fp]).sum())
            m["hits_other"] = int((mask & ~self.train[self.fp]).sum())
            m["ids"] = digest(ids.astype("<u4"))
            self.scores[name] = m
        meta.update(audit=self.audit, methods=self.scores, files=self.files,
                    train_teacher=int(self.train[self.fp].sum()), topics=len(self.q),
                    teacher=digest(self.fp.astype("<u4")), script=sha(Path(__file__)))
        with (out / "predictions.npz").open("xb") as file:
            np.savez_compressed(file, **{k:v.astype("<u4") for k,v in self.answers.items()})
        meta["predictions"] = sha(out / "predictions.npz")
        record(out / "report.json", meta)

def base_for(obs, mode):
    base_key, book_key = CASES[mode]
    base = obs.de if base_key == "de" else obs.root / base_key
    book = obs.de if book_key == "de" else obs.root / book_key
    t = np.fromfile(base / "thresholds", "<f4").reshape(384, 3)
    c = np.fromfile(base / "base", "<f4").reshape(384, 4)
    if mode == "recenter":
        t = np.fromfile(obs.de / "thresholds", "<f4").reshape(384, 3)
        c = load("audit-thq-tq1-pq-residual-gate").fit_centroids(obs.docs[split()], t)
    for folder in {book, base} - {obs.de}:
        require(np.array_equal(split(), np.fromfile(folder / "train.u4", "<u4")), "different train")
    return t, c, book


def native_encoder(obs, t, c, packed, book, exe, out):
    with tempfile.TemporaryDirectory(dir=out) as name:
        work = Path(name)
        for k, data in [("thresholds",t), ("base",c), ("ordinal",packed)]:
            dump(work / k, data)
        dump(work / "pq.book", np.fromfile(book / "pq.book", "<f4"))
        subprocess.run([exe, work, obs.root / "fiqa/docs.f32", work / "ordinal", str(len(packed)),
                        work / "encoded", work / "int8"], check=True, capture_output=True)
        require(sha(work / "int8") == obs.files["int8"], "different INT8 producer")
        return np.fromfile(work / "encoded", "u1").reshape(len(packed), 64)


def simple(obs, mode, exe, out):
    t, c, book = base_for(obs, mode)
    packed, base = thq(obs.docs, t, c)
    side = native_encoder(obs, t, c, packed, book, exe, out)
    if mode == "transport":
        require(digest(side) == obs.files["pq"] and digest(packed) == obs.files["adc"],
                "inconsistent encoder")
        obs.add("fp", obs.docs)
    obs.add("base", base)
    tq = load("run-thq-turboquant-reference")
    signs = np.unpackbits(side[:, :48], axis=1, bitorder="little")
    direction = tq.inverse_rotate(np.where(signs, .7978846, -.7978846)).astype(np.float64)
    v = base + direction * float_column(side, 48)[:, None]
    obs.add("tq", v)
    codes = side[:, 52:60]
    pq = np.fromfile(book / "pq.book", "<f4").reshape(8, 256, 48)
    obs.add("pq", v + pq[np.arange(8), codes].reshape(-1,384),
            float_column(side, 60), compare_native=(mode == "transport"))

    meta = dict(encoder=sha(exe), packed=digest(packed), side=digest(side),
                centers=digest(c), thresholds=digest(t), pq=digest(pq))
    if mode in ("transport","recenter","joint"):
        ref = load("rslm-faithful-reference")
        r = np.concatenate([rslm1(obs.docs[i:i+2048], base[i:i+2048])
                            for i in range(0, len(base), 2048)])
        inner, outer = r[:,48:].copy().view("<u2").T
        scale = np.array([ref.ue7m9_decode(int(s)) for s in outer])
        obs.add("rslm1", base.astype(np.float64)+ref.decode_joint1(r[:,:48], inner), 1/scale)
        meta["rslm"] = digest(r)
    return meta


def rotation(obs):
    """Same scales and source base; independently fit both residual PQs."""
    t, c, _ = base_for(obs, "transport")
    _, base = thq(obs.docs, t, c)
    residual = obs.docs - base
    tq = load("run-thq-turboquant-reference")
    audit = load("audit-thq-tq1-pq-residual-gate")
    norm = np.linalg.norm(residual.astype(np.float64), axis=1).astype(np.float32)
    require((norm > 1e-12).all(), "zero residual")
    sign = np.where(residual > 0, tq.CENTROIDS[1][1], tq.CENTROIDS[1][0])
    identity = (sign * (norm / np.sqrt(384.))[:,None]).astype("<f4")
    controls = {}
    for key, decoded in (("canonical", tq.quantize_residual(residual,1)), ("identity",identity)):
        delta = residual - decoded
        book = audit.fit_pq(delta[split()], 8, 20260924, 25, 3)
        codes = np.empty((len(delta), 8), "u1")
        for j in range(8):
            idx = faiss.IndexFlatL2(48)
            idx.add(book[j])
            codes[:, j] = idx.search(np.ascontiguousarray(delta[:,j*48:(j+1)*48]),1)[1][:,0]
        v = base.astype(np.float64) + decoded
        obs.add(key+"_tq", v)
        obs.add(key+"_pq", v + book[np.arange(8),codes].reshape(-1,384))
        controls[key] = dict(book=digest(book), codes=digest(codes), decoded=digest(decoded))
    return dict(controls=controls)

def additive(obs, mode, name):
    t, c, book = base_for(obs, mode)
    packed, base = thq(obs.docs, t, c)
    residual = obs.docs - base
    parts, stages, nominal = METHODS[name]
    seed = LSQ_SEED if name == "lsq32" else nominal
    receipts = {}

    def add(key, folder, effort=(16,4,4), chosen=seed, standalone=False):
        start = time.perf_counter()
        if standalone:
            tables = np.fromfile(folder/(name+".book"), "<f4").reshape(parts,stages,256,-1)
            codes = lsq(obs.docs, base, tables)[:, :parts*stages]
            actual = 20260921
        else:
            codes, actual = encode(name, folder, residual, effort, chosen)
        elapsed = time.perf_counter()-start
        row = dict(seconds=elapsed, book=sha(folder/(name+".book")), encoding=digest(codes),
                   effort=effort, seed=actual, standalone=standalone)
        receipts[key] = row
        obs.add(key, decode_lsq(name, folder, codes, base))
        return codes

    effective = book
    if mode in ("fixed","joint") and name == "lsq32":
        effective = obs.root/(mode+"-v4")
        proof = json_at(effective / "fit.json")
        require(proof["book"] == sha(effective/"lsq32.book") and
                proof["method"] == [1,32,LSQ_SEED] and proof["train"] == digest(split()) and
                proof["base"] == digest(c) and proof["thresholds"] == digest(t), "v4 fit")
        add("nominal_fit", book)
        add("nominal_both", book, chosen=nominal)
    canonical = add(name, effective)
    if mode == "transport":
        assignments = {"quick": add("quick", book,(1,1,1),None),
                       "quick_seed": add("quick_seed", book,(1,1,1)),
                       "transfer": add("transfer",book,chosen=20260921)}
        for tag, codes in assignments.items():
            receipts[tag]["same"] = int(np.all(codes == canonical, axis=1).sum())
        other = add("standalone",book,standalone=True)
        receipts["standalone"]["same_wrapper"] = int(np.all(other==assignments["transfer"],axis=1).sum())
    return dict(centers=digest(c), packed=digest(packed), assignments=receipts)


def run(args):
    obs = Observations(args.root)
    out = args.root / (args.mode+"-"+args.codec)
    out.mkdir()
    if args.codec == "rotation":
        require(args.mode == "fixed", "controlled rotation fit only")
        meta = rotation(obs)
    elif args.codec == "simple":
        meta = simple(obs, args.mode, args.exe, out)
    else:
        meta = additive(obs, args.mode, args.codec)
    meta.update(mode=args.mode, codec=args.codec, faiss=faiss.__version__,
                omp=faiss.omp_get_max_threads())
    obs.save(out, meta)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("root",type=Path)
    p.add_argument("exe",type=Path)
    p.add_argument("mode",choices=CASES)
    p.add_argument("codec",choices=["simple", "rotation", *METHODS])
    with threadpool_limits(1, user_api="blas"):
        faiss.omp_set_num_threads(4)
        run(p.parse_args())
