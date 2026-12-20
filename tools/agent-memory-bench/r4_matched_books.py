"""Separate changes to the LSQ encoder from changes to the learned additive tables."""
import argparse
import json
from pathlib import Path

import faiss
import numpy as np
from threadpoolctl import threadpool_limits

from r4_matched_de import digest, distribution, grades, hits, pinned, quality, verified
from r4_matched_oracle import decode_base, float_column, rows
from r4_screen_layers import INPUTS, lsq, require, sha


# SHA256 of the extracted f32 tables, not of a whole source container.
MODELS = {
    "lsq32": ("d814f8b82794f4e467e8825801daa198529773b8992433ddc829248dff515cc5",
              "21b0e8dd4c68908ba2455bb904f92f6e27438a082d19ad6ca7cde3f253c092e5"),
    "lsq48": ("fb30af3ded4beb1c5f493ec3b9b01705f70c639cca87e4394475cdaea040f2eb",
              "d6b6385625922aa994449e76c754b21421fe8091dec18954e2fa19ecd5063a0d"),
}


def order(codes, books, base, query, ids, slots):
    """Decode and dot outside the timed native loop."""
    matrix = base.astype(np.float64)
    for i, stage in enumerate(books):
        matrix += stage[codes[:, i]]
    length = float_column(codes, len(books))
    require(np.all(length > 0) and np.isfinite(length).all(), "bad LSQ norms")
    scores = np.einsum("qrd,qd->qr", matrix[slots], query) / length[slots]
    require(np.isfinite(scores).all(), "invalid LSQ scores")
    return np.take_along_axis(ids, np.lexsort((ids, -scores), axis=1)[:, :10], axis=1)


def measure(args):
    pool = args.matched / "pool"
    manifest = json.loads((args.matched / "matched.json").read_bytes())
    for item in ("docs", "thq", "ranks", "queries", "lsq32", "lsq48"):
        verified(pool / item, manifest["layers"][item])
    selection = verified(args.matched / "selection.txt", manifest["raw"]["selection.txt"])
    ids = np.loadtxt(selection)[:, 3:].astype("<u4")
    require(digest(ids) == "cbb5e9e0314b66a001783d4978491407f015a695ed3d69e833c5eacc785d7609",
            "different Top128")
    slots = rows(pool / "ranks", 128, "<u4")
    require(np.array_equal(ids, np.unique(ids)[slots]), "wrong address mapping")
    vectors = rows(pool / "docs", 384, "<f4")
    queries = rows(pool / "queries", 384, "<f4").astype(np.float64)
    tables, checksum = INPUTS["base"]
    base = decode_base(rows(pool / "thq", 96), rows(verified(args.artifacts / tables, checksum), 4, "<f4"))
    replay = pinned(args.candidates)
    labels = grades(args.artifacts / "legacy-tmp/native-ann-confirmation-v1/de-1m", replay["held"])
    report = {"scope": "fixed DE 18362-row union; decoded ranking, not native timing",
              "runner": sha(Path(__file__)), "faiss": faiss.__version__, "arms": {}}
    outputs = {}
    for key, (first, second) in MODELS.items():
        books = [np.fromfile(verified(path / key, bound), "<f4").reshape(-1, 256, 384)
                 for path, bound in ((args.matched, first), (args.layers, second))]
        overlaps = len(set(map(bytes, books[0].reshape(-1, 384))).intersection(
            map(bytes, books[1].reshape(-1, 384))))
        original = rows(pool / key, len(books[0]) + 4)
        kept = order(original, books[0], base, queries, ids, slots)
        with np.load(verified(args.matched / "per-query.npz", manifest["raw"]["per-query.npz"])) as raw:
            require(np.array_equal(kept, raw[key][:, 3:13]), "failed to recover archived ranking")
        report[key] = {"shared_words": overlaps, "component_changes": int(np.sum(books[0] != books[1]))}
        for name, book in zip(("archival", "screen"), books, strict=True):
            encoded = lsq(vectors, base, book[None, ...])
            chosen = order(encoded, book, base, queries, ids, slots)
            score = quality(chosen, labels)
            tag = key + "-" + name
            outputs[tag] = chosen
            report["arms"][tag] = {
                "code_bytes_sha": digest(encoded), "book": digest(book),
                "equal_codes": int(np.all(original[:, :-4] == encoded[:, :-4], axis=1).sum()),
                "equal_rows": int(np.all(original == encoded, axis=1).sum()),
                "hits": int(hits(replay["teachers"], chosen).sum()),
                "quality": score.mean(axis=0).tolist(),
                "changed_lists": int(np.sum(np.any(kept != chosen, axis=1))),
                "ndcg_vs_archival": distribution(score[:, 0] - quality(kept, labels)[:, 0])}
            print(tag, report["arms"][tag], flush=True)
    return report, outputs


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("artifacts", "matched", "candidates", "layers", "out"):
        parser.add_argument("--"+name, type=Path, required=True)
    parsed = parser.parse_args()
    parsed.out.mkdir(parents=True, exist_ok=False)
    with threadpool_limits(1):
        summary, ranks = measure(parsed)
    np.savez(parsed.out / "ranks.npz", **ranks)
    summary["output"] = sha(parsed.out / "ranks.npz")
    with (parsed.out / "comparison.json").open("x") as f:
        json.dump(summary, f, allow_nan=False, indent=2)
