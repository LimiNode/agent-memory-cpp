#!/usr/bin/env python3
"""Replay original NeuRoute inference, FF32 refinement and full posting fusion."""

import argparse
import importlib.util
from pathlib import Path
import subprocess
import time

import numpy as np


HERE = Path(__file__).resolve().parent
NOTES = HERE.parents[1] / "guides" / "experiments"
spec = importlib.util.spec_from_file_location("k8", HERE / "retrain-neuroute-k8.py")
k8 = importlib.util.module_from_spec(spec)
spec.loader.exec_module(k8)
load, read, require, sha = k8.load, k8.read, k8.require, k8.width.sha256
SEEDS = (2026082701, 2026082702, 2026082703)
DEPTHS = (8192, 16384)
ANCHORS = read(HERE / "neuroute-task-aware-probe-scheduler.example.json")["activation"]
MANIFEST = ANCHORS["width_materialization_sha256"]
FULL_GATE = "2b749fefc903c3e5632aa955966a41ebe6d5cca8a1647ca30134bb09941ed9bb"
QUERY_SHA = "abe14a8790bd488fc91b01b4b1d6ab664db1d2f2d69e67147ed8439f54c73191"


def verified(path, expected):
    require(sha(path) == expected, f"source identity mismatch: {path.name}")
    return path


def one(rows, **attrs):
    result, = [r for r in rows if all(r[k] == v for k, v in attrs.items())]
    return result


def frozen_width(root):
    manifest = read(verified(root / "materialized/manifest.json", MANIFEST))
    verified(root / "result.json", ANCHORS["width_result_sha256"])
    verified(root / "evidence.json", ANCHORS["width_evidence_sha256"])
    require(manifest["contract_sha256"] == sha(k8.WIDTH), "width recipe mismatch")
    return manifest


def infer(args, manifest, data, name, seed):
    entry = one(manifest["models"], width=16, seed=seed)
    original = verified(args.width / "models" / entry["file"], entry["sha256"])
    model = k8.width.model_path(args.trained, 16, seed) if args.trained else original
    arrays, meta = k8.trainer.read_model(model)
    require(meta["seed"] == seed and meta["width"] == 16, "checkpoint mismatch")
    saved = one(manifest["datasets"], id=name)
    route = one(saved["routes"], width=16, seed=seed)
    require(route["model_sha256"] == entry["sha256"], "address-model mismatch")
    path = args.width / "materialized" / name / route["id"] / "document-addresses.u32le"
    reference = np.fromfile(verified(path, route["document_addresses"]["sha256"]), "<u4")
    raw = k8.scale.infer_batched(data["documents"], arrays)
    median = np.median(raw, axis=0).astype("<f4")
    address = k8.width.addresses_from_logits(raw - median)
    require(address.shape == reference.shape, "address coverage mismatch")
    mismatch = int(np.count_nonzero(reference != address))
    record = {"seed": seed, "model": sha(model), "original_model": entry["sha256"],
              "addresses": k8.digest(address), "reference": k8.digest(reference),
              "different": mismatch, "occupied": int(np.unique(address).size),
              "threshold_matches": np.array_equal(median, route["threshold"])}
    print(name, record, flush=True)
    return record, address, reference


def rebuild(data, address, seed, folder, archive, historical):
    """Repeat the real-doc FF32 selection, representatives first, stable tail."""
    layout = load("materialize-neuroute-r4-layout-benchmark")
    far = load("run-neuroute-r4-document-representatives")
    docs = data["documents"]
    index = k8.scale.build_index(address, 16)
    occupied, selected, sizes = far.build_actual_representatives(docs, address, index, 32)
    far.audit_representatives(address, occupied, selected, sizes, index["counts"])
    counts = index["counts"][occupied].astype("<u4")
    offsets = np.r_[0, np.cumsum(sizes, dtype=np.int64)]
    members = selected.T[np.arange(32) < sizes[:, None]].astype("<i4")
    if historical:
        require(np.array_equal(archive["centroid_offsets"], offsets) and
                np.array_equal(archive["centroid_documents"], members),
                f"{seed}: FF32 selected IDs differ")
    order, inverse, starts = layout.address_order(address, occupied, offsets, sizes, members)
    require(np.array_equal(inverse[order], np.arange(len(order))), "layout inverse mismatch")
    np.savez(folder / "postings.npz", order=order, starts=starts, counts=counts, occupied=occupied)
    # The coarse mean is over the first 16 actual representatives, NOT over
    # every member and NOT a normalized centroid. Refine uses up to 32.
    prefix = np.minimum(sizes, 16)
    ids = selected[:16].T[np.arange(16) < prefix[:, None]]
    first = np.r_[0, np.cumsum(prefix[:-1], dtype=np.int64)]
    means = (np.add.reduceat(docs[ids], first, axis=0) / prefix.astype(np.int64)[:, None]).astype("<f4")
    scales = np.max(np.abs(means), axis=0) / np.float32(127)
    scales[scales == 0] = 1
    tiled = np.zeros(((len(means) + 31) // 32 * 32, 384), dtype=np.int8)
    tiled[:len(means)] = np.rint(means / scales).clip(-127, 127)
    tiled.reshape(-1, 32, 384).transpose(0, 2, 1).tofile(folder / "coarse.i8")
    scales.astype("<f4").tofile(folder / "scale.f32")
    offsets[:-1].astype("<u4").tofile(folder / "offsets.u32")
    sizes.tofile(folder / "counts.u8")
    with (folder / "ff32.u8").open("xb") as stream:
        for i in range(0, len(members), 32768):
            vectors = docs[members[i:i+32768]]
            magnitudes = np.max(np.abs(vectors), axis=1) / np.float32(127)
            magnitudes[magnitudes == 0] = 1
            batch = np.empty((len(vectors), 388), dtype=np.uint8)
            batch[:, :384] = np.rint(vectors / magnitudes[:, None]).clip(-127, 127) + 127
            batch[:, 384:] = magnitudes.astype("<f4").view(np.uint8).reshape(-1, 4)
            batch.tofile(stream)
    return {"rows": len(counts), "representatives": len(members),
            "mean": k8.digest(means), "membership": k8.digest(members),
            "physical_order": k8.digest(order),
            "files": {p.name: sha(p) for p in sorted(folder.iterdir())}}


def native_process(args):
    """Charge the full child, including load, warmup, both depths and output."""
    import sys

    if sys.platform != "win32":
        import resource

        before = resource.getrusage(resource.RUSAGE_CHILDREN)
        subprocess.run(args, check=True)
        after = resource.getrusage(resource.RUSAGE_CHILDREN)
        return {"cpu_s": after.ru_utime + after.ru_stime - before.ru_utime - before.ru_stime}

    import ctypes as c

    with subprocess.Popen(args) as child:
        require(child.wait() == 0, "native route failed")
        # Use the retained process handle; PID sampling after exit may race reuse.
        kernel = c.WinDLL("kernel32", use_last_error=True)
        handle = c.c_void_p(int(child._handle))
        times = [c.c_ulonglong() for _ in range(4)]
        counters = (c.c_ulonglong * 6)()
        if not kernel.GetProcessTimes(handle, *(c.byref(t) for t in times)) or not kernel.GetProcessIoCounters(
                handle, c.byref(counters)):
            raise c.WinError(c.get_last_error())
        return {"cpu_s": (times[2].value + times[3].value) * 1e-7,
                "process_read_bytes": counters[3], "process_write_bytes": counters[4]}


def run_native(native, folder, layout, queries, depths=DEPTHS, count="counts.u8", tag="ff32"):
    if queries is not None:
        queries.astype("<f4").tofile(folder / "queries.f32")
    verified(folder / "queries.f32", QUERY_SHA)
    path = folder / f"{tag}.order"
    args = [native, "--benchmark-coarse-refine-int8-layout",
            folder / "coarse.i8", layout["rows"], folder / "ff32.u8", layout["representatives"],
            folder / "offsets.u32", folder / count, folder / "queries.f32",
            ",".join(map(str, depths)), 1, folder / f"{tag}.json", path,
            folder / "scale.f32", 32, "aosoa_avx2"]
    stats = native_process(list(map(str, args)))
    stats.update(order=sha(path), timing=sha(folder / f"{tag}.json"), executable=sha(native))
    with (folder / f"{tag}.process.json").open("xb") as out:
        out.write(k8.width.canonical(stats))
    return path


def ff_gate(artifacts):
    return read(verified(artifacts / "legacy/r4-full-native-route-raw/full-gate.receipt.json",
                         FULL_GATE))["native_receipts"]


def clipped(args):
    """Same K1, signed/scaled actual FF representatives, clipped refinement only."""
    records = read(args.out / "orders.json")
    gate = ff_gate(args.artifacts)
    verified(args.native, records["native"])
    require([r["seed"] for r in records["seeds"]] == list(SEEDS), "partial seed set")
    for seed in SEEDS:
        folder = args.out / str(seed)
        for k in (8, 16):
            targets = (f"counts-{k}.u8", f"ff{k}.order", f"ff{k}.json", f"ff{k}.process.json")
            require(not any((folder / f).exists() for f in targets), "clipped results already exist")
    for r in records["seeds"]:
        seed, layout = r["seed"], r["layout"]
        folder = args.out / str(seed)
        for file in ("coarse.i8", "scale.f32", "counts.u8", "offsets.u32"):
            verified(folder / file, layout["files"][file])
        sizes = np.fromfile(folder / "counts.u8", dtype="u1")
        for k in (8, 16):
            anchor = one(gate, seed=seed, k=k)
            verified(folder / "ff32.u8", anchor["store_sha256"])
            name = f"counts-{k}.u8"
            counts = np.minimum(sizes, k)
            require(k8.digest(counts) == anchor["counts_sha256"], "clipping mismatch")
            counts.tofile(folder / name)
            path = run_native(args.native, folder, layout, None, count=name, tag=f"ff{k}")
            print(seed, k, sha(path), flush=True)


def source(args):
    legacy = args.artifacts / "legacy"
    compact = read(NOTES / "2026-09-15-r4-k1-seed-pareto.receipt.json")
    bindings = read(verified(legacy / "r4-k1-aosoa-cascade-raw/cascade-corrected.receipt.json",
                             compact["native_receipt_sha256"]))
    base = args.artifacts / "legacy-tmp/native-ann-confirmation-v1"
    return dataset_and_split(base), bindings


def dataset_and_split(base):
    data = k8.dataset(base, "de-1m")
    partition = k8.partitions(data["query_ids"])
    held = partition["configuration_selection_query_ids"] + partition["internal_evaluation_query_ids"]
    return data, held


def run(args):
    manifest = frozen_width(args.width)
    (data, held), bindings = source(args)
    queries = data["queries"][held]
    args.out.mkdir(parents=True, exist_ok=False)
    report = {"runner": sha(Path(__file__)), "native": sha(args.native),
              "training_source": sha(Path(k8.__file__)), "dependencies": k8.width.source_hashes(),
              "manifest": MANIFEST, "documents": data["document_vectors_sha256"],
              "query_rows": held, "queries": k8.digest(queries),
              "historical_checkpoint": args.trained is None,
              "seeds": [], "status": "orders only; run verify-neuroute-r4-live.py"}
    for seed in args.seeds:
        started = time.perf_counter()
        record, address, _ = infer(args, manifest, data, "de-1m", seed)
        folder = args.out / str(seed)
        folder.mkdir()
        historical = record["different"] == 0 and record["threshold_matches"]
        require(args.trained or historical, "original 1M topology mismatch")
        anchor = args.artifacts / "legacy-tmp" / f"semantic-anchor-replay-seed-{seed}"
        require(read(anchor.with_suffix(".manifest.json"))["query_indices"] == held,
                "semantic archive query order differs")
        with np.load(anchor.with_suffix(".npz"), allow_pickle=False) as archive:
            require(np.array_equal(queries, archive["queries"]), "query bytes differ")
            layout = rebuild(data, address, seed, folder, archive, historical)
        expected = one(bindings["native_outputs"], seed=seed, layout="aosoa_avx2", lanes=32)
        record["layout"] = layout
        record["construction_seconds"] = time.perf_counter() - started
        if historical:
            require(layout["files"]["coarse.i8"] == expected["coarse_sha256"] and
                    layout["files"]["scale.f32"] == expected["scale_sha256"],
                    "historical K1 coarse bytes differ")
        print(seed, "layout", layout["representatives"], flush=True)
        path = run_native(args.native, folder, layout, queries)
        record.update(order=sha(path), original_order=expected["order_sha256"])
        record["order_matches"] = record["order"] == record["original_order"]
        print(seed, "native order", record["order_matches"], flush=True)
        report["seeds"].append(record)
        (args.out / "orders.json").write_bytes(k8.width.canonical(report))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("width", "artifacts", "native", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--trained", type=Path)
    parser.add_argument("--clipped", action="store_true", help="add K1 to FF8/16 on an existing run")
    parser.add_argument("--seeds", type=int, nargs="+", choices=SEEDS, default=SEEDS)
    parsed = parser.parse_args()
    (clipped if parsed.clipped else run)(parsed)
