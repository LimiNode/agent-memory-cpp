"""Verify the frozen transfer holdout before evaluating any of the routes."""
import argparse
import json
from pathlib import Path
import sys
import unicodedata

import numpy as np

from prepare_nf import collection, require, sha


def normalize(text):
    return " ".join(unicodedata.normalize("NFKC", text).casefold().split())


def check(args):
    sys.path.insert(0, str(args.bench))
    from r4_screen_inputs import read_collection

    _, texts, _ = collection(args.nf)
    unique = set(map(normalize, texts))
    path = args.vectors / "queries.f32"
    require(sha(path) == "7b85f791619e06b11e864d8188d2a6cbc44de1033e82e73cf99f7592c56dae06", "queries")
    new = np.fromfile(path, "<f4").reshape(len(texts), 384)
    require(len(unique) == len(texts) == len(set(map(bytes, new))), "duplicate test queries")
    report = dict(queries=sha(path), source=sha(Path(__file__)), previous={})

    def compare(key, path, count, previous=None):
        data = np.fromfile(path, "<f4").reshape(count, 384)
        common = set(map(bytes, new)).intersection(map(bytes, data))
        same = None if previous is None else len(unique.intersection(map(normalize, previous)))
        nearest = (new / np.linalg.norm(new, axis=1, keepdims=True)) @ (
            data / np.linalg.norm(data, axis=1, keepdims=True)).T
        require(not common and not same and np.isfinite(nearest).all(), "duplicate in " + key)
        report["previous"][key] = dict(rows=count, sha256=sha(path), identical_vectors=len(common),
                                       identical_texts=same, max_cosine=float(nearest.max()))

    for key in ("arg", "cran"):
        previous = read_collection(args.source, key)[1]
        compare(key, args.source / (key+"-query.f32"), len(previous), [q[1] for q in previous])
    de = args.de / "prepared/evaluation-queries.tsv"
    rows = [line.split("\t", 1)[1] for line in de.read_text(encoding="utf-8").splitlines()]
    require(len(rows) == 305, "DE query count")
    compare("de", args.de / "e5/evaluation-query-vectors.f32", len(rows), rows)
    compare("ru", args.ru / "evaluation-query-vectors.f32", 1252)
    compare("extra", args.extra / "query-vectors.f32", 7988)
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("bench", "nf", "vectors", "source", "de", "ru", "extra", "out"):
        parser.add_argument("--"+name, type=Path, required=True)
    args = parser.parse_args()
    result = check(args)
    with args.out.open("x", encoding="utf-8") as out:
        print(json.dumps(result, indent=2, allow_nan=False), file=out)
    print(result)
