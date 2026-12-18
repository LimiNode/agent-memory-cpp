"""Encode only the union of frozen IDs. No reranking or corpus fitting."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from r4_match_codec_fit import SHAPES
from r4_matched_k1 import frozen, native
from r4_matched_sweep import controls
from r4_screen_build import matrix
from r4_screen_inputs import require, sha
from r4_screen_layers import dump, rslm1

WINDOWS = {
    "de": "281758529780bb6516abfade7ae4d98e6714c33385a30c102ce70ee2f46d0b81",
    "cran": "006d5318db212ad4a1b781a478e5d64e3abcda928884aa18891258a6e7348e14",
    "arg": "0544a325ab560fa523dd6ecd8dddd810faff5700f8e8625087aa9502fc906f84",
}


def windows(root, name):
    with np.load(root / (name+".npz")) as z:
        arrays = dict(z)
    extent = hashlib.sha256()
    for key in sorted(arrays):
        extent.update(key.encode("ascii")+b"\0"+arrays[key].tobytes())
    require(extent.hexdigest() == WINDOWS[name], "different candidates")
    ids = np.unique(np.vstack([v for k, v in arrays.items() if k.endswith("_ids")]))
    return ids, arrays


def shared(args, name):
    from types import SimpleNamespace
    dst = args.out / name
    dst.mkdir()
    ids, _ = windows(args.windows, name)
    dump(dst / "ids", ids)
    if name == "de":
        docs, queries = controls(args.raw)[:2]
        portions = []
        for lo in range(0, len(ids), 49152):
            batch = docs[ids[lo:lo+49152]]
            opts = SimpleNamespace(work=dst, root=args.raw, binary=args.binary)
            native(opts, "chunk"+str(lo), batch, queries)
            rows = dst / f"chunk{lo}" / "rows"
            portions.append(np.fromfile(rows, "u1", len(batch)*64, offset=len(batch)*96).reshape(-1, 64))
        side = np.vstack(portions)
    else:
        docs = matrix(args.source, name)
        native_dir = args.previous / f"native-{name}-3"
        side = np.fromfile(native_dir / "side64.bin", "u1").reshape(-1, 64)[ids]
    dump(dst / "pq", side)
    thresholds = np.fromfile(frozen(args.raw, "thresholds"), "<f4").reshape(384, 3)
    table = np.fromfile(frozen(args.raw, "base"), "<f4").reshape(384, 4)
    for k in SHAPES:
        if name == "de":
            x = archive(args, ids, k)
        else:
            layer = args.previous / "layers-1"
            part = layer / name / k
            record = json.loads((layer / "layers.json").read_bytes())[name]
            require(sha(part) == record["outputs"][k], "layer drift")
            x = np.fromfile(part, "u1").reshape(-1, record["costs"][k]["row"])[ids]
        dump(dst / k, x)
    rows = []
    for lo in range(0, len(ids), 8192):
        data = docs[ids[lo:lo+8192]]
        levels = (data[:, :, None] > thresholds).sum(2, dtype="u1")
        base = table[np.arange(384), levels]
        if name == "de":
            rows.append(rslm1(data, base))
        else:
            p = args.previous / "layers-1" / name / "rslm1"
            rows.append(np.fromfile(p, "u1").reshape(-1, 52)[ids[lo:lo+8192]])
    dump(dst / "rslm1", np.vstack(rows))


# Full-DE archive. These are row arrays, not query-duplicated serving payloads.
ARCHIVE = {
    "lsq32": ("flat-finalist-materialization-v2", "lsq32",
             "023cdf365b15dd06cb5668d0a96eeb1b199e85b407aecf90967126151eb88e4f",
             "bfcdce2dbef79f9c538f73d97485c7d4bd4a15866c43d276d4146aebd17b01a5"),
    "lsq48": ("flat-finalist-materialization-v2", "lsq48",
             "3ce97f4b81ceef132245eb07d38e9baf56e3a5ef7b82fa60fbe53ea4e0c75a37",
             "2ab2061b12b0135b0ce99c084825d260a308a0a85eabded3baa814fe8c9d8295"),
    "plsq4": ("flat-plsq8x4-materialization-v2", "plsq8x4",
             "e832b5c3cdda9396452419fd28718395e22f1c5f0be2f548d64f6c181cfb0be4",
             "1eba2094edcd07c826c6bf24266f102bb015fc02103365e2f9140da0916051c1"),
    "plsq6": ("flat-plsq-materialization-v2", "plsq8x6",
             "2555f895fd016b9fe74f9fa3d0eaa793d5b5d5fa4ab683634c01745468d65c49",
             "7f31f72800350d10c96bb13baeb35bcae56fc545246e6f22f100d40591f26c5b"),
}


def archive(args, ids, key):
    directory, name, codes, norms = ARCHIVE[key]
    base = args.raw / "legacy" / directory
    a = base / (name+".codes.u8")
    b = base / (name+".norms.f32")
    require(sha(a) == codes and sha(b) == norms, "historical layer drift")
    return np.column_stack((np.fromfile(a, "u1").reshape(1000000, -1)[ids],
                            np.fromfile(b, "u1").reshape(1000000, 4)[ids]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("raw", "source", "previous", "windows", "binary", "out"):
        parser.add_argument(key, type=Path)
    options = parser.parse_args()
    options.out.mkdir()
    with threadpool_limits(4):
        for corpus in WINDOWS:
            shared(options, corpus)
            folder = options.out / corpus
            report = dict(windows=WINDOWS[corpus], script=sha(Path(__file__)),
                          files={p.name: sha(p) for p in folder.iterdir() if p.is_file()})
            with (folder / "archived.json").open("x", encoding="utf-8") as file:
                json.dump(report, file, indent=2)
            print(corpus, report, flush=True)
