#!/usr/bin/env python3
"""Read-only, byte-exact check of LSQ32/48 document codes and norms by batch."""

import argparse
import hashlib
import json
from pathlib import Path

import faiss
import numpy as np
from threadpoolctl import threadpool_info, threadpool_limits

from r4_matched_de import BASE, CORPUS, FLAT, digest, verified
from r4_screen_build import load, require, sha


flat = load("materialize-native-flat-finalists")


def generate(encoder, docs, codes, centers):
    levels = flat.unpack_thq(codes)
    base = centers[np.arange(384), levels]
    out = encoder.compute_codes(np.ascontiguousarray(docs - base))
    norms = np.linalg.norm((base + encoder.decode(out)).astype(np.float64), axis=1)
    return out, norms.astype("<f4")


def check(artifacts, width):
    legacy = artifacts / "legacy"
    saved = legacy / "flat-finalist-materialization-v2"
    source = verified(saved / "materialization.result.json",
                      "47c68f88abb1a6cf820ac998f72dd4162685844123ddc9d565dca7eeffa07642")
    receipt = json.loads(source.read_bytes())
    key = f"lsq{width}"
    profile = receipt["profiles"][key]
    path, _, checksum = FLAT[key]
    require(profile["payload_sha256"] == checksum, "flat payload drift")
    payload = np.memmap(verified(legacy / path, checksum), "u1", "r")
    codes = payload[4000020:4000020+width*1000000].reshape(-1, width)
    norms = payload[-4000000:].view("<f4")
    require(digest(codes) == profile["codes_sha256"] and
            digest(norms) == profile["norms_sha256"], "flat sidecar drift")

    root = legacy / "canonical-lsq-25k-strong-v1/seed-20260925"
    with np.load(verified(root / "lsq.models.npz", receipt["source_hashes"]["models"])) as data:
        model = dict(data)
    tables = payload[4000020+width*1000000:-4000000]
    require(tables.tobytes() == model[key+"_codebooks"].tobytes() + model["centroids"].tobytes(),
            "different books or base")
    return model, codes, norms


def run(artifacts):
    path = artifacts / "legacy-tmp/native-ann-confirmation-v1/de-1m/e5/evaluation-document-vectors.f32"
    docs = np.memmap(verified(path, CORPUS), "<f4", "r").reshape(1000000, 384)
    thq = artifacts / "legacy/canonical-thq4-table-v1/thq4-document-codes.u8"
    source = np.memmap(verified(thq, BASE), "u1", "r").reshape(len(docs), 96)
    report = {"runner": sha(Path(__file__)), "materializer": sha(Path(flat.__file__)),
              "faiss": faiss.__version__, "threads": faiss.omp_get_max_threads(),
              "pools": [[p["internal_api"], p["version"], p["num_threads"]]
                        for p in threadpool_info()]}
    for width in (32, 48):
        model, codes, norms = check(artifacts, width)
        centers = model["centroids"]
        small, _ = generate(flat.make_lsq(model, width), docs[:4096], source[:4096], centers)
        same = int(np.all(small == codes[:4096], axis=1).sum())
        require(same != 4096, "batch-size control did not distinguish the flat rows")

        encoder = flat.make_lsq(model, width)
        require((encoder.encode_ils_iters, encoder.icm_iters, encoder.nperts) == (1, 1, 1),
                "encoding settings changed")
        mismatched = []
        code_stream, norm_stream = hashlib.sha256(), hashlib.sha256()
        for start in range(0, len(docs), 65536):
            block = slice(start, start + 65536)
            values, lengths = generate(encoder, docs[block], source[block], centers)
            code_stream.update(values.tobytes())
            norm_stream.update(lengths.tobytes())
            changed = np.any(values != codes[block], axis=1)
            changed |= lengths.view("<u4") != norms[block].view("<u4")
            mismatched.extend((start + np.flatnonzero(changed)).tolist())
        report[str(width)] = dict(matched=len(docs)-len(mismatched), first_misses=mismatched[:8],
                                  batch_rows=65536, seed=encoder.random_seed, chunk=encoder.chunk_size,
                                  same_codes_at_4096=same, codes=code_stream.hexdigest(),
                                  norms=norm_stream.hexdigest())
    print(json.dumps(report, indent=2), flush=True)
    require(all(report[key]["matched"] == len(docs) for key in ("32", "48")),
            "LSQ replay differs: see first_misses; no tolerance")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("artifacts", type=Path)
    parser.add_argument("--blas-threads", type=int, choices=(1, 6),
                        help="diagnostic override with six OpenMP workers; otherwise leave both pools untouched")
    args = parser.parse_args()
    if args.blas_threads is None:
        # The available materializer does not set a worker limit. Record the
        # actual pools, without assuming the archived host had these settings.
        run(args.artifacts)
    else:
        with threadpool_limits(6, user_api="openmp"), threadpool_limits(args.blas_threads, user_api="blas"):
            run(args.artifacts)
