"""Historical artifact-bound Product Compact smoke; not independent quality."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess

import numpy as np


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def verified(path, expected):
    require(digest(path) == expected, str(path))
    return path


def main(args):
    legacy = args.artifacts / "legacy"
    de = args.artifacts / "legacy-tmp/native-ann-confirmation-v1/de-1m"
    payload = verified(legacy / "codec-serving-closure-output/tq1-pq8-64.payload.bin",
                       "5b479224262413de885f9880d99cb046ea10e3c9051979b91b00621f8a31f0da").read_bytes()
    codes = verified(legacy / "canonical-thq4-table-v1/thq4-document-codes.u8",
                     "0a0c825720bccef97a0fd1af5c7727671b5e0a79be09b643e0fcb558236e2b70")
    thresholds = verified(args.artifacts / "legacy-tmp/thq-full-scan-v1/thq4-quantile-thresholds.f32",
                          "ceaa7ed312525bfa81a96b9f53aa79fb7f210387eb190a752051165dbdbd37a4")
    documents = verified(de / "e5/evaluation-document-vectors.f32",
                         "d4f67ebe91faa159eaaeb7884281ad0d0057c27cdb67c4007f260c6442636007")
    ids = verified(de / "e5/evaluation-document-ids.jsonl",
                   "4496b62e6243a90d1b64cc97c7eb12239b397f71ddcf743ad18fa82b3dcf832c")
    source = verified(de / "prepared/evaluation-documents.jsonl",
                      "94122ee1d2832d121d9b1d32e3ef560ae6ae22a49943c4e54deb54f0bbe16c2b")
    # First three frozen serving rows, independent of scores or route.
    require(struct.unpack_from("<4I", payload, 8) == (384, 18362, 8, 0), "model shape")
    selected = list(struct.unpack_from("<3i", payload, 24))
    raw = []
    with ids.open(encoding="utf-8") as keys, source.open(encoding="utf-8") as bodies:
        for i, (key, body) in enumerate(zip(keys, bodies, strict=True)):
            if i in selected:
                doc = json.loads(body)
                require(json.loads(key)["id"] == doc["id"], "source ID mismatch")
                raw.append(doc["text"].encode())
            if i == selected[-1]:
                break
    require(len(raw) == 3, "missing source")
    args.output.mkdir()
    artifact = args.output / "model-and-rows.bin"
    with artifact.open("xb") as out, documents.open("rb") as vectors, codes.open("rb") as base:
        out.write(thresholds.read_bytes())
        out.write(payload[-399360:])
        for index, key in enumerate(selected):
            vectors.seek(key * 1536)
            fp = vectors.read(1536)
            base.seek(key * 96)
            code = base.read(96)
            levels = np.sum(np.frombuffer(fp, dtype="<f4")[:, None] >
                            np.fromfile(thresholds, "<f4").reshape(384, 3), axis=1)
            packed = (levels.reshape(-1, 4) @ [1, 4, 16, 64]).astype("u1")
            require(code == packed.tobytes(), "independent THQ byte mismatch")
            out.write(fp + code + struct.pack("<I", len(raw[index])) + raw[index])
    exe = str(args.executable.resolve())
    receipt = subprocess.check_output([exe, "packed-real-build", str(args.output)], text=True).strip()
    require(len(receipt) == 128, "generation receipt")
    timing = subprocess.check_output([exe, "packed-real-query", str(args.output), receipt], text=True)
    print(json.dumps({"selected": selected, "artifact": digest(artifact), "generation": receipt,
                      "binary": digest(args.executable), "timings": timing.strip(),
                      "file_bytes": (args.output / "product.mdbx").stat().st_size}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("artifacts", "output", "executable"):
        parser.add_argument("--" + name, type=Path, required=True)
    main(parser.parse_args())
