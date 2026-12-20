"""Destructive cases in memory only. Use with the matched-DE raw artifacts."""
import argparse
from io import BytesIO
import json
from pathlib import Path

import numpy as np

from r4_matched_de import decode, pinned, require, verified
from r4_matched_fusion import merge
from r4_matched_oracle import decode_base, float_column, rows
from r4_screen_layers import INPUTS


def check_books(output, artifacts, alternative):
    """Reconstruct without relying on the persisted denominator or score."""
    from r4_matched_books import MODELS

    pool = output / "pool"
    path, pin = INPUTS["base"]
    centers = rows(verified(artifacts / path, pin), 4, "<f4")
    base = decode_base(rows(pool / "thq", 96), centers)
    require(len(base) == 18362, "incomplete DE union")
    for key, splits, stages in (("lsq32", 1, 32), ("lsq48", 1, 48),
                                ("plsq4", 8, 4), ("plsq6", 8, 6)):
        side = rows(pool / key, splits * stages + 4)
        length = float_column(side, splits * stages)
        require(len(side) == len(base) and np.all(length > 0), "invalid norm column")
        for i, folder in enumerate((output, alternative)):
            path = folder / key
            if key in MODELS:
                verified(path, MODELS[key][i])
            else:
                require(path.read_bytes() == (output / key).read_bytes(), "PLSQ table drift")
            books = np.fromfile(path, "<f4").reshape(splits, stages, 256, 384 // splits)
            decoded = base.astype(np.float64).reshape(len(base), splits, -1)
            for group in range(splits):
                for stage in range(stages):
                    code = side[:, group * stages + stage]
                    decoded[:, group] += books[group, stage, code]
            norm = np.linalg.norm(decoded.reshape(len(base), 384), axis=1)
            error = np.abs(norm - length)
            require(np.isfinite(error).all(), "nonfinite norm error")
            count = int((error > 1e-6).sum())
            expected = {"lsq32": 18361, "lsq48": 18362}.get(key, 0) if i else 0
            require(count == expected, "unexpected model/row agreement: " + key)
            print(key, "screen" if i else "flat", count, "max norm error", error.max())


def reject(call, text):
    try:
        call()
    except ValueError as exc:
        require(text in str(exc), "unexpected failure")
        return
    raise AssertionError(text)


def history(output, artifacts, candidates):
    """Rescore archived rankings only. Predecoded rerank is not packed timing."""
    from r4_matched_de import grades, hits, quality

    legacy = artifacts / "legacy"
    folder = legacy / "fidelity-heavy-batch-v1/native-matched-finalist-serving-v2"
    source = verified(folder / "native-matched-finalist-serving.result.json",
                      "342580568a9c36e55907b49194820d98ac658608b830222005accd7959044fe5")
    labels = grades(artifacts / "legacy-tmp/native-ann-confirmation-v1/de-1m", candidates["held"])
    ids = np.loadtxt(output / "selection.txt")[:, 3:].astype("<u4")
    with np.load(output / "per-query.npz") as current:
        fp = current["fp"][:, 3:13]
        ref = quality(fp, labels)
        for arm in json.loads(source.read_bytes())["arms"]:
            key = arm["codec"]
            path = verified(folder / (key + ".native.jsonl"), arm["native_jsonl_sha256"])
            records = [json.loads(line) for line in path.read_text().splitlines()]
            require([r["query"] for r in records] == list(range(152)) and
                    np.array_equal(ids, [r["thq4_top128_ids"] for r in records]), "archive pool drift")
            top = np.asarray([r["top10_ids"] for r in records])
            require(top.shape == (152, 10) and all(len(set(a)) == 10 and set(a) <= set(b)
                    for a, b in zip(top, ids, strict=True)), "invalid archive winners")
            scores = quality(top, labels)
            tag = {"turboquant1": "tq", "rslm1": "rslm1cos"}.get(key)
            if tag:
                require(np.array_equal(top, current[tag][:, 3:13]), "historical order: " + key)
            print(key, int(hits(candidates["teachers"], top).sum()), scores.mean(axis=0),
                  "large drops", int((scores[:, 0] - ref[:, 0] <= -0.10).sum()))

    # TQ closure used a binary64 interval LUT; #817 used the four-way
    # binary32 sum. Show the one ordering difference before aligning by ID.
    path = verified(legacy / "codec-serving-closure-output/tq1-pq8-64.native.jsonl",
                    "5a8aa8d4d1e497f4dea625c891a585df8153fdc6b575950a1c1b895d0aeaf591")
    data = [json.loads(line) for line in path.read_text().splitlines()]
    before = np.array([r["thq4_top128_ids"] for r in data])
    require(np.array_equal(np.sort(ids, axis=1), np.sort(before, axis=1)) and
            np.argwhere(ids != before).tolist() == [[105, 120], [105, 121]], "TQ closure drift")
    scores = np.asarray([r["tq1_pq8_scores"] for r in data])
    now = rows(output / "historical-pq.f64", 128, "<f8")
    ordered = np.take_along_axis(scores, np.argsort(before, axis=1), axis=1)
    require(np.array_equal(ordered, np.take_along_axis(now, np.argsort(ids, axis=1), axis=1)),
            "TQ archival score differs by ID")
    print("19,456 historical TQ1+PQ8 scores match by ID; order changed at query 105")


def run(candidates, output):
    arrays = pinned(candidates)
    for name, value in (("held", arrays["held"].reshape(-1, 1)),
                        ("teachers", arrays["teachers"].view("<u8")),
                        ("ids_8192", np.roll(arrays["ids_8192"], 1))):
        stream = BytesIO()
        np.savez(stream, **{**arrays, name: value})
        stream.seek(0)
        reject(lambda: pinned(stream), "wrong candidate stream")
    reject(lambda: verified(output / "lsq32",
                            "21b0e8dd4c68908ba2455bb904f92f6e27438a082d19ad6ca7cde3f253c092e5"),
           "source mismatch")
    ids = np.loadtxt(output / "selection.txt")[:, 3:].astype("<u4")
    kept = np.unique(ids)
    path = output / "matched.txt"
    decode(path, kept, ids)
    reject(lambda: decode(path, kept, np.roll(ids, 1, axis=1)), "reported winners differ")
    reject(lambda: merge("rrf", [[2, 2]], 10), "bad child")
    reject(lambda: merge("best", [[2]], 0), "bad node")
    for policy in ("best", "rrf"):
        require(merge(policy, [[2, 1], [1, 2]], 2) == [1, 2], "wrong exact tie")
    print("7 refusals, 2 ordinal ties and the original grid passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("candidates", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--books", nargs=2, type=Path, metavar=("ARTIFACTS", "SCREEN_LAYERS"))
    args = parser.parse_args()
    run(args.candidates, args.output)
    if args.books:
        check_books(args.output, *args.books)
        history(args.output, args.books[0], pinned(args.candidates))
