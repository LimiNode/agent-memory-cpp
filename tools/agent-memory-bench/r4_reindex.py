"""What can be reindexed *without* the FP32 documents? Document-only builder."""
import argparse
import hashlib
import json
from pathlib import Path
import time

import numpy as np
from threadpoolctl import threadpool_limits

from r4_anchor_sensitivity import ari
from r4_match_codes import WINDOWS
from r4_match_quality import distribution, unpack, verify
from r4_screen_build import DOCS, SEEDS, matrix
from r4_screen_inputs import read_collection, require, sha
from r4_screen_layers import INPUTS, dump
from r4_screen_routes import train_ivf
from r4_screen_verify_codecs import float_column, normalized, pq_vectors

# Standalone bytes per document; the last three share the THQ4 layer.
SIZES = dict(fp=1536, fp16=768, int8=388, centroid=96, pq=160, lsq32=132)


def prepare(args, name):
    """Snapshot experimental layers once, before the document-only rebuild."""
    dest = args.out / name
    dest.mkdir()
    x = matrix(args.source, name)
    dump(dest / "fp", x)
    dump(dest / "fp16", x.astype("<f2"))
    scale = np.max(abs(x), axis=1)/np.float32(127)
    require(np.all(scale > 0), "invalid vector")
    quant = np.rint(x / scale[:, None]).astype("i1")
    norm = np.linalg.norm(quant.astype("f8"), axis=1).astype("<f4")
    dump(dest / "int8", np.column_stack((quant.view("u1"), norm.view("u1").reshape(-1, 4))))

    pinned = args.archived / name
    record = json.loads((pinned / "archived.json").read_bytes())
    verify(pinned, record["files"])
    require(record["windows"] == WINDOWS[name] and
            np.array_equal(np.fromfile(pinned / "ids", "<u4"), np.arange(len(x))), "not a census")
    for key in ("pq", "lsq32"):
        dump(dest / (key+".side"), np.fromfile(pinned / key, "u1"))
    root = args.previous / "layers-1"
    old = json.loads((root / "layers.json").read_bytes())
    verify(root, old["models"])
    verify(root / name, {"thq": old[name]["outputs"]["thq"]})
    for key in ("pq", "lsq32"):
        dump(dest / key, np.fromfile(root / key, "<f4"))
    verify(args.raw, {INPUTS[k][0]: INPUTS[k][1] for k in ("base", "thresholds")})
    dump(dest / "base", np.fromfile(args.raw / INPUTS["base"][0], "<f4"))
    codes = np.fromfile(root / name / "thq", "u1", len(x)*96).reshape(-1, 96)
    thresholds = np.fromfile(args.raw / INPUTS["thresholds"][0], "<f4").reshape(384, 3)
    require(np.array_equal(levels(codes), (x[:, :, None] > thresholds).sum(axis=2)), "row order")
    dump(dest / "centroid", codes)
    return {f.name: sha(f) for f in dest.iterdir()}


def levels(data):
    return ((data[:, :, None] >> np.arange(0, 8, 2, dtype="u1")) & 3).reshape(len(data), 384)


def decode(root, key, n, pins):
    inputs = [key] if key in ("fp", "fp16", "int8") else ["centroid", "base"]
    if key in ("pq", "lsq32"):
        inputs.extend((key, key+".side"))
    verify(root, {k: pins[k] for k in inputs})
    row_bytes = sum((root / k).stat().st_size for k in inputs
                    if k == "centroid" or k.endswith(".side") or len(inputs) == 1)
    require(row_bytes == n*SIZES[key], "code extent")
    models = sum((root / k).stat().st_size for k in inputs)-row_bytes
    start = time.perf_counter()
    if key == "fp":
        x = np.fromfile(root / key, "<f4").reshape(n, 384)
    elif key == "fp16":
        x = normalized(np.fromfile(root / key, "<f2").reshape(n, 384).astype("f8"))
    elif key == "int8":
        data = np.fromfile(root / key, "u1").reshape(n, 388)
        x = normalized(data[:, :384].view("i1").astype("f8"), float_column(data[:, 384:]))
    else:
        codes = np.fromfile(root / "centroid", "u1").reshape(n, 96)
        base = np.fromfile(root / "base", "<f4").reshape(384, 4)[np.arange(384), levels(codes)]
        if key == "centroid":
            x = normalized(base.astype("f8"))
        elif key == "pq":
            side = np.fromfile(root / "pq.side", "u1").reshape(n, 64)
            rows, norm, _ = pq_vectors(base, side, root)
            x = normalized(rows, norm)
        else:
            x = unpack(slice(None), base, root / "lsq32.side", key, np.fromfile(root / key, "<f4"))
    x = x.astype("<f4", copy=False)
    require(x.shape == (n, 384) and np.isfinite(x).all(), "decode")
    return x, dict(rows=row_bytes, models=models, decode_s=time.perf_counter()-start)


def build(root, key, name, pins):
    n = DOCS[name][0]
    x, report = decode(root, key, n, pins)
    begin = time.perf_counter()
    centres, cells = train_ivf(x, SEEDS[0], 256)
    # Stable ordinals; changing the directory does not rewrite a code.
    order = np.argsort(cells, kind="stable").astype("<u4")
    ends = np.cumsum(np.bincount(cells, minlength=256), dtype="<u4")
    report.update(build_s=time.perf_counter()-begin, index=centres.nbytes+order.nbytes+ends.nbytes,
                  assignments=hashlib.sha256(cells.tobytes()).hexdigest())
    require(np.array_equal(np.sort(order), np.arange(n)) and ends[-1] == n, "incomplete coverage")
    return (centres, order, ends), report


def persist(folder, key, arrays):
    path = folder / (key+".npz")
    with path.open("xb") as file:
        np.savez(file, centres=arrays[0], order=arrays[1], ends=arrays[2])
    return sha(path)


def replay(folder, key, report, q, truth, skipped):
    path = folder / (key+".npz")
    require(sha(path) == report["layout"], "layout drift")
    with np.load(path) as arrays:
        centres, order, ends = arrays["centres"], arrays["order"], arrays["ends"]
    groups = np.split(order, ends[:-1])
    cells = np.empty(len(order), "<u4")
    for pos, group in enumerate(groups):
        cells[group] = pos
    require(hashlib.sha256(cells.tobytes()).hexdigest() == report["assignments"], "address drift")
    top = np.argsort(-(q @ centres.T), axis=1, kind="stable")[:, :16]
    survived, visits, sets = [], [], []
    for row, oracle, banned in zip(top, truth, skipped, strict=True):
        candidates = np.concatenate([groups[i] for i in row])
        visits.append(len(candidates))
        eligible = set(candidates) - banned
        sets.append(eligible)
        survived.append(len(set(oracle) & eligible)/10)
    report.update(visits=distribution(np.array(visits)), loss=distribution(1-np.array(survived)))
    return cells, sets


def evaluate(root, source, name, results):
    x = matrix(source, name)
    q = matrix(source, name, True)
    ignored = read_collection(source, name)[-1]
    exact = q.astype("f8") @ x.astype("f8").T
    for row, skip in zip(exact, ignored, strict=True):
        row[list(skip)] = -np.inf
    truth = np.argsort(-exact, axis=1, kind="stable")[:, :10]
    labels, sets = replay(root, "fp", results["fp"], q, truth, ignored)
    for key in SIZES:
        if key == "fp":
            continue
        alternate, supplied = replay(root, key, results[key], q, truth, ignored)
        jaccard = np.array([len(a & b)/len(a | b) for a, b in zip(sets, supplied, strict=True)])
        results[key].update(ari=ari(labels, alternate), equal=int((labels == alternate).sum()),
                            candidate_jaccard=distribution(jaccard))


def main(args):
    record = dict(seed=SEEDS[0], k=256, probes=16, runner=sha(Path(__file__)))
    if args.phase == "prepare":
        args.out.mkdir()
        record["pins"] = {name: prepare(args, name) for name in DOCS}
    else:
        prior = "prepare" if args.phase == "build" else "build"
        previous = args.out / (prior+".json")
        old = json.loads(previous.read_bytes())
        require(old["runner"] == record["runner"], "runner drift")
        record["previous"] = sha(previous)
        for name in DOCS:
            root = args.out / name
            if args.phase == "build":
                record[name] = {}
                for key in SIZES:
                    arrays, values = build(root, key, name, old["pins"][name])
                    values["layout"] = persist(root, key, arrays)
                    record[name][key] = values
                verify(root, old["pins"][name])
            else:
                record[name] = old[name]
                evaluate(root, args.source, name, record[name])
            print(name, args.phase, flush=True)
    with (args.out / (args.phase+".json")).open("x", encoding="utf-8") as file:
        json.dump(record, file, indent=2, allow_nan=False)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("out", type=Path)
    sub = cli.add_subparsers(dest="phase", required=True)
    prepare_cli = sub.add_parser("prepare")
    for field in ("raw", "source", "previous", "archived"):
        prepare_cli.add_argument(field, type=Path)
    sub.add_parser("build")
    sub.add_parser("evaluate").add_argument("source", type=Path)
    with threadpool_limits(4):
        main(cli.parse_args())
