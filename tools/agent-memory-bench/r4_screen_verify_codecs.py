"""Direct reconstruction oracles, independent of the runtime lookup tables."""
import argparse
import json
from pathlib import Path

import numpy as np
from scipy.linalg import block_diag, hadamard
from threadpoolctl import threadpool_limits

from r4_screen_build import load, matrix, SEEDS
from r4_screen_inputs import sha, read_collection, require
from r4_screen_layers import INPUTS
from r4_screen_verify import read_rows, METHODS, FULL


def tq_inverse(signs):
    # Explicit orthogonal matrices instead of butterflies or inverse code.
    h = block_diag(hadamard(256)/16., hadamard(128)/np.sqrt(128))
    rotation = h
    for seed in (654605292835415893, 8636605637963351413, 1775280196666917949):
        order = list(range(384))
        state = seed
        for i in range(383, 0, -1):
            state = (state*6364136223846793005 + 1442695040888963407) % (1 << 64)
            j = (state >> 32) % (i+1)
            order[i], order[j] = order[j], order[i]
        rotation = h @ rotation[order]
    require(np.max(np.abs(rotation.T @ rotation-np.eye(384))) < 1e-12, "not orthogonal")
    return signs @ rotation


def float_column(x):
    return x.copy().view("<f4").astype(np.float64).ravel()


def normalized(v, norm=None):
    if norm is None:
        norm = np.linalg.norm(v, axis=1)
    else:
        require(np.allclose(norm, np.linalg.norm(v, axis=1), rtol=2e-6, atol=1e-7), "wrong stored norm")
    require(np.isfinite(norm).all() and (norm > 0).all(), "zero norm")
    return v / norm[:, None]


def additive(root, name, key, base, parts, stages):
    mapping = np.fromfile(root / key, "<f4").reshape(parts, stages, 256, -1)
    data = np.fromfile(root / name / key, "u1").reshape(len(base), parts*stages+4)
    result = base.astype(np.float64).reshape(len(base), parts, -1)
    for i, books in enumerate(mapping):
        for j, table in enumerate(books):
            result[:, i] += table[data[:, stages*i+j]]
    return normalized(result.reshape(len(base), 384), float_column(data[:, -4:]))


def thq_cost(levels, query, thresholds):
    low = np.column_stack((np.full(384, -np.inf, dtype="f4"), thresholds))
    high = np.column_stack((thresholds, np.full(384, np.inf, dtype="f4")))
    cost = (query[:, None] - np.clip(query[:, None], low, high))**2
    distance = cost[np.arange(384), levels].reshape(len(levels), 96, 4)
    # Match the FP32 addition order of byte-LUT v3, without a LUT.
    total = np.add.accumulate(distance, axis=2)[:, :, -1].reshape(-1, 24, 4)
    a, b, c, d = np.add.accumulate(total, axis=1)[:, -1, :].T
    return -((a+b)+(c+d))


def pq_vectors(base, side, root):
    n = len(side)
    sign = (np.unpackbits(side[:, :48], axis=1, bitorder="little")*2.0-1.0)*0.7978846
    scale = float_column(side[:, 48:52])
    tq = base + tq_inverse(sign)*scale[:, None]
    pq = np.fromfile(root / "pq", "<f4").reshape(8, 256, 48)
    pq_recon = tq + pq[np.arange(8), side[:, 52:60]].reshape(n, 384)
    norm = float_column(side[:, 60:])
    require(np.array_equal(norm, np.linalg.norm(pq_recon, axis=1).astype("<f4")), "PQ norms")
    return pq_recon, norm, tq


def decode(source, raw, root, name, native, pq_only=False):
    docs = matrix(source, name)
    means = np.fromfile(root / name / "means", "<f4").reshape(-1, 384)
    vectors = np.vstack([docs, means])
    n = len(vectors)
    receipt = json.loads((root / "layers.json").read_bytes())
    for directory, files in ((root, receipt["models"]), (root / name, receipt[name]["outputs"])):
        require(all(sha(directory / path) == digest for path, digest in files.items()), "model or layer drift")
    for key in ("base", "thresholds"):
        require(sha(raw / INPUTS[key][0]) == INPUTS[key][1], "unfrozen input")
    table = np.fromfile(raw / INPUTS["base"][0], "<f4").reshape(384, 4)
    thresholds = np.fromfile(raw / INPUTS["thresholds"][0], "<f4").reshape(384, 3)
    packed = np.fromfile(root / name / "thq", "u1").reshape(n, 96)
    levels = ((packed[:, :, None] >> np.arange(0, 8, 2, dtype="u1")) & 3).reshape(n, 384)
    require(np.array_equal(levels, (vectors[:, :, None] > thresholds).sum(axis=2)), "ordinal drift")
    base = table[np.arange(384), levels]
    side = np.fromfile(native / "side64.bin", "u1").reshape(n, 64)
    pq_recon, norm, tq = pq_vectors(base, side, root)
    if pq_only:
        return normalized(pq_recon, norm)
    output = {"pq": normalized(pq_recon, norm), "tq": normalized(tq)}
    for splits, stages in [(1, 32), (1, 48), (8, 4), (8, 6)]:
        key = ("lsq" if splits == 1 else "plsq") + str(stages)
        output[key] = additive(root, name, key, base, splits, stages)

    ref = load("rslm-faithful-reference")
    rslm = np.fromfile(root / name / "rslm1", "u1").reshape(n, 52)
    inner, outer = rslm[:, 48:].copy().view("<u2").T
    residual = ref.decode(rslm[:, :48].copy(), inner, 1)
    output["rslm1cos"] = normalized(base.astype(np.float64) + residual)
    output["rslm1"] = (base.astype(np.float64) + residual)*np.array(
        [ref.ue7m9_decode(int(code)) for code in outer])[:, None]

    scales = np.max(np.abs(vectors), axis=1)/np.float32(127)
    ints = np.rint(vectors / scales[:, None]).astype(np.float64)
    lengths = np.linalg.norm(ints, axis=1)
    output.update(fp=vectors.astype(np.float64), direct384=normalized(ints),
                  ip8=ints*scales[:, None], int8=normalized(ints, lengths.astype("<f4")))

    def evaluate(q):
        scores = {key: data @ q for key, data in output.items()}
        scores["thq"] = thq_cost(levels, q, thresholds)
        # Reconstruct the historical scalar FP32 sidecar reduction.
        accum = np.add.accumulate(ints.astype("f4")*q, axis=1)[:, -1]
        qlength = np.sqrt(np.add.accumulate(q*q)[-1])
        scores["historical392"] = accum*(1/lengths).astype("f4")*(np.float32(1)/qlength)
        require(scores.keys() == METHODS, "missing score reference")
        return scores
    return evaluate

def selected(scores, tag, partitions, skip):
    fine = scores[{"r4": "fp", "tq_cos": "tq", "pq_cos": "pq", "lsq_cos": "lsq32"}.get(tag, tag)]
    heads = []
    first = len(partitions[0]["addresses"])
    for seed, z in enumerate(partitions):
        cells = np.argsort(-fine[first:first+len(z["occupied"])], kind="stable")[:64]
        for c in cells:
            start = z["starts"][c]
            members = z["order"][start:start+z["counts"][c]]
            heads.append((-fine[members[:32]].max(), seed, c, members))
        first += len(z["occupied"])
    ordered = {}
    for _, _, _, group in sorted(heads, key=lambda x: x[:3]):
        for j in group:
            if j not in skip:
                ordered[int(j)] = None
        if len(ordered) >= 512:
            break
    return list(ordered)


def check(scores, suppressed, routes, short, rows, n, i):
    compared = 0
    population = np.array([j for j in range(n) if j not in suppressed])
    for (tag, cutoff), (ids, _) in short.items():
        parent = population if tag == "flat" else np.array(routes[tag][0], dtype=int)
        best = parent[np.lexsort((parent, -scores["thq"][parent]))[:cutoff]]
        require(ids == best.tolist(), f"{i}: interval ranking {tag} {cutoff}")
    for (tag, cutoff, method), (ids, _) in rows.items():
        if tag not in FULL:
            continue
        parent = population if tag == "flat" else routes[tag][0]
        pool = np.array(short[tag, cutoff][0] if cutoff else parent, dtype=int)
        x = scores[method]
        ordered = pool[np.lexsort((pool, -x[pool]))[:len(ids)]]
        if ids != ordered.tolist():
            diff = np.abs(x[ids] - x[ordered])
            require(method.startswith("rslm") and np.max(diff) <= 1e-6,
                    f"{i}: {tag} {cutoff} {method}, max rank score discrepancy {np.max(diff)}")
            print("RSLM finite-order near-tie", i, tag, cutoff, method, np.max(diff))
        compared += 1
    return compared

def frozen_identity(training, layers, routes, native, name):
    """Check study identity separately from numerical similarity."""
    pinned = json.loads(Path(__file__).with_name("r4_screen_identity.json").read_bytes())
    for arm, seed, model, layout in pinned["topology"]:
        if arm.startswith(name + "-"):
            require(sha(training / arm / f"{seed}-model.npz") == model and
                    sha(training / arm / f"{seed}-layout.npz") == layout, "training artifact changed")
    for folder, files in ((layers, pinned["models"]), (layers / name, pinned[name]["layers"])):
        require(all(sha(folder / key) == value for key, value in files.items()), "profile drift")
    require(sha(routes) == pinned[name]["routes"], "route inputs changed")
    require(sha(native / "side64.bin") == pinned[name]["side64"], "packed producer drift")


def run(source, raw, training, layers, name, native, routes, stride):
    frozen_identity(training, layers, routes, native, name)
    evaluate = decode(source, raw, layers, name, native)
    n = len(matrix(source, name))
    queries = matrix(source, name, True)
    _, _, _, skipped = read_collection(source, name)
    streams = []
    for seed in SEEDS:
        path = training / f"{name}-{n}-w8" / f"{seed}-layout.npz"
        with np.load(path) as book:
            streams.append(dict(book))
    count = ranks = routing = 0
    for i, _, routes, short, rows in read_rows(native / "rows.txt", n, skipped):
        if i % stride and i != len(queries)-1:
            continue
        scores = evaluate(queries[i])
        ranks += check(scores, skipped[i], routes, short, rows, n, i)
        for tag in ("r4", "thq", "tq_cos", "pq_cos", "lsq_cos"):
            reference = selected(scores, tag, streams, skipped[i])
            require(reference == routes[tag][0], f"{i}: {tag} route order")
            routing += 1
        count += 1
    print(name, count, ranks, routing, sha(native / "side64.bin"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "raw", "training", "layers"):
        parser.add_argument(key, type=Path)
    parser.add_argument("name", choices=("cran", "arg"))
    parser.add_argument("native", type=Path)
    parser.add_argument("routes", type=Path)
    parser.add_argument("--stride", type=int, default=1)
    args = parser.parse_args()
    require(args.stride >= 1, "stride")
    with threadpool_limits(1):
        run(**vars(args))
