"""Verify the frozen transfer holdout before evaluating any of the routes."""
import argparse
import json
from pathlib import Path
import sys
import unicodedata

import numpy as np

from prepare_nf import collection, encode, require, sha


def normalize(text):
    return " ".join(unicodedata.normalize("NFKC", text).casefold().split())


def test_b(args):
    source = sha(args.test_b)
    dev = sha(args.dev)
    require(source == "450757a2af9b9e0d810f7ce1871d7570efb1d2d9ef14a8384a58ea4109b876c6"
            and dev == "6b66ec2cfb4af383e6fe18a08899bfa3a0deeb5e6010758743fa93ab598321c9",
            "wrong MIRACL revision")
    seen, old_ids = set(), set()
    def topics(path):
        for line in path.read_text(encoding="utf-8").splitlines():
            identifier, text = line.split("\t")
            require(identifier and identifier not in old_ids and normalize(text), "bad topic")
            old_ids.add(identifier)
            yield text

    seen.update(map(normalize, topics(args.dev)))
    texts = []
    for text in topics(args.test_b):
        if normalize(text) not in seen:
            texts.append(text)
            seen.add(normalize(text))
    require(len(texts) == 709, "wrong distinct count")
    target = args.out.parent
    encode(args.model, target, dict(topics=source, dev=dev), [("queries", "query: ", texts)])
    return texts, target / "queries.f32"


def check(args):
    sys.path.insert(0, str(args.bench))
    from r4_screen_inputs import read_collection

    _, nf, _ = collection(args.nf)
    held = args.vectors / "queries.f32"
    require(sha(held) == "7b85f791619e06b11e864d8188d2a6cbc44de1033e82e73cf99f7592c56dae06", "queries")
    texts, path = test_b(args) if args.test_b else (nf, held)
    unique = set(map(normalize, texts))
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

    if args.test_b:
        compare("nf",held,len(nf),nf)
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
    for name in ("test-b", "dev", "model"):
        parser.add_argument("--"+name, type=Path)
    args = parser.parse_args()
    require(bool(args.test_b) == bool(args.dev) == bool(args.model),
            "provide all MIRACL options together")
    result = check(args)
    with args.out.open("x", encoding="utf-8") as out:
        print(json.dumps(result, indent=2, allow_nan=False), file=out)
    print(result)
