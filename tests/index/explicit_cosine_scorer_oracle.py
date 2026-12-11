"""Verify the opt-in C++ scorer with exact FP32 dyadics, not a second FP norm."""

import math
import subprocess
import sys
from collections import defaultdict
from fractions import Fraction


FIXTURES = {
    "magnitude": (2, {1, 2, 3, 4, 5, 6}),
    "near_tie": (2, {2, 4, 10}),
    "binary64_near_tie": (2, {2, 4}),
    "separated": (2, {2, 4}),
    "cancellation": (3, {1, 2, 4}),
    "subnormal": (1, {1, 2, 3}),
    "zero_query": (2, {1, 2, 3}),
    "mixed_extreme": (3, {1, 2, 3}),
    "wide_ids": (1, {0, 2, 10, (1 << 64) - 1}),
    "dim4096": (4096, {1, 2}),
}
REFUSALS = {
    "nan_query", "nan_row", "inf_query", "inf_row", "dim0", "oversized_dim",
    "different_dimensions", "missing_vector", "empty_candidates", "duplicate_id",
    "zero_limit", "cap1025", "wrong_rounding",
}


def require(condition, diagnostic):
    if not condition:
        raise ValueError(diagnostic)


def unique(mapping, key, value):
    require(key not in mapping, f"duplicate oracle record: {key}")
    mapping[key] = value


def fp32_units(text):
    """Decode FP32 words as integers times 2**-149."""
    require(len(text) % 8 == 0, "invalid FP32 word framing")
    values = []
    for offset in range(0, len(text), 8):
        word = int(text[offset:offset + 8], 16)
        exponent = (word >> 23) & 255
        require(exponent != 255, "nonfinite fixture coordinate")
        significand = word & 0x7FFFFF
        if exponent:
            significand = (significand | 0x800000) << (exponent - 1)
        values.append(-significand if word >> 31 else significand)
    return values


def exact_score_interval(numerator, squared_norm_product):
    if not numerator or not squared_norm_product:
        return Fraction(0), Fraction(0)
    # Bound sqrt(N) between adjacent fixed-point values, independently of
    # the scorer's compensated sum, FP rounding and square-root routines.
    scale = 1 << 128
    floor = math.isqrt(squared_norm_product * scale**2)
    return tuple(sorted(Fraction(numerator * scale, floor + step) for step in (0, 1)))


def audit(payload):
    inputs, scores, ranks = (defaultdict(dict) for _ in range(3))
    boundaries = {}
    for line in payload.decode("ascii").splitlines():
        tag, name, *fields = line.split("\t")
        if tag == "input" and len(fields) == 2:
            key = "query" if fields[0] == "query" else int(fields[0])
            unique(inputs[name], key, fp32_units(fields[1]))
        elif tag == "score" and len(fields) == 2:
            unique(scores[name], int(fields[0]), float.fromhex(fields[1]))
        elif tag == "rank" and len(fields) >= 2:
            unique(ranks[name], int(fields[0]), [int(value) for value in fields[1:]])
        elif tag in ("accept", "reject") and not fields:
            unique(boundaries, name, tag)
        else:
            raise ValueError(f"invalid transcript record: {tag}")
    require(inputs.keys() == scores.keys() == ranks.keys() == FIXTURES.keys(), "fixture coverage changed")
    require(boundaries == {"cap1024": "accept", "distinct_ranking_policies": "accept",
                           **{name: "reject" for name in REFUSALS}},
            "boundary controls changed")

    max_error = Fraction(0)
    for name, (dimension, ids) in FIXTURES.items():
        require(inputs[name].keys() == ids | {"query"} and scores[name].keys() == ids,
                f"{name}: scorer did not cover the expected rows")
        require(all(len(row) == dimension for row in inputs[name].values()), f"{name}: wrong dimension")
        query = inputs[name]["query"]
        query_squares = sum(value * value for value in query)
        exact_order_key = {}
        for id_, observed in scores[name].items():
            row = inputs[name][id_]
            dot = sum(left * right for left, right in zip(query, row))
            radicand = query_squares * sum(value * value for value in row)
            # x * abs(x) is monotone and preserves signs without approximating sqrt.
            exact_order_key[id_] = Fraction(dot * abs(dot), radicand) if radicand else Fraction(0)
            require(math.isfinite(observed), f"{name}: nonfinite score")
            error = max(abs(Fraction(observed) - bound) for bound in exact_score_interval(dot, radicand))
            require(error <= Fraction(1, 10**12), f"{name}: score outside oracle interval tolerance")
            max_error = max(max_error, error)
            if not radicand:
                require(observed == 0.0 and math.copysign(1, observed) > 0, f"{name}: expected positive zero")
            if name == "cancellation" and dot:
                require(observed * (1 if dot > 0 else -1) > 0, "lost signed cancellation residual")

        computed_order = sorted(ids, key=lambda id_: (-scores[name][id_], id_))
        require(list(scores[name]) == computed_order, f"{name}: full ranking disagrees with score/ID order")
        expected = {k: computed_order[:k] for k in {1, 2, len(ids), len(ids) + 1}}
        require(ranks[name] == expected, f"{name}: top-K boundary disagrees with score/ID order")
        exact_order = sorted(ids, key=lambda id_: (-exact_order_key[id_], id_))
        if name == "binary64_near_tie":
            require(exact_order == [4, 2] and computed_order == [2, 4] and scores[name][2] == scores[name][4],
                    "lost the binary64 resolution control")
        else:
            require(computed_order == exact_order, f"{name}: unexpected mathematical ranking difference")
    return float(max_error)


def verify_oracle_rejections(payload):
    mutations = (
        (b"score\tmagnitude\t6\t", b"0x0p+0", "score outside oracle"),
        (b"score\tcancellation\t4\t", b"0x0p+0", "lost signed cancellation residual"),
        (b"score\tzero_query\t1\t", b"-0x0p+0", "expected positive zero"),
        (b"rank\tnear_tie\t1\t", b"2", "top-K boundary"),
    )
    for prefix, replacement, diagnostic in mutations:
        original, = (line for line in payload.splitlines() if line.startswith(prefix))
        require(original != prefix + replacement, "oracle negative control did not change the row")
        try:
            audit(payload.replace(original, prefix + replacement, 1))
        except ValueError as error:
            require(diagnostic in str(error), f"unexpected oracle refusal: {error}")
        else:
            raise ValueError(f"oracle accepted corrupted control: {diagnostic}")
    return len(mutations)


if __name__ == "__main__":
    transcript = subprocess.run([sys.argv[1]], check=True, stdout=subprocess.PIPE).stdout
    worst = audit(transcript)
    mutations = verify_oracle_rejections(transcript)
    pairs = sum(len(ids) for _, ids in FIXTURES.values())
    print(f"{pairs} scores, {len(REFUSALS)} input/environment refusals, {mutations} oracle rejections; "
          f"worst absolute interval error <= {worst:.3g}")
