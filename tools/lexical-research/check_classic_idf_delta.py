"""Audit only the deliberate #790 IDF substitution; do not relax check_prepared_walks."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np

from check_prepared_walks import POLICIES, parse
from compare_selected_lexical import model, ranks, require, sha
from profile_selected_baseline import DIGEST

# Reference sorted-slot MinGW run (4f1f5f62), excluding only wall times.
REFERENCE = {
    "tech": "8dc6e70d64fb037daa7e7070a5dc83074e71d302cab9c635e7e75a4a12deee6c",
    "cran": "7d8b9b206ec65aec923a88f23d5a4a479f9bd7f0bd115c6d8379174368e8dbc8",
    "arg": "825be3dad3a132fc3a2e81e238f88910818b98739f292450565537a3fa1b9ede",
}


def fingerprint(path):
    def fields(line):
        return " ".join(x for i, x in enumerate(line.split()) if i not in (7, 10, 13, 16))
    data = "\n".join(map(fields, path.read_text().splitlines()))
    return hashlib.sha256(data.encode()).hexdigest()


def classic(words, n, df):
    """Independent query-order FP32 contributions indexed by tokenizer ordinal."""
    from scipy.sparse import csr_matrix

    bodies = [title + body for title, body in zip(words[:2*n:2], words[1:2*n:2], strict=True)]
    lengths = np.array(list(map(len, bodies)))
    ids = np.array([j for row in bodies for j in row], dtype=np.int32)
    rows = csr_matrix((np.ones(len(ids), dtype=np.int32), ids, np.cumsum([0, *lengths])),
                      shape=(n, len(df)))
    rows.sum_duplicates()
    require(np.array_equal(rows.getnnz(axis=0), df), "different df")
    tf = rows.data.astype(np.float32)
    length = lengths.astype(np.float32) / (np.float32(len(ids)) / np.float32(n))
    k1 = np.float32(1.2)
    norm = k1 * (np.float32(.25) + np.float32(.75) * length)
    idf = np.log1p((n - df + .5) / (df + .5)).astype(np.float32)
    gain = tf * (k1 + np.float32(1)) / (tf + np.repeat(norm, np.diff(rows.indptr)))
    rows.data = idf[rows.indices] * gain
    terms = rows.tocsc()
    for query in words[2*n:]:
        scores = np.zeros(n, dtype=np.float32)
        for token in query:
            start, end = terms.indptr[token:token+2]
            scores[terms.indices[start:end]] += terms.data[start:end]
        yield scores


def audit(baseline, previous, changed, name):
    """The input digest also fixes the exact suppression lists."""
    source = baseline / f"{name}.input"
    require(sha(source) == DIGEST[name], "input drift")
    lines = iter(source.read_text(encoding="utf-8").splitlines())
    n, q = int(next(lines)), int(next(lines))
    for _ in range(2*n):
        next(lines)
    hidden = []
    for _ in range(q):
        next(lines)
        hidden.append([int(next(lines))-1 for _ in range(int(next(lines)))])
    require(next(lines, None) is None, "trailing input")
    ref = previous / (name + ("-new.rows" if name == "tech" else "-all.rows"))
    update = changed / f"{name}.rows"
    pins = Path(__file__).resolve().parents[2] / "guides/experiments/selected-walker-profile.receipt.json"
    frozen = json.loads(pins.read_bytes())["walks"][name]
    words_path = baseline / f"{name}.words"
    require(sha(words_path) == frozen["tokens"] == sha(ref.with_suffix(".words")) ==
            sha(update.with_suffix(".words")), "token drift")
    require(fingerprint(ref) == REFERENCE[name], "reference drift")
    words = [list(map(int, row.split())) for row in words_path.read_text().splitlines()]
    require(len(words) == 2*n+q, "missing token row")
    query_tf, matrices, df = model(words, n, arms=POLICIES)
    prior = ranks(baseline / f"{name}.rows", n, q)
    old = parse(ref, words, n, df, prior)
    for i, scores in enumerate(classic(words, n, df)):
        scores[hidden[i]] = 0
        hits = np.flatnonzero(scores > 0)
        ids = hits[np.argsort(-scores[hits], kind="stable")[:100]]
        values = [float(format(float(v), ".9g")) for v in scores[ids]]
        prior[i][0] = ids.tolist(), values, len(hits), prior[i][0][3]
    # Keep parse's exact score and order checks, including old Plus/L/F.
    new = parse(update, words, n, df, prior)
    counts = dict(rows=len(new), scores=0, changed=0, max_abs=0.0, reordered=0, changed_set=0, top10=0)
    for k, matrix in enumerate(matrices):
        for start in range(0, q, 32):
            for i, fp64 in enumerate((query_tf[start:start+32] @ matrix).toarray(), start):
                ids, scores, count, ledger, work = new[i, k]
                before, values, npos, original, effort = old[i, k]
                require(count == npos and work == effort and
                        np.array_equal(ledger[:, 1:], original[:, 1:]), "work drift")
                fp64[hidden[i]] = 0
                keep = np.flatnonzero(fp64 > 0)
                expected = keep[np.argsort(-fp64[keep], kind="stable")[:10]]
                require(len(keep) == count and expected.tolist() == ids[:10], "FP64 rank drift")
                if k:
                    require((ids, scores) == (before, values), "other policy changed")
                    continue
                by_id = dict(zip(before, values, strict=True))
                counts["scores"] += len(ids)
                counts["reordered"] += ids != before
                counts["changed_set"] += set(ids) != set(before)
                counts["top10"] += ids[:10] != before[:10]
                if ids != before:
                    # The only drift is a split FP32 tie at ranks 21/22 (IDs here are zero-based).
                    require(name == "arg" and i == 898 and before[20:22] == [3186, 7606] and
                            ids == before[:20] + before[20:22][::-1] + before[22:] and
                            values[20] == values[21] and scores[20] > scores[21] and
                            fp64[7606] > fp64[3186], "unexpected rank drift")
                for item, score in zip(ids, scores, strict=True):
                    if item in by_id:
                        counts["changed"] += score != by_id[item]
                        counts["max_abs"] = max(counts["max_abs"], abs(score - by_id[item]))
    require(counts["reordered"] == int(name == "arg"), "missing split tie")
    return dict(counts, records=fingerprint(update), sha256=sha(update))


def controls(baseline, previous, changed):
    """Mutate the small technical replay without modifying the measured files."""
    from unittest.mock import patch

    def reject(method, target, payload, expected):
        read = getattr(Path, method)
        with patch.object(Path, method, lambda p, *a, **kw: payload if p == target else read(p, *a, **kw)):
            try:
                audit(baseline, previous, changed, "tech")
            except ValueError as exc:
                require(str(exc) == expected, f"wrong refusal: {exc}")
                return
            raise ValueError(f"accepted mutation: {expected}")

    path = changed / "tech.rows"
    for arm, field, replacement, expected in (
        (0, 19, "1:5.41892957", "pre-change regression"),
        (4, 19, "1:13.1390935", "other policy changed"),
        (0, 8, None, "work drift"),
        (0, 5, None, "wrong term or posting accounting"),
    ):
        rows = path.read_text().splitlines()
        i = next(i for i, row in enumerate(rows) if row.startswith(f"0 {arm} "))
        values = rows[i].split()
        values[field] = replacement or str(int(values[field]) + 1)
        rows[i] = " ".join(values)
        reject("read_text", path, "\n".join(rows), expected)
    reject("read_bytes", baseline / "tech.input", b"", "input drift")
    reject("read_bytes", path.with_suffix(".words"), b"", "token drift")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--self-test", action="store_true")
    for key in ("baseline", "previous", "changed"):
        cli.add_argument(key, type=Path)
    args = cli.parse_args()
    paths = args.baseline, args.previous, args.changed
    result = {name: audit(*paths, name) for name in DIGEST}
    if args.self_test:
        controls(*paths)
    print(json.dumps(result, indent=2, allow_nan=False))
