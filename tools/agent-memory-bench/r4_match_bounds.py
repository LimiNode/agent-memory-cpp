"""Diagnostic only: pay for numerical uncertainty or refuse the shortlist."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from r4_match_codes import WINDOWS, windows
from r4_match_quality import data_sources, distribution, representations
from r4_match_windows import DEPTHS
from r4_screen_inputs import require, sha

LIMIT = 20
ARMS = ("fp16", "int16", "int8", "pq", "lsq32")


def certify(ids, estimate, error, exact, limit=LIMIT):
    """Admit a rank only if it dominates every remaining upper endpoint."""
    n = len(ids)
    require(n > 10 and ids.shape == estimate.shape == error.shape == (n,) and
            np.issubdtype(ids.dtype, np.integer) and np.all(ids >= 0) and
            np.isfinite(estimate).all() and np.isfinite(error).all() and
            (error >= 0).all() and 0 <= limit <= LIMIT, "invalid interval input")
    order = np.argsort(ids)
    require(np.all(np.diff(ids[order].astype("i8")) > 0), "repeated ordinal")
    lower = (estimate-error)[order]
    upper = (estimate+error)[order]
    require(np.isfinite(lower).all() and np.isfinite(upper).all(), "bad endpoints")
    fixed = np.zeros(n, bool)
    ranks = []
    calls = 0
    while len(ranks) < 10:
        # np.argmax chooses the first index, here the lower numeric ID.
        top = int(upper.argmax())
        before = upper[top]
        upper[top] = -np.inf
        rival = int(upper.argmax())
        if lower[top] > upper[rival] or (lower[top] == upper[rival] and top < rival):
            ranks.append(int(ids[order[top]]))
            continue
        if calls == limit:
            return None, calls
        upper[top] = before
        pick = rival if fixed[top] else top
        require(not fixed[pick], "ambiguous exact scores")
        score = exact(int(order[pick]))
        calls += 1
        require(np.isfinite(score) and lower[pick] <= score <= upper[pick], "invalid bound")
        fixed[pick] = True
        lower[pick] = upper[pick] = score
    return ranks, calls


def bounded_rows(source, decoded):
    # This experiment uses binary64 for 384-coordinate reductions on
    # finite vectors of norm <= 2. Bound roundoff separately from coding.
    require(decoded.shape == source.shape and decoded.shape[1] == 384 and
            np.max(np.linalg.norm(decoded, axis=1)) <= 2, "wrong decoded vector")
    l2 = np.linalg.norm(source-decoded, axis=1)
    stored = np.nextafter((l2 + 1e-12).astype("<f2"), np.float16(np.inf))
    require((stored >= l2).all() and np.isfinite(stored).all(), "bad stored radius")
    return stored

def paired(ids, estimates, radii, baseline):
    reads, failures = [], 0
    trace = hashlib.sha256()
    for i, current in enumerate(ids):
        exact = baseline[i]  # materialized once for the offline oracle
        require(np.all(np.abs(estimates[i]-exact) <= radii[i]), "envelope violation")
        chosen, calls = certify(current, estimates[i], radii[i], exact.__getitem__)
        reads.append(calls)
        trace.update(bytes([calls]))
        if chosen is None:
            require(calls == LIMIT, "premature refusal")
            failures += 1
        else:
            expected = current[np.lexsort((current, -exact))[:10]]
            require(np.array_equal(chosen, expected), "wrong certified ranks")
            trace.update(expected.astype("<u4").tobytes())
    return dict(n=len(ids), refused=failures, without_reads=reads.count(0),
                calls=sum(reads), extra_bytes=sum(reads)*1536, per_query=distribution(reads),
                trace=trace.hexdigest())


def run(args, corpus):
    docs, queries, _, _ = data_sources(args, corpus)
    keys, frozen = windows(args.windows, corpus)
    selected = frozen["legacy_ids" if corpus == "de" else "flat_ids"]
    positions = np.searchsorted(keys, selected)
    require(np.array_equal(keys[positions], selected), "window remap")
    query = queries.astype("f8")
    qnorm = np.linalg.norm(query, axis=1)
    require(np.max(qnorm) <= 2, "query norm")
    result = {}
    for key, decoded in representations(args, corpus, keys, docs):
        if key != "fp" and key not in ARMS:
            continue
        scores = np.empty(selected.shape, "f8")
        for i in range(0, len(selected), 16):
            sl = slice(i, i+16)
            scores[sl] = np.einsum("qnd,qd->qn", decoded[positions[sl]], query[sl])
        if key == "fp":
            require(np.max(np.linalg.norm(decoded, axis=1)) <= 2, "original norm")
            originals, baseline = decoded, scores
            continue
        stored = bounded_rows(originals, decoded)
        radius = stored[positions].astype("f8") * qnorm[:, None] + 1e-10
        result[key] = {k: paired(selected[:, :k], scores[:, :k], radius[:, :k],
                                 baseline[:, :k]) for k in DEPTHS}
        print(corpus, key, result[key][128]["refused"], flush=True)
        if set(result) == set(ARMS):
            break
    require(set(result) == set(ARMS), "incomplete comparison")
    return result


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for name in ("raw", "source", "previous", "windows", "archived", "out"):
        cli.add_argument(name, type=Path)
    opt = cli.parse_args()
    opt.transfer = opt.refitted = None
    with threadpool_limits(4):
        studies = {c: run(opt, c) for c in ("cran", "arg", "de")}
        with opt.out.open("x", encoding="utf-8") as file:
            json.dump(dict(script=sha(Path(__file__)), inputs=WINDOWS, results=studies),
                      file, indent=2, allow_nan=False)
