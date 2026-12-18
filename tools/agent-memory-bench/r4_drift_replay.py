"""Reopen the frozen long-stream files. Never silently reassign a published version."""
import argparse
import hashlib
import json
from pathlib import Path
import tempfile
import subprocess

import numpy as np
from threadpoolctl import threadpool_limits

from r4_drift_stream import CHECKS, FLUSHES, edits, histogram
from r4_matched_k1 import frozen
from r4_screen_build import load, matrix
from r4_screen_inputs import require, sha
from r4_screen_maintenance import advance, recover
from r4_screen_stream import DELETE, DIM, EVENTS, FLUSH, INSERT, UPDATE, LOCK, prefix_models


def replay(ledger, heads, first, previous):
    # Reverse replay (last visible version wins) independent of dirty sets.
    latest = {}
    seen = set(heads)
    ceiling = previous
    for row in ledger:
        uid, kind = row[:2]
        if kind == INSERT:
            require(uid > ceiling, "reused UID")
            ceiling = uid
            seen.add(uid)
        else:
            require(uid in seen and kind in (UPDATE, DELETE), "wrong transition")
            if kind == DELETE:
                seen.remove(uid)
    for i in reversed(range(len(ledger))):
        uid = ledger[i, 0]
        if uid in seen:
            latest[uid] = first + i
            seen.remove(uid)
    latest.update({k: heads[k] for k in seen})
    return latest, ceiling

def verify_codes(binary, root, x, codes, shape, capture=False):
    require(len(x) == len(codes) and shape > 0, "row count")
    checked = np.empty((len(x), 160), dtype="u1") if capture else None
    table, thresholds = frozen(root, "base"), frozen(root, "thresholds")
    payload = frozen(root, "tq").read_bytes()
    require(payload[-399360:-393216] == table.read_bytes(), "base drift")
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        pq = path / "pq"
        pq.write_bytes(payload[-393216:])
        for lo in range(0, len(x), shape):
            block = x[lo:lo+shape]
            block.tofile(path / "means")
            target = path / "rows"
            subprocess.run([binary, "--encode-rows", path, thresholds, table, pq, target], check=True)
            data = target.read_bytes()
            target.unlink()
            require(len(data) == 160*len(block), "row extent")
            for i in range(len(block)):
                offset = 96*len(block) + i*64
                row = data[i*96:i*96+96] + data[offset:offset+64]
                require(hashlib.sha256(row).digest() == codes[lo+i].tobytes(), "row drift")
                if capture:
                    checked[lo+i] = np.frombuffer(row, dtype="u1")
    return checked


def verify(args):
    old, prefix, hashes = recover(args.edits, args.journal)
    heads = {}
    advance(heads, prefix, 0, EVENTS)
    original = matrix(args.source, "arg")
    report = json.loads((args.work / "results.json").read_bytes())
    extension = args.work / "extension.npz"
    require(sha(extension) == args.sha256 == report["journal"] and
            report["checkpoint"] == LOCK["journal"]["dump"], "unrelated extension")
    with np.load(extension) as saved:
        records, vectors, codes = saved["labels"], saved["vectors"], saved["hashes"]
    n = FLUSHES * FLUSH
    require(records.shape == (n, 6) and vectors.shape == (n, DIM) and codes.shape == (n, 32)
            and vectors.dtype == "<f4" and codes.dtype == "u1" and np.issubdtype(records.dtype, np.integer),
            "extension shape")
    for record, vec, generated in zip(records, vectors, edits(original, heads), strict=True):
        uid, kind, expected = generated
        require(uid == record[0] and kind == record[1] and np.array_equal(expected, vec), "edit drift")
    alive = records[:, 1] != DELETE
    require(not np.any(codes[~alive]) and not np.any(records[~alive, 2:]), "tombstone")
    previous = int(prefix[:, 0].max())
    merged = np.vstack((prefix, records))
    initial = histogram(merged[:, 2:], np.array(list(heads.values())))
    require(len(report["pages"]) == FLUSHES, "missing flush")
    for batch, page in enumerate(report["pages"], 1):
        block = records[(batch-1)*FLUSH:batch*FLUSH]
        heads, previous = replay(block, heads, EVENTS+(batch-1)*FLUSH, previous)
        live = np.array(list(heads.values()))
        current = histogram(merged[:, 2:], live)
        require(len(live) == 8403 and page["batch"] == batch and ("quality" in page) == (batch in CHECKS)
                and page["max_cell"] == current.max(axis=1).tolist()
                and page["total_variation"] == (abs(current-initial).sum(axis=1)/(2*len(live))).tolist(),
                "visibility drift")
    # Restore insertion order for the actual published digest (replacing
    # a UID does not change order; never revive a deleted UID).
    order = np.array([heads[i] for i in sorted(heads)])
    bound = hashlib.sha256(np.vstack((hashes, codes))[order].tobytes()).hexdigest()
    require(report["pages"][-1]["rollover"]["hash"] == bound, "live codes")
    centres = args.edits / "centres"
    require(sha(centres) == LOCK["journal"]["frozen"]["centres"], "IVF identity")
    x = vectors[alive]
    y = (x @ np.fromfile(centres, "<f4").reshape(64, DIM).T).argmax(axis=1)
    require(np.array_equal(records[alive, 2], y), "IVF drift")
    model = load("run-neuroute-width-scale-budget")
    for j, (params, median, *_) in enumerate(prefix_models(args.training), 3):
        logits = model.scale.infer_batched(x, params)
        require(np.array_equal(records[alive, j], model.addresses_from_logits(logits-median)), "head drift")
    # This is an offline reproduction check. Do not use the re-encoded
    # codes to repair, compact or replace the published representation.
    if not args.all_routes:
        verify_codes(args.binary, args.root, x, codes[alive], 4095)
    else:
        require(args.full_pass, "--all-routes requires --full-pass")
    if args.full_pass:
        from r4_drift_full_pass import audit_stream, frozen_skips, receipt
        pinned = receipt()
        require(pinned["inputs"] == dict(extension=args.sha256, live_codes=bound,
                                           results=sha(args.work / "results.json")), "unfrozen input")
        queries = matrix(args.source, "arg", True)
        skip = frozen_skips(args.full_pass, "arg", len(original), len(queries))
        audit = audit_stream(merged, np.vstack((old, vectors)), queries[:64], skip[:64], report["pages"][-1])
        require(audit == pinned["stream"], "full pass ranking drift")
        print(json.dumps(audit, sort_keys=True))
        if args.all_routes:
            from r4_rolling_selection import rolling
            data = np.vstack((old, vectors))
            stored = merged[:, 1] != DELETE
            checked = verify_codes(args.binary, args.root, data[stored],
                                   np.vstack((hashes, codes))[stored], 4095, capture=True)
            print(json.dumps(rolling(merged, data, queries[:64], skip[:64], checked,
                                     args.root, audit), sort_keys=True, allow_nan=False))
    print(FLUSHES, len(x), bound, sha(args.binary))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "training", "edits", "journal", "root", "binary", "work"):
        cli.add_argument(key, type=Path)
    cli.add_argument("sha256", help="separately approved digest of extension.npz")
    cli.add_argument("--full-pass", type=Path, metavar="ARG_ROUTES",
                     help="verify exclusions and score every live version after each flush")
    cli.add_argument("--all-routes", action="store_true",
                     help="also attribute routing and scoring at every live cut (offline)")
    with threadpool_limits(1):
        verify(cli.parse_args())
