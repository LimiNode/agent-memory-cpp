"""New 1M side64 publication for the independent managed storage consumer."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import time

import numpy as np

from r4_match_codes import windows
from r4_matched_k1 import frozen
from r4_reconstruct_heads import CORPUS
from r4_screen_inputs import require, sha


def run(args):
    src = args.root / "legacy-tmp/native-ann-confirmation-v1/de-1m/e5/evaluation-document-vectors.f32"
    base = args.root / "legacy/canonical-thq4-table-v1/thq4-document-codes.u8"
    require(sha(src) == CORPUS and sha(base) ==
            "0a0c825720bccef97a0fd1af5c7727671b5e0a79be09b643e0fcb558236e2b70", "document drift")
    docs = np.memmap(src, mode="r", dtype="<f4").reshape(1000000, 384)
    thq = np.memmap(base, mode="r", dtype="u1").reshape(len(docs), 96)
    table, thresholds = frozen(args.root, "base"), frozen(args.root, "thresholds")
    payload = frozen(args.root, "tq").read_bytes()
    require(payload[-399360:-393216] == table.read_bytes(), "base drift")
    args.output.mkdir()
    target = args.output / "side64.bin"
    start = time.monotonic()
    with target.open("xb") as out, tempfile.TemporaryDirectory(dir=args.output) as tmp:
        path = Path(tmp)
        pq = path / "pq"
        pq.write_bytes(payload[-393216:])
        for lo in range(0, len(docs), 49152):
            batch = docs[lo:lo+49152]
            batch.tofile(path / "means")
            rows = path / "rows"
            subprocess.run([args.binary, "--encode-rows", path, thresholds, table, pq, rows], check=True)
            data = rows.read_bytes()
            require(len(data) == 160*len(batch) and data[:96*len(batch)] ==
                    thq[lo:lo+len(batch)].tobytes(), "different common layer")
            out.write(data[96*len(batch):])
            rows.unlink()
            print(lo+len(batch), flush=True)
    elapsed = time.monotonic() - start
    require(target.stat().st_size == 64000000, "partial side")
    ids, _ = windows(args.windows, 'de')
    require(len(ids) == 135946 and np.array_equal(ids, np.fromfile(args.codes/"de/ids", "<i4")),
            "window identifiers")
    side = np.memmap(target, dtype="u1", mode="r").reshape(-1, 64)
    require(sha(args.codes/"de/pq") == "f05ce1d9c5b1e32516aacae3d97488a16666cb1a907a0d8965133cfbb4aed70d"
            and side[ids].tobytes() == (args.codes/"de/pq").read_bytes(), "window code drift")
    return dict(rows=len(docs), encoder=sha(args.binary), documents=CORPUS, base=sha(base),
                paired=len(ids), paired_sha=sha(args.codes/"de/pq"), side=sha(target), seconds=elapsed)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for key in ("root", "binary", "windows", "codes", "output"):
        cli.add_argument(key, type=Path)
    opts = cli.parse_args()
    record = run(opts)
    with (opts.output/"manifest.json").open("x", encoding="utf-8") as file:
        json.dump(record, file, sort_keys=True, indent=2)
    print(record)
