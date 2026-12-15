"""Pair transferred and refitted residual books on the same frozen shortlist IDs."""
import argparse
import hashlib
import json
from pathlib import Path
import time

import faiss
import numpy as np
from threadpoolctl import threadpool_limits

from r4_match_codes import WINDOWS, windows
from r4_match_codec_fit import SHAPES, SEED
from r4_match_quality import flat_books
from r4_matched_k1 import frozen
from r4_matched_sweep import controls
from r4_reconstruct_heads import CORPUS
from r4_screen_build import DOCS, matrix
from r4_screen_inputs import require, sha
from r4_screen_layers import lsq
from r4_screen_verify_codecs import float_column, tq_inverse


def pq(values, base, signs, rotation, books):
    symbols = (np.unpackbits(signs[:, :48], axis=1, bitorder="little")*2.-1.)*0.7978846
    scale = float_column(signs[:, 48:52])
    recon = base + (symbols @ rotation)*scale[:, None]
    residual = values - recon
    codes = np.zeros((len(values), 8), "u1")
    for i, sub in enumerate(np.split(residual, 8, axis=1)):
        table = books[i].astype("f8")
        distance = np.sum(table**2, axis=1) - 2*sub @ table.T
        code = distance.argmin(axis=1)
        direct = ((sub[:64, None]-table)**2).sum(axis=2)
        require(np.array_equal(code[:64], direct.argmin(axis=1)), "PQ order")
        codes[:, i] = code
        recon[:, i*48:i*48+48] += table[code]
    norms = np.linalg.norm(recon, axis=1).astype("<f4")
    require(np.isfinite(norms).all() and (norms > 0).all(), "zero norm")
    return np.column_stack((signs[:, :52], codes, norms[:, None].view("u1")))


def chunk(folder, identity, lo, width, n, encode):
    """Reuse only an entire, verified block. A partial write is never a row."""
    path = folder / f"{identity}-{lo}.bin"
    record = path.with_suffix(".json")
    if record.exists():
        info = json.loads(record.read_bytes())
        require(info["recipe"] == identity and info["first"] == lo and path.stat().st_size == n*width and
                info["bytes"] == n*width and info["sha"] == sha(path), "invalid resume block")
    else:
        require(not path.exists(), "incomplete block: retain for inspection and use a fresh directory")
        begin = time.perf_counter()
        values = encode()
        require(values.dtype == np.uint8 and values.shape == (n, width), "encoding width")
        with path.open("xb") as file:
            values.tofile(file)
        info = dict(recipe=identity, first=lo, seconds=time.perf_counter()-begin,
                    bytes=n*width, sha=sha(path))
        with record.open("x", encoding="utf-8") as file:
            json.dump(info, file)
    return path, info


def run(args, name):
    ids, _ = windows(args.windows, name)
    folder, source = args.models / name, args.archived / name
    docs = controls(args.raw)[0] if name == "de" else matrix(args.source, name)
    original = json.loads((source / "archived.json").read_bytes())
    require(original["windows"] == WINDOWS[name]
            and np.array_equal(np.fromfile(source / "ids", "<u4"), ids), "source drift")
    train_ids = []
    if args.transfer:
        require(name == "de", "historical materialization control only")
        manifest = json.loads((args.models / "layers.json").read_bytes())["models"]
    else:
        trained = json.loads((folder / "training.json").read_bytes())
        require(trained["corpus"] == (CORPUS if name == "de" else DOCS[name][1])
                and trained["seed"] == SEED, "calibration identity")
        train_ids = np.random.default_rng(SEED).permutation(len(docs))[:min(4096, len(docs)*4//5)]
        require(sha(folder / "training.ids") == trained["train_ids"]
                and np.array_equal(np.fromfile(folder / "training.ids", "<u4"), train_ids), "training split")
    require(sha(source / "pq") == original["files"]["pq"], "wrong sign stream")
    signs = np.fromfile(source / "pq", "u1").reshape(len(ids), 64)
    thresholds = np.fromfile(frozen(args.raw, "thresholds"), "<f4").reshape(384, 3)
    table = np.fromfile(frozen(args.raw, "base"), "<f4").reshape(384, 4)
    rotation = tq_inverse(np.eye(384))
    out = args.out / name
    out.mkdir(exist_ok=args.resume)
    require(not (out / "recoded.json").exists(), "already complete")
    cache = out / "blocks"
    cache.mkdir(exist_ok=args.resume)
    report = dict(windows=WINDOWS[name], script=sha(Path(__file__)), rows=len(ids),
                  training_hits=None if args.transfer else int(np.isin(ids, train_ids).sum()),
                  transfer=args.transfer, models={})
    for key in ["pq", *SHAPES]:
        shape = (8, 256, 48) if key == "pq" else (*SHAPES[key], 256, -1)
        if args.transfer:
            require(sha(args.models / key) == manifest[key], "changed baseline")
            books = flat_books(args.raw, name, key, args.models, ids, source).reshape(shape)
        else:
            path = folder / (key+".f32")
            require(sha(path) == trained["books"][key]["sha"], "wrong books")
            books = np.fromfile(path, "<f4").reshape(shape)
        model = hashlib.sha256(books.tobytes()).hexdigest()
        target = out / key
        block = 1024 if name == "de" and key != "pq" else 8192
        recipe = [report["script"], sha(Path(__file__).with_name("r4_screen_layers.py")),
                  name, key, report["windows"], original["files"]["pq"], model, block,
                  faiss.__version__, faiss.omp_get_max_threads(), SEED]
        identity = hashlib.sha256(json.dumps(recipe).encode()).hexdigest()
        width = 64 if key == "pq" else int(np.prod(SHAPES[key]))+4
        parts, elapsed = [], 0.
        for lo in range(0, len(ids), block):
            def encode():
                v = docs[ids[lo:lo+block]]
                levels = (v[:, :, None] > thresholds).sum(2, dtype="u1")
                base = table[np.arange(384), levels]
                if key == "pq":
                    return pq(v, base, signs[lo:lo+len(v)], rotation, books)
                return lsq(v, base, books)

            n = min(len(ids)-lo, block)
            path, info = chunk(cache, identity, lo, width, n, encode)
            parts.append((path, info))
            elapsed += info["seconds"]
            if lo % 32768 == 0:
                print(name, key, lo+n, flush=True)
        expected = hashlib.sha256()
        for path, info in parts:
            expected.update(path.read_bytes())
        if not target.exists():
            with target.open("xb") as file:
                for path, info in parts:
                    file.write(path.read_bytes())
        require(target.stat().st_size == (source / key).stat().st_size == len(ids)*width
                and sha(target) == expected.hexdigest(), "row shape or digest drift")
        report["models"][key] = dict(seconds=elapsed, block=block, sha=sha(target),
                                     books=model, recipe=identity)
        print(name, key, elapsed, flush=True)
    with (out / "recoded.json").open("x", encoding="utf-8") as file:
        json.dump(report, file, indent=2)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for item in ("raw", "source", "windows", "archived", "models", "out"):
        cli.add_argument(item, type=Path)
    cli.add_argument("corpus", choices=WINDOWS)
    cli.add_argument("--transfer", action="store_true")
    cli.add_argument("--resume", action="store_true", help="reuse verified blocks in an unfinished run")
    options = cli.parse_args()
    options.out.mkdir(exist_ok=True)
    with threadpool_limits(4):
        faiss.omp_set_num_threads(4)
        run(options, options.corpus)
