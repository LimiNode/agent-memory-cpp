"""Frozen shared-layer materialization. No fitting on benchmark queries."""
import argparse
import json
from pathlib import Path
import struct
import time

import numpy as np
from threadpoolctl import threadpool_limits

from r4_screen_build import DOCS, SEEDS, matrix, load, require, sha


# Pin the models separately from the rows in their original training artifacts.
INPUTS = {
    "thresholds": ("legacy-tmp/thq-full-scan-v1/thq4-quantile-thresholds.f32",
                   "ceaa7ed312525bfa81a96b9f53aa79fb7f210387eb190a752051165dbdbd37a4"),
    "tq": ("legacy/codec-serving-closure-output/tq1-pq8-64.payload.bin",
           "5b479224262413de885f9880d99cb046ea10e3c9051979b91b00621f8a31f0da"),
    "lsq32": ("legacy/codec-serving-closure-output/lsq32.payload.bin",
              "67070ef24c905aac5dcb6e7b60d3e49bc983824b25d73e26f0619e81d233e5b2"),
    "lsq48": ("research-wave-2026-09-23-native-compressed-lsq/lsq48.payload.bin",
              "27330e6be909d84177430be10cfec1813a2f919cdb7527476ebc617ef680bc1f"),
    "plsq4": ("legacy/fidelity-closure-payload-v1/plsq8x4x8-full/model.npz",
              "3045476daab29e01c5c4c1a5684f43f9702d773ff8049162b79fe55d9f081824"),
    "plsq6": ("legacy/fidelity-closure-payload-v1/plsq8x6x8-full/model.npz",
              "f31ba23c5af841ef356e502bfb970065f5ea0981c7d648cf738f6ee3306f463b"),
    "base": ("legacy/rslm1-faithful-closure-v1/thq4-centroids.f32",
             "1dd563197d82cd4796625d2ae5ed877ca67efaafcfb215145a7113a2cc17ebd8"),
}


def dump(path, values):
    with path.open("xb") as file:
        np.ascontiguousarray(values).tofile(file)


def load_models(root, out):
    blobs = {}
    for key, (name, expected) in INPUTS.items():
        path = root / name
        require(sha(path) == expected, "different model source " + key)
        blobs[key] = path

    tables = np.fromfile(blobs["thresholds"], dtype="<f4").reshape(384, 3)
    require(np.all(np.diff(tables) > 0), "unordered thresholds")
    base = np.fromfile(blobs["base"], dtype="<f4").reshape(384, 4)
    tq = blobs["tq"].read_bytes()[-399360:]
    require(tq[:6144] == base.tobytes(), "different TQ base")
    dump(out / "pq", np.frombuffer(tq[6144:], dtype="<f4"))
    models = {}
    for stages in (32, 48):
        key = f"lsq{stages}"
        payload = blobs[key].read_bytes()
        m, dims, n = struct.unpack_from("<3I", payload, 8)
        require(payload[:7] == b"AMLSQ01" and (m, dims) == (stages, 384), "bad LSQ header")
        pos = 20 + n * (4 + stages)
        end = pos + stages * 256 * 384 * 4
        require(end + 6144 + n * 4 == len(payload) and payload[end:end+6144] == base.tobytes(),
                "different LSQ base")
        models[key] = np.frombuffer(payload[pos:end], dtype="<f4").reshape(1, stages, 256, 384)
    for stages in (4, 6):
        key = f"plsq{stages}"
        with np.load(blobs[key]) as z:
            require(z["centroids"].tobytes() == base.tobytes(), "different PLSQ base")
            models[key] = np.stack([z[f"split_{i}_codebooks"] for i in range(8)]).reshape(8, stages, 256, 48)
    for key, books in models.items():
        require(books.dtype == np.dtype("<f4") and np.isfinite(books).all(), "invalid books")
        dump(out / key, books)
    return tables, base, models


def lsq(values, base, books):
    """Reuse the Faiss LSQ encoder, with fixed books; never call train()."""
    import faiss

    rows = len(values)
    count, stages, _, dimensions = books.shape
    codes = np.zeros((rows, count, stages), dtype=np.uint8)
    reconstructed = base.copy()
    for i, subbooks in enumerate(books):
        columns = slice(i*dimensions, (i+1)*dimensions)
        encoder = faiss.LocalSearchQuantizer(dimensions, stages, 8)
        encoder.random_seed, encoder.encode_ils_iters = 20260921, 16
        encoder.icm_iters, encoder.nperts = 4, min(stages, 4)
        faiss.copy_array_to_vector(np.ascontiguousarray(subbooks.ravel()), encoder.codebooks)
        encoder.is_trained = True
        residual = np.ascontiguousarray(values[:, columns] - base[:, columns])
        encoded = encoder.compute_codes(residual)
        codes[:, i] = encoded
        decoded = encoder.decode(encoded)
        # Compare with an independent sum over selected codewords.
        sample = np.sum(subbooks[np.arange(stages)[None, :], encoded[:64]], axis=1)
        require(np.allclose(decoded[:64], sample, atol=1e-6), "stage order mismatch")
        reconstructed[:, columns] += decoded
    norms = np.linalg.norm(reconstructed.astype(np.float64), axis=1).astype("<f4")
    require(np.all(np.isfinite(norms) & (norms > 0)), "invalid final norm")
    return np.column_stack((codes.reshape(rows, -1), norms[:, None].view("u1")))


def rslm1(values, base):
    ref = load("rslm-faithful-reference")
    symbols, inner = ref.encode(values - base, 1)
    combined = base + ref.decode(symbols, inner, 1)
    scale = np.sqrt(np.sum(values * values, axis=1) /
                    np.maximum(np.sum(combined * combined, axis=1), np.finfo(np.float32).tiny))
    outer = np.array([ref.ue7m9_encode(float(x)) for x in scale], dtype="<u2")
    return np.column_stack((symbols, inner[:, None].astype("<u2").view("u1"), outer[:, None].view("u1")))


def materialize(source, training, dest, name, models):
    documents = matrix(source, name)
    folder = training / f"{name}-{len(documents)}-w8"
    means, layouts = [], {}
    for seed in SEEDS:
        layout = folder / f"{seed}-layout.npz"
        proof = json.loads((folder / f"{seed}.json").read_bytes())
        require(sha(layout) == proof["layout"] and proof["source"] == DOCS[name][1] and
                proof["seed"] == seed and proof["population"] == len(documents), "layout lineage")
        layouts[seed] = proof["layout"]
        with np.load(layout) as z:
            means.append(z["mean"])
    tables, centroids, books = models
    rows = np.vstack([documents] + means)
    levels = (rows[:, :, None] > tables[None, :, :]).sum(axis=2)
    packed = np.sum(levels.reshape(len(rows), 96, 4) * np.array([1, 4, 16, 64]), axis=2).astype("u1")
    base = centroids[np.arange(384)[None, :], levels]
    out = dest / name
    out.mkdir()
    dump(out / "thq", packed)
    dump(out / "means", rows[len(documents):])
    costs = {}
    for key in ["rslm1", *books]:
        start = time.perf_counter()
        encoded = rslm1(rows, base) if key == "rslm1" else lsq(rows, base, books[key])
        elapsed = time.perf_counter() - start
        dump(out / key, encoded)
        costs[key] = {"total_seconds": elapsed, "row": encoded.shape[1]}
        print(name, key, elapsed, flush=True)
    return {"rows": len(rows), "layouts": layouts, "costs": costs,
            "outputs": {p.name: sha(p) for p in out.iterdir()}}


if __name__ == "__main__":
    import faiss

    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("artifacts", "source", "training", "dest"):
        parser.add_argument(key, type=Path)
    args = parser.parse_args()
    args.dest.mkdir()
    with threadpool_limits(4):
        faiss.omp_set_num_threads(4)
        models = load_models(args.artifacts, args.dest)
        receipt = {"sources": INPUTS, "faiss": faiss.__version__, "runner": sha(Path(__file__)),
                   "models": {p.name: sha(p) for p in args.dest.iterdir()}}
        for name in DOCS:
            receipt[name] = materialize(args.source, args.training, args.dest, name, models)
    with (args.dest / "layers.json").open("x", encoding="utf-8") as file:
        json.dump(receipt, file, indent=2, sort_keys=True)
