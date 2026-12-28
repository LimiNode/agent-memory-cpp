"""Source-bound sidecars for #852. Materialization only, never on a read."""
import argparse
import json
from pathlib import Path
import time

import numpy as np
from threadpoolctl import threadpool_limits

from prepare_screen import dump
from r4_matched_de import BASE, CORPUS, FLAT, QUERY, pinned, verified
from r4_screen_layers import INPUTS, require, rslm1, sha


def from_payload(legacy, root, name, centers):
    path, width, digest = FLAT[name]
    raw = np.memmap(verified(legacy/path, digest), "u1", "r")
    if name == "lsq32":
        require(bytes(raw[:7]) == b"AMLSQ01" and
                np.array_equal(raw[20:4000020].view("<i4"), np.arange(1000000)), "LSQ IDs")
        start = 4000020
        books = start + width*1000000
        centroid = books + width*256*384*4
        norms = centroid + 6144
        stop = norms + 4000000
        table = raw[books:centroid]
    else:
        require(bytes(raw[:8]) == b"AMPLSQF1", "PLSQ header")
        start = 24
        norms = start + width*1000000
        centroid = norms + 4000000
        books = centroid + 6144
        stop = books + width*256*48*4
        table = raw[books:stop]
    require(len(raw) == stop and raw[centroid:centroid+6144].tobytes() == centers.tobytes(), "centers")
    splits = 1 if name == "lsq32" else 8
    dump(root, name+".book", table)
    code = raw[start:start+width*1000000].reshape(-1, width)
    norm = raw[norms:norms+4000000].view("<f4")
    require(np.all(np.isfinite(norm) & (norm > 0)), "invalid norm")
    dump(root, "de."+name, np.column_stack((code, norm[:, None].view("u1"))))
    return table.view("<f4").reshape(splits, width//splits, 256, 384//splits)


def make_rslm(docs, packed, centers, root):
    with (root/"de.rslm1").open("xb") as file:
        for i in range(0, len(docs), 4096):
            levels = (packed[i:i+4096, :, None] >> np.arange(0, 8, 2, dtype="u1")) & 3
            base = centers[np.arange(384), levels.reshape(-1, 384)]
            side = rslm1(docs[i:i+4096], base)
            side.tofile(file)
            if not i % 65536:
                print("RSLM", i, flush=True)


def check_rslm(legacy, root):
    src = legacy/"rslm1-faithful-closure-v1"
    info = json.loads(verified(src/"materialization.receipt.json",
        "3c64494f57dfa04f082bdecfee4cabcaadc8bc8beb601c44b9edce759f59f2e9").read_bytes())
    subset = np.fromfile(verified(src/"candidate.ids.i4", info["candidate_ids_sha256"]), "<i4")
    rows = np.memmap(root/"de.rslm1", "u1", "r").reshape(1000000, 52)[subset]
    for f, k, column in (("symbols.u8", "symbols", slice(0, 48)),
                         ("inner-scale.u16", "inner_scale", slice(48, 50)),
                         ("outer-scale.u16", "outer_scale", slice(50, 52))):
        old = verified(src/("rslm1."+f), info["models"]["1"][k+"_sha256"])
        require(np.array_equal(rows[:, column].ravel(), np.fromfile(old, "u1")), "changed "+k)
    return len(subset)


def de(artifacts, live, root):
    root.mkdir()
    legacy = artifacts/"legacy"
    docs = verified(artifacts/"legacy-tmp/native-ann-confirmation-v1/de-1m/e5/evaluation-document-vectors.f32", CORPUS)
    thq = verified(legacy/"canonical-thq4-table-v1/thq4-document-codes.u8", BASE)
    path, pin = INPUTS["base"]
    centers = np.fromfile(verified(artifacts/path, pin), "<f4").reshape(384, 4)
    dump(root, "base", centers)
    for k in ("thresholds", "tq"):
        path, pin = INPUTS[k]
        blob = verified(artifacts/path, pin)
        raw = np.memmap(blob, "u1", "r")
        if k == "tq":
            require(raw[-399360:-393216].tobytes() == centers.tobytes(), "PQ base")
            dump(root, "pq.book", raw[-393216:])
        else:
            dump(root, "thresholds", raw)
    pools = pinned(live/"candidates.npz")
    dump(root, "de.held", pools["held"])
    dump(root, "de.teachers", pools["teachers"].astype("<u4"))
    queries = verified(live/"2026082701/queries.f32", QUERY)
    for name in ("lsq32", "plsq4", "plsq6"):
        from_payload(legacy, root, name, centers)
    start = time.perf_counter()
    make_rslm(np.memmap(docs, "<f4", "r").reshape(-1, 384),
              np.memmap(thq, "u1", "r").reshape(-1, 96), centers, root)
    return dict(n=1000000, q=152, docs=docs.as_posix(), queries=queries.as_posix(), thq=thq.as_posix(),
                source=[CORPUS, QUERY, BASE], rslm_seconds=time.perf_counter()-start,
                matched_rslm=check_rslm(legacy, root))


def save(root, name, evidence):
    evidence.update(script=sha(Path(__file__)),
                    hashes={p.name: sha(p) for p in root.iterdir() if p.is_file()})
    with (root/(name+".json")).open("x") as f:
        json.dump(evidence, f, indent=2)
    print(evidence, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("artifacts", "live", "out"):
        parser.add_argument(key, type=Path)
    cfg = parser.parse_args()
    with threadpool_limits(1):
        save(cfg.out, "de", de(cfg.artifacts, cfg.live, cfg.out))
