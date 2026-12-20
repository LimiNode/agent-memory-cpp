"""Destructive cases in memory only. Use with the matched-DE raw artifacts."""
import argparse
from io import BytesIO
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
