"""Cross-check packed native scores by reconstructing only the selected DE rows."""
import hashlib

import numpy as np
from threadpoolctl import threadpool_limits

from r4_screen_build import load, require, sha
from r4_screen_layers import INPUTS


ARMS = ("fp", "pq", "tq", "lsq32", "lsq48", "plsq4", "plsq6", "direct384",
        "historical392", "int8", "ip8", "rslm1", "rslm1cos", "thq")


def rows(path, width, dtype="u1"):
    return np.fromfile(path, dtype).reshape(-1, width)


def float_column(values, start):
    return values[:, start:start+4].copy().view("<f4").ravel()


def decode_base(codes, centers):
    levels = ((codes[:, :, None] >> np.arange(0, 8, 2)) & 3).reshape(-1, 384)
    return centers[np.arange(384), levels]


def adc(q, codes, thresholds):
    # Literal interval clamp and historical four binary32 reductions.
    levels = ((codes[:, :, None] >> np.arange(0, 8, 2, dtype="u1")) & 3).reshape(-1, 384)
    value = np.zeros(levels.shape, dtype=np.float32)
    for i in range(3):
        value += np.where(levels == i, np.maximum(q - thresholds[:, i], 0), 0)
        value += np.where(levels == i+1, np.maximum(thresholds[:, i]-q, 0), 0)
    pairs = (value*value).reshape(len(q), 24, 4, 4)
    byte = np.cumsum(pairs, axis=3)[:, :, :, -1]
    a, b, c, d = np.cumsum(byte, axis=1)[:, -1].T
    return -((a+b)+(c+d))


def full_scores(root, artifacts, kept):
    layer = root / "pool"
    ranks = np.fromfile(layer / "ranks", "<u4")
    q = np.repeat(rows(layer / "queries", 384, "<f4"), 128, axis=0)
    docs = rows(layer / "docs", 384, "<f4")[ranks]
    norm = np.linalg.norm(q.astype(np.float64), axis=1)

    def dot(v):
        return np.einsum("ij,ij->i", v, q, dtype=np.float64)

    def cosine(v, length=None):
        if length is None:
            length = np.linalg.norm(v.astype(np.float64), axis=1)
        return dot(v) / (norm * length)

    result = {"fp": dot(docs)}
    scale = np.max(np.abs(docs), axis=1) / np.float32(127)
    i8 = np.rint(docs / scale[:, None]).astype("<f4")
    length = np.linalg.norm(i8.astype(np.float64), axis=1)
    require(np.array_equal(rows(layer / "codes", 384, "i1")[ranks], i8) and
            np.array_equal(np.fromfile(layer / "scale", "<f4")[ranks], scale) and
            np.array_equal(np.fromfile(layer / "norm", "<f4")[ranks], length.astype("<f4")),
            "INT8 packed inputs differ")
    result["ip8"] = dot(i8) * scale
    result["direct384"] = cosine(i8)
    result["int8"] = cosine(i8, length.astype("<f4"))
    inverse = (1/length).astype("<f4")
    require(np.array_equal(np.fromfile(layer / "inverse", "<f4")[ranks], inverse),
            "historical INT8 norm differs")
    iq = np.float32(1)/np.sqrt(np.cumsum(q*q, axis=1)[:, -1])
    result["historical392"] = np.cumsum(q*i8, axis=1)[:, -1] * inverse * iq
    codes = rows(layer / "thq", 96)[ranks]
    thresholds = rows(artifacts / INPUTS["thresholds"][0], 3, "<f4")
    result["thq"] = adc(q, codes, thresholds)
    base = decode_base(codes, rows(artifacts / INPUTS["base"][0], 4, "<f4")).astype(np.float64)

    for name, groups, stages in (("lsq32", 1, 32), ("lsq48", 1, 48),
                                 ("plsq4", 8, 4), ("plsq6", 8, 6)):
        side = rows(layer / name, groups*stages+4)[ranks]
        book = np.fromfile(root / name, "<f4").reshape(groups, stages, 256, -1)
        v = base.copy().reshape(len(q), groups, -1)
        for group in range(groups):
            for j in range(stages):
                v[:, group] += book[group, j, side[:, group*stages+j]]
        result[name] = cosine(v.reshape(len(q), 384), float_column(side, groups*stages))

    ref = load("rslm-faithful-reference")
    side = rows(layer / "rslm1", 52)[ranks]
    inner, outer = side[:, 48:].copy().view("<u2").T
    residual = ref.decode_joint1(side[:, :48], inner)
    result["rslm1cos"] = cosine(base + residual)
    result["rslm1"] = dot(base + residual) * np.asarray([ref.ue7m9_decode(int(s)) for s in outer])

    archive = load("audit-packed-tq-routed").load_payload(artifacts / INPUTS["tq"][0])
    require(np.array_equal(kept, archive["ids"]), "wrong TQ payload addresses")
    side = rows(root / "side64.bin", 64)
    require(np.array_equal(side[:, :48], archive["signs"]) and
            np.array_equal(side[:, 52:60], archive["pq"]), "different signs or PQ selections")
    tq = load("run-thq-turboquant-reference")
    signs = np.unpackbits(side[:, :48], axis=1, bitorder="little")
    direction = tq.inverse_rotate(np.where(signs, 0.7978846, -0.7978846)).astype(np.float64)
    pq = archive["books"][np.arange(8), archive["pq"]].reshape(len(kept), 384)
    scale, length = float_column(side, 48), float_column(side, 60)
    original_scale, original_length = archive["scales"], archive["final_norms"]
    delta = {}
    for key, new, old in (("scale", scale, original_scale), ("norm", length, original_length)):
        ulps = np.abs(new.view("<i4").astype(np.int64)-old.view("<i4"))
        require(np.all(ulps <= 1), f"TQ {key} mismatch")
        delta[key + "_ulp1"] = int(np.sum(ulps))
    v = base + (direction * scale[:, None])[ranks]
    saved_norm = np.fromfile(layer / "tq_norm", "<f8")[ranks]
    require(np.max(np.abs(saved_norm - np.linalg.norm(v, axis=1))) <= 1e-8, "wrong TQ norm")
    result["tq"] = cosine(v)
    result["pq"] = cosine(v + pq[ranks], length[ranks])
    historical = base + (direction * original_scale[:, None] + pq)[ranks]
    original = cosine(historical, original_length[ranks]).reshape(152, 128)
    archived = rows(root / "historical-pq.f64", 128, "<f8")
    require(np.max(np.abs(original-archived)) <= 1e-8, "archival TQ decode mismatch")
    new = np.fromfile(root / "scores.f64", "<f8").reshape(152, len(ARMS), 128)[:, ARMS.index("pq")]
    ids = kept[ranks].reshape(152, 128)
    a, b = [np.lexsort((ids, -values), axis=1) for values in (new, archived)]
    delta["changed_rank_slots"] = int(np.sum(a != b))
    delta["changed_top10_queries"] = int(np.any(a[:, :10] != b[:, :10], axis=1).sum())
    delta["changed_rank_indices"] = np.argwhere(a != b).tolist()
    delta["max_score_delta"] = float(np.max(np.abs(new-archived)))
    return result, delta


def check_scores(root, artifacts, kept, ids, results):
    scores = np.fromfile(root / "scores.f64", "<f8").reshape(152, len(ARMS), 128)
    require(np.isfinite(scores).all(), "nonfinite scores")
    lsq = np.ascontiguousarray(scores[:, ARMS.index("lsq32")])
    require(hashlib.sha256(lsq).hexdigest() ==
            "4bddcb98d2eea9ad22717101a470ffafecd226a6ac022f21e19c66f38bd2e867",
            "LSQ32 differs from #823 native scores")
    with threadpool_limits(1):
        expected, delta = full_scores(root, artifacts, kept)
    errors = {}
    for i, method in enumerate(ARMS):
        values = scores[:, i]
        ref = expected[method].reshape(values.shape)
        errors[method] = float(np.max(np.abs(values-ref)))
        rank = np.lexsort((ids, -values), axis=1)[:, :10]
        winners = np.take_along_axis(ids, rank, axis=1)
        require(np.array_equal(winners, results[method]), "recorded winners differ: " + method)
        tol = 1e-8 if method in {"tq", "pq", "rslm1", "rslm1cos"} else 1e-12
        if method in {"thq", "historical392"}:
            tol = 0.0
        require(errors[method] <= tol and np.array_equal(rank, np.lexsort((ids, -ref), axis=1)[:, :10]),
                "decoded score or top-ten mismatch: " + method)
    return {"errors": errors, "tq_reencode": delta, "score_sha": sha(root / "scores.f64")}
