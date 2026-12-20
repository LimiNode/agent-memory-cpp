"""Directional CPU-only edits with fixed routing parameters; not durable update latency."""
import argparse
import hashlib
import json
from pathlib import Path
import sys
import time

import numpy as np
from threadpoolctl import threadpool_limits

from prepare_nf import require, sha


def read(path):
    return json.loads(path.read_bytes())


def load(item):
    ids, counts = (np.fromfile(item[k], "<u4") for k in ("order", "counts"))
    require(counts.sum() == len(ids) and np.array_equal(np.sort(ids), np.arange(len(ids))),
            "incomplete membership")
    starts = np.r_[0, counts.astype(np.int64).cumsum()]
    address = np.empty(len(ids), np.int32)
    address[ids] = np.repeat(np.arange(len(counts)), counts)
    return address, {j: np.sort(ids[starts[j]:starts[j+1]]) for j in np.flatnonzero(counts)}


def move(groups, i, old, target):
    empty = np.empty(0, np.int32)
    if old == target:
        return [groups[old]]
    prev = groups[old]
    return [prev[prev != i], np.sort(np.append(groups.get(target, empty), i))]


def changed(groups, i, old, target, docs, replacement):
    result = []
    for group in move(groups, i, old, target):
        if not len(group):
            continue
        vectors = docs[group]
        vectors[group == i] = replacement
        result.append(vectors)
    return result


def pack_head(transfer, rows, is_k8):
    # Reuse the reference selectors. Rebase local IDs in ascending corpus
    # order to preserve the tie-break; no dense global array per update.
    blocks = []
    for vectors in rows:
        labels = np.zeros(len(vectors), dtype=np.uint32)
        index = transfer.width.scale.build_index(labels, 1)
        if is_k8:
            _, prototypes, sizes, _ = transfer.multi.build_nested_prototypes(
                vectors, labels, index, 8)
            blocks.append(prototypes[:sizes[0], 0].copy())
        else:
            _, selected, sizes = transfer.far.build_actual_representatives(
                vectors, labels, index, 32)
            reps = vectors[selected[:sizes[0], 0]]
            prefix = reps[:16]
            mean = np.add.reduceat(prefix, [0], axis=0)/np.array([len(prefix)])[:, None]
            scales = np.max(np.abs(reps), axis=1)/np.float32(127)
            codes = np.rint(reps/scales[:, None]).clip(-127, 127).astype(np.int8)
            blocks.append((mean.astype("<f4"), codes, scales))
    return blocks


def elapsed(t):
    return (time.perf_counter_ns()-t)/1000


def frozen_labels(root, checkpoint, width, params, item, docs, manifest, seed, model):
    if item["reuse"]:
        # This is the imported 1M historical partition, NOT a refit on this machine.
        data, = [d for d in checkpoint["datasets"] if d["id"] == "de-1m"]
        row, = [r for r in data["routes"] if r["seed"] == seed and r["width"] == 16]
        path = root/"materialized"/data["id"]/row["id"]/"document-addresses.u32le"
        require(sha(path) == row["document_addresses"]["sha256"] and
                row["model_sha256"] == model and len(docs) == data["document_count"],
                "historical routing mismatch")
        return np.fromfile(path, "<u4"), np.asarray(row["threshold"], "<f4")
    # BLAS tiling matters at a median. Restore the build's batch size and
    # thread count, not the one-thread policy of the timed edits.
    with threadpool_limits(limits=manifest["threads"]):
        raw = width.scale.infer_batched(docs, params)[:, :manifest["bits"]]
        med = np.median(raw, axis=0)
        return width.addresses_from_logits(raw-med), med


def edit(args):
    sys.path.insert(0, str(args.bench))
    import r4_transfer_controls as transfer
    from r4_screen_build import SEEDS

    f = args.manifest
    m = read(f)
    n, bits = m["n"], m["bits"]
    require(not m["nf"], "DE performance control only")
    for path, digest in m["hashes"].items():
        if path.endswith((".order", ".counts", ".mean")):
            require(sha(f.parent/path) == digest, "changed layout")
    docs = np.memmap(m["docs"], "<f4", "r", shape=(n,384))
    require(hashlib.sha256(docs).hexdigest() == m["prefix_sha"], "wrong input")
    model_path = args.width/"materialized/manifest.json"
    require(sha(model_path) == "1e1e7f83072a8114f48e4018ab5744ccfa8cfe0fa445e19972a936c93c0d25b9",
            "model set")
    checkpoint = read(model_path)
    ordinals = np.linspace(0, n-1, 32, dtype=np.int64)
    cold = np.roll(docs[ordinals], 1, axis=1)
    ivf, groups = load(m["ivf"])
    centers = np.fromfile(m["ivf"]["mean"], "<f4").reshape(-1,384)
    report = dict(source=sha(Path(__file__)), manifest=sha(f), n=n, ordinals=ordinals.tolist(),
                  ivf=[], routes=[], frozen_centers=True, durable=False)
    for i, vector in zip(ordinals, cold, strict=True):
        t = time.perf_counter_ns()
        dest = int((centers @ vector).argmax())
        migrated = move(groups, i, ivf[i], dest)
        report["ivf"].append([elapsed(t), sum(map(len, migrated)), int(dest != ivf[i])])

    for item, seed in zip(m["seeds"], SEEDS, strict=True):
        row, = [r for r in checkpoint["models"] if r["seed"] == seed and r["width"] == 16]
        path = args.width/"models"/row["file"]
        require(sha(path) == row["sha256"], "substituted model")
        params, _ = transfer.width.trainer.read_model(path)
        # Reconstruct the frozen address map OUTSIDE the timed edit.
        labels, med = frozen_labels(args.width, checkpoint, transfer.width, params,
                                    item, docs, m, seed, row["sha256"])
        dense, groups = load(item)
        keys = np.unique(labels)
        require(len(keys) == len(groups) and np.array_equal(labels, keys[dense]),
                "address population mismatch")
        groups = {int(keys[j]): data for j, data in groups.items()}
        events = []
        for i, vector in zip(ordinals, cold, strict=True):
            t = time.perf_counter_ns()
            code = transfer.width.scale.infer_batched(vector[None,:], params)[:, :bits]
            dest = int(transfer.width.addresses_from_logits(code-med)[0])
            old = int(labels[i])
            local = changed(groups, i, old, dest, docs, vector)
            membership = elapsed(t)
            t = time.perf_counter_ns()
            k8 = pack_head(transfer, local, True)
            bank_time = elapsed(t)
            t = time.perf_counter_ns()
            ff = pack_head(transfer, local, False)
            ff_time = elapsed(t)
            require(sum(len(x) for x in k8) == sum(min(8,len(x)) for x in local)
                    and all(np.isfinite(a).all() for p in ff for a in p), "invalid bank")
            events.append([membership, bank_time, ff_time, sum(map(len,local)), int(old != dest)])
        report["routes"].append(dict(seed=seed, model=sha(path), events=events,
                                     population_sha=hashlib.sha256(labels.astype("<u4")).hexdigest(),
                                     occupied=len(keys), threshold=med.tolist()))
    times = np.sum([a["events"] for a in report["routes"]], axis=0)
    for k, values in (("ivf_us", np.asarray(report["ivf"])[:,0]), ("bank_us", times[:,0]+times[:,1]),
                      ("ff_us", times[:,0]+times[:,2]), ("ff_documents", times[:,3])):
        report[k] = np.percentile(values, [50,95,99]).tolist()
    return report


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("bench","width","manifest","out"):
        p.add_argument(key, type=Path)
    args = p.parse_args()
    with threadpool_limits(limits=1):
        result = edit(args)
    with args.out.open("x", encoding="utf-8") as f:
        print(json.dumps(result, sort_keys=True, allow_nan=False), file=f)
    print(result["n"],result["ivf_us"],result["bank_us"],result["ff_us"])
