"""Use the first 256 eligible rows of the historical DE serving union, not a new holdout."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

import numpy as np


def pinned(path, digest):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"input drift: {path.name}")
    return data


def prepare(artifacts, side_path, verifier):
    pinned(verifier / "r4_screen_verify_codecs.py",
           "770278b48882ded4c48297bfb21ea63bfb91ad64b353198e06a5c71a2aab168f")
    sys.path.insert(0, str(verifier))
    from r4_screen_verify_codecs import tq_inverse

    de = artifacts / "legacy-tmp/native-ann-confirmation-v1/de-1m"
    legacy = artifacts / "legacy"
    payload = pinned(legacy / "codec-serving-closure-output/tq1-pq8-64.payload.bin",
                     "5b479224262413de885f9880d99cb046ea10e3c9051979b91b00621f8a31f0da")
    if struct.unpack_from("<4I", payload, 8) != (384, 18362, 8, 0):
        raise ValueError("unexpected serving payload")
    positions = struct.unpack_from("<18362I", payload, 24)
    if sorted(set(positions)) != list(positions) or positions[-1] >= 1000000:
        raise ValueError("expected distinct ascending ordinals")
    names = pinned(de / "e5/evaluation-document-ids.jsonl",
                   "4496b62e6243a90d1b64cc97c7eb12239b397f71ddcf743ad18fa82b3dcf832c")
    bodies = pinned(de / "prepared/evaluation-documents.jsonl",
                    "94122ee1d2832d121d9b1d32e3ef560ae6ae22a49943c4e54deb54f0bbe16c2b")
    ids, text = [], []
    offset = 0
    for i, (name, body) in enumerate(zip(names.splitlines(), bodies.splitlines(), strict=True)):
        if i != positions[offset]:
            continue
        offset += 1
        doc = json.loads(body)
        if doc["id"] != json.loads(name)["id"]:
            raise ValueError("source mismatch")
        raw = doc["text"].encode("utf-8")
        if 0 < len(raw) <= 1024:
            ids.append(i)
            text.append(raw)
        if len(ids) == 256 or offset == len(positions):
            break
    if len(ids) != 256:
        raise ValueError("missing inputs")
    vectors = np.frombuffer(pinned(de / "e5/evaluation-document-vectors.f32",
        "d4f67ebe91faa159eaaeb7884281ad0d0057c27cdb67c4007f260c6442636007"), "<f4").reshape(-1, 384)[ids]
    thresholds = np.frombuffer(pinned(artifacts / "legacy-tmp/thq-full-scan-v1/thq4-quantile-thresholds.f32",
        "ceaa7ed312525bfa81a96b9f53aa79fb7f210387eb190a752051165dbdbd37a4"), "<f4").reshape(384, 3)
    codes = np.frombuffer(pinned(legacy / "canonical-thq4-table-v1/thq4-document-codes.u8",
        "0a0c825720bccef97a0fd1af5c7727671b5e0a79be09b643e0fcb558236e2b70"), "u1").reshape(-1, 96)[ids]
    sides = np.frombuffer(pinned(side_path,
        "bb614ddc9db3ff6a84c001a7faa139bbb9f3e9638a02f56619a3d939142bf391"), "u1").reshape(-1, 64)[ids]
    levels = (vectors[:, :, None] > thresholds).sum(axis=2)
    if not np.array_equal(codes, (levels.reshape(-1, 96, 4) @ [1, 4, 16, 64]).astype("u1")):
        raise ValueError("THQ mismatch")
    params = payload[-399360:]
    base = np.frombuffer(params[:6144], "<f4").reshape(384, 4)
    books = np.frombuffer(params[6144:], "<f4").reshape(8, 256, 48)
    signs = np.unpackbits(sides[:, :48], axis=1, bitorder="little")*2.0-1.0
    decoded = base[np.arange(384), levels] + tq_inverse(signs * 0.7978846) * sides[:, 48:52].copy().view("<f4")
    decoded += books[np.arange(8), sides[:, 52:60]].reshape(-1, 384)
    norms = sides[:, 60:].copy().view("<f4")
    if not np.array_equal(norms.ravel(), np.linalg.norm(decoded, axis=1).astype("<f4")):
        raise ValueError("incorrect stored norms")
    query = vectors[0].astype("f8")
    scores = (decoded / norms) @ (query / np.linalg.norm(query))
    if not np.all(np.isfinite(scores)):
        raise ValueError("nonfinite reference")
    return params + b"".join(struct.pack("<IId", i, len(t), s) + v.tobytes() + c.tobytes() + r.tobytes() + t
                             for i, t, s, v, c, r in zip(ids, text, scores, vectors, codes, sides, strict=True))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for key in ("artifacts", "side", "verifier", "output"):
        cli.add_argument(key, type=Path)
    args = cli.parse_args()
    fixture = prepare(args.artifacts, args.side, args.verifier)
    with args.output.open("xb") as stream:
        stream.write(fixture)
    print(len(fixture), hashlib.sha256(fixture).hexdigest())
