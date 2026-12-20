"""Direct Windows page reads of the actual DE shortlist rows, not an MDBX simulation."""
import argparse
import importlib.util
import json
from pathlib import Path

import numpy as np

from r4_matched_de import digest, require, sha, verified


def layouts(root, out):
    """Reuse the actual column bytes, including the cosine-only TQ1 norm."""
    pool = root / "pool"
    report = json.loads((root / "matched.json").read_bytes())
    for name, value in report["layers"].items():
        verified(pool / name, value)
    tq = verified(root / "side64.bin", report["raw"]["side64.bin"])
    selection = verified(root / "selection.txt", report["raw"]["selection.txt"])
    ids = np.loadtxt(selection, dtype="<f8")[:, 3:].astype("<u4")
    require(ids.shape == (152, 128) and digest(ids) ==
            "cbb5e9e0314b66a001783d4978491407f015a695ed3d69e833c5eacc785d7609", "wrong pool")
    ranks = np.fromfile(pool / "ranks", "<u4").reshape(ids.shape)
    unique = np.unique(ids)
    require(np.array_equal(ids, unique[ranks]) and len(unique) == 18362, "address map")
    files = {k: pool / k for k in ("docs", "thq", "codes", "lsq32", "lsq48", "plsq4", "plsq6", "rslm1")}
    files["pq"] = tq

    def raw(path):
        return np.fromfile(path, "u1").reshape(len(unique), -1)

    for name, parts in (("tq", ("tq_norm",)), ("ip8", ("scale",)), ("int8", ("norm",)),
                        ("historical392", ("scale", "inverse"))):
        prefix = raw(tq)[:, :52] if name == "tq" else raw(pool / "codes")
        files[name] = out / name
        with files[name].open("xb") as f:
            np.column_stack([prefix] + [raw(pool / part) for part in parts]).tofile(f)
    return files, ranks, ids


def run(root, out, pages):
    out.mkdir(parents=True, exist_ok=False)
    files, ranks, ids = layouts(root, out)
    report = {"scope": "dense sorted union, 18362 rows per file, 152 queries, 128 rows each",
              "scoring": sha(root / "matched.json"), "source": sha(Path(__file__)),
              "reads": sha(Path(pages.__file__)), "page_bytes": pages.PAGE, "layers": {}}
    for name, path in files.items():
        data = np.fromfile(path, "u1").reshape(18362, -1)
        width = data.shape[1]
        samples = []
        requests = [(i, pages.spans(row, width)) for i, row in enumerate(ranks)]
        for i, chunks, timing in pages.issue(path, requests):
            require(pages.gather(chunks, ranks[i], width) == data[ranks[i]].tobytes(),
                    "wrong direct read: " + name)
            samples.append([len(chunks), sum(map(len, chunks.values())), *timing,
                            len(pages.spans(ids[i], width))])
        require(len(samples) == 152, "incomplete read control")
        report["layers"][name] = {
            "sha": sha(path), "width": width, "samples": samples,
            "columns": ["distinct_pages", "bytes_returned", "wall_ms", "cpu_ms", "projected_1M_pages"]}
        print(name, width, np.mean(samples, axis=0), flush=True)
    with (out / "reads.json").open("x") as f:
        json.dump(report, f, allow_nan=False, indent=2)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("matched", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    source = Path(__file__).with_name("measure-neuroute-pages.py")
    spec = importlib.util.spec_from_file_location("pages", source)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    run(args.matched, args.out, module)
