"""Independently rescore existing shortlists. Not part of timed serving."""
import argparse
from pathlib import Path
import numpy as np
from binding import check, LOCKS
from layout_lab import record
from prepare_nf import require, sha
from sessions import read
from topics import TASKS


def fp32(x, q):
    # Reproduce the eight lane binary32 reduction and its left fold.
    product = (x*q).reshape(-1, 48, 8)
    lanes = np.cumsum(product, axis=1)[:, -1]
    return np.cumsum(lanes, axis=1)[:, -1]


def int8(x, q):
    # Two independent groups of eight, then high + low at each width.
    product = (x[:, :384].view("i1").astype("<f4")*q).reshape(-1, 24, 16)
    scores = np.cumsum(product, axis=1)[:, -1]
    for width in (8, 4, 2, 1):
        scores = scores[:, :width]+scores[:, width:]
    inverse = x[:, 384:].copy().view("<f4").ravel()
    query_inverse = np.float32(1)/np.sqrt(fp32(q, q))
    return scores.ravel()*inverse*query_inverse


def dense_pq(x, q, base, books, inverse_rotate):
    # Decode in original coordinates rather than calling a packed LUT.
    signs = np.unpackbits(x[:, :48], axis=1, bitorder="little")
    direction = inverse_rotate(np.where(signs, 0.7978846, -0.7978846)).astype("<f8")
    scale = x[:, 48:52].copy().view("<f4")
    correction = books[np.arange(8), x[:, 52:60]].reshape(-1, 384)
    length = x[:, 60:].copy().view("<f4").ravel()
    v = base+direction*scale+correction
    return np.einsum("ij,ij->i", v, q)/(np.linalg.norm(q.astype("<f8"), axis=1)*length)

def generate(root, bound, output):
    from r4_matched_oracle import decode_base
    from r4_screen_build import load
    rotation = load("run-thq-turboquant-reference")
    output.mkdir(exist_ok=False)
    for tag in TASKS:
        config = read(bound/(tag+".json"))
        check(config, tag, LOCKS)
        source = root/f"thermo2-{tag}.json"
        queries = read(source)["4"]["queries"]
        n, count = config["n"], config["q"]
        q = np.fromfile(config["queries"], "<f4").reshape(count, 384)
        require(len(queries) == count, "missing reference")
        original = np.memmap(config["fp"], "<f4", "r").reshape(n, 384)
        codes, side, quant = (np.memmap(config[k], "u1", "r").reshape(n, w)
                              for k, w in (("adc", 96), ("pq", 64), ("int8", 388)))
        tables = Path(config["books"])
        base = np.fromfile(tables/"base", "<f4").reshape(384, 4)
        pq = np.fromfile(tables/"pq.book", "<f4").reshape(8, 256, 48)
        data = {}
        for mode in ("hamming", "adc"):
            ids = np.asarray([s[mode]["ids"] for s in queries])
            require(ids.shape == (count, 128) and 0 <= ids.min() and ids.max() < n, "shortlist")
            rows = {k: [] for k in ("fp", "int8", "pq")}
            for start in range(0, count, 16):
                idx = ids[start:start+16].ravel()
                batch = np.repeat(q[start:start+16], 128, axis=0)
                rows["fp"].append(fp32(original[idx], batch))
                rows["int8"].append(int8(quant[idx], batch))
                rows["pq"].append(dense_pq(side[idx], batch, decode_base(codes[idx], base),
                                            pq, rotation.inverse_rotate))
            data.update({mode+"_"+k: np.concatenate(v).reshape(count, 128) for k, v in rows.items()})
        file = output/(tag+".npz")
        np.savez_compressed(file, **data)
        record(output/(tag+".json"), dict(scores=sha(file), reference=sha(source), inputs=LOCKS[tag],
                                         rotation=sha(Path(rotation.__file__)), script=sha(Path(__file__))))
        print("rescored", tag, count*128*len(data), flush=True)

def verify(root, source, out):
    metrics = {}
    for tag in TASKS:
        path = source/(tag+".npz")
        ref = read(source/(tag+".json"))
        lists = root/f"thermo2-{tag}.json"
        require(ref["inputs"] == LOCKS[tag] and ref["reference"] == sha(lists)
                and ref["scores"] == sha(path) and ref["script"] == sha(Path(__file__)), "unbound scores")
        queries = read(lists)["4"]["queries"]
        values = np.load(path)
        checks = {}
        for mode, turns in (("adc", (0, 3)), ("hamming", (1, 2))):
            ids = np.asarray([s[mode]["ids"] for s in queries])
            for codec in ("fp", "int8", "pq"):
                key = mode+"_"+codec
                scores = values[key]
                require(np.isfinite(scores).all() and scores.shape == (len(queries), 128), "scores")
                order = np.lexsort((ids, -scores), axis=1)
                target = np.take_along_axis(ids, order[:, :10], axis=1)
                ranked = np.take_along_axis(scores, order[:, 9:11], axis=1)
                changed = set()
                for arch in ("gnu", "ms"):
                    p, = (root/f"ord-{tag}-{arch}").glob(f"*-adc-{codec}-*/ordinal.json")
                    series = read(p)["receipt"]["series"]
                    for turn in turns:
                        observed = np.asarray([s["top"] for s in series[turn]["samples"]])
                        require(observed.shape == target.shape, "shape")
                        changed.update(np.flatnonzero((target != observed).any(axis=1)).tolist())
                checks[key] = dict(orders=len(queries), different=sorted(changed),
                                   min_boundary_gap=float(np.min(ranked[:, 0]-ranked[:, 1])))
                print(tag, key, checks[key])
        metrics[tag] = checks
    record(out, metrics)
    require(not any(item["different"] for task in metrics.values() for item in task.values()),
            "nonidentical final order; inspect receipt")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("action", choices=("generate", "verify"))
    for field in ("root", "source", "out"):
        p.add_argument(field, type=Path)
    cfg = p.parse_args()
    (verify if cfg.action == "verify" else generate)(cfg.root, cfg.source, cfg.out)
