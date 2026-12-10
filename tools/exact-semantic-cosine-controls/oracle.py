"""Independent exact-dyadic and interval oracle for the bounded C++17 control."""

import argparse
import hashlib
import itertools
import json
import math
from collections import defaultdict
from fractions import Fraction
import subprocess
from pathlib import Path


FP32_SCALE = 1 << 149
DOT_SCALE = FP32_SCALE**2
SQRT_SCALE = 1 << 128
SCORE_TOL = Fraction(1, 10**12)
NORMALIZED_TOL = Fraction(2, 10**6)
ACTUAL_TOL = Fraction(1, 10**6)

EXPECTED_DIMENSIONS = {
    "magnitude": 2, "near_tie": 2, "binary64_near_tie": 2, "separated": 2,
    "cancellation": 3, "subnormal": 1, "zero_query": 2, "mixed_extreme": 3, "dim4096": 4096,
}
EXPECTED_RANKS = {
    "magnitude": ([1, 6, 4, 2, 5, 3], [4, 6, 1, 2, 5, 3], [4, 6, 1, 2, 5, 3]),
    "near_tie": ([2, 4, 10], [2, 4, 10], [4, 10, 2]),
    "binary64_near_tie": ([2, 4], [2, 4], [2, 4]),
    "separated": ([2, 4], [4, 2], [4, 2]),
    "cancellation": ([1, 2, 4], [1, 2, 4], [4, 2, 1]),
    "subnormal": ([2, 1, 3], [2, 1, 3], [2, 1, 3]),
    "zero_query": ([1, 2, 3], [1, 2, 3], [1, 2, 3]),
    "mixed_extreme": ([1, 3, 2], [1, 2, 3], [1, 3, 2]),
    "dim4096": ([1, 2], [1, 2], [1, 2]),
}
EXPECTED_REFUSALS = {
    "nan_query", "nan_candidate", "inf_query", "inf_candidate", "dim0", "dim4097",
    "mismatched_dimension", "missing_candidate_vector", "cap1025",
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def words(text):
    require(len(text) % 8 == 0, "bad FP32 word framing")
    return [int(text[i:i + 8], 16) for i in range(0, len(text), 8)]


def units(word):
    """Interpret the FP32 bits as an integer times 2**-149, exactly."""
    exponent = (word >> 23) & 255
    require(exponent != 255, "nonfinite FP32 word in ranked fixture")
    significand = word & 0x7FFFFF
    if exponent:
        significand = (significand | 0x800000) << (exponent - 1)
    return -significand if word >> 31 else significand


def square_sum(values):
    return sum(value * value for value in values)


def rounding_error(original, rounded_bits):
    """Check exact rounding of each mathematical unit coordinate in these fixtures.

    Square the two adjacent FP32 midpoints and compare with exact integer
    cross-products; do not model normalization using the production norm.
    """
    rounded = [units(word) for word in rounded_bits]
    norm_squared = square_sum(original)
    if not norm_squared:
        require(not any(rounded_bits), "zero vector did not normalize to +0")
        return rounded, Fraction(0)
    max_error = Fraction(0)
    for source, value, word in zip(original, rounded, rounded_bits):
        magnitude_bits = word & 0x7FFFFFFF
        require(magnitude_bits <= 0x3F800000, "non-unit normalized coordinate")
        if source and not value:
            require(bool(word >> 31) == (source < 0), "normalization lost subnormal rounding sign")
        require(value * source >= 0, "normalization changed coordinate sign")
        magnitude = abs(value)
        scaled_square = (2 * FP32_SCALE * source)**2
        lower = magnitude + units(magnitude_bits - 1) if magnitude_bits else 0
        upper = magnitude + units(magnitude_bits + 1)
        lower_square = lower**2 * norm_squared
        upper_square = upper**2 * norm_squared
        require(lower_square <= scaled_square <= upper_square, "incorrect FP32 normalization rounding")
        require(magnitude_bits % 2 == 0 or scaled_square not in (lower_square, upper_square),
                "incorrect FP32 rounding at a midpoint")
        interval = sqrt_ratio_interval(source, norm_squared)
        max_error = max(max_error, interval_error(Fraction(value, FP32_SCALE), interval))
    return rounded, max_error


def sqrt_ratio_interval(numerator, radicand):
    if not numerator or not radicand:
        return Fraction(0), Fraction(0)
    truncated = math.isqrt(radicand * SQRT_SCALE**2)
    bounds = [Fraction(numerator * SQRT_SCALE, truncated + step) for step in (0, 1)]
    return min(bounds), max(bounds)


def interval_error(score, interval):
    return max(abs(score - endpoint) for endpoint in interval)


def unique(mapping, key, value):
    require(key not in mapping, f"duplicate control record: {key}")
    mapping[key] = value


def read_native(payload, expected_source):
    vectors, scores, ranks, actual = (defaultdict(dict) for _ in range(4))
    refused, accepted = set(), set()
    lines = payload.decode("ascii").splitlines()
    require(lines.pop(0) == f"source\t{expected_source}", "unexpected native source commit")
    for line in lines:
        tag, fixture, *fields = line.split("\t")
        if tag == "vector":
            unique(vectors[fixture], int(fields[0]), (words(fields[1]), words(fields[2])))
        elif tag == "scores":
            require(len(fields) == 4, "bad score row")
            unique(scores[fixture], int(fields[0]), [float.fromhex(value) for value in fields[1:]])
        elif tag == "rank":
            unique(ranks[fixture], (fields[0], int(fields[1])), [int(i) for i in fields[2:]])
        elif tag == "actual":
            unique(actual[fixture], int(fields[0]), float.fromhex(fields[1]))
        elif tag in ("reject", "accept"):
            (refused if tag == "reject" else accepted).add(fixture)
        else:
            raise ValueError(f"unknown native record: {tag}")
    for dataset in (vectors, scores, ranks, actual):
        require(dataset.keys() == EXPECTED_DIMENSIONS.keys(), "missing or extra fixture")
    require(refused == EXPECTED_REFUSALS and accepted == {"cap1024"}, "unexpected boundary controls")
    return vectors, scores, ranks, actual


def audit(payload, expected_source):
    vectors, scores, ranks, actual = read_native(payload, expected_source)
    maxima = defaultdict(Fraction)
    count_scored = 0
    rank_summaries = {}
    for name, dimension in EXPECTED_DIMENSIONS.items():
        original, rounded = {}, {}
        for candidate, (original_bits, rounded_bits) in vectors[name].items():
            require(len(original_bits) == len(rounded_bits) == dimension, f"wrong dimension in {name}")
            original[candidate] = list(map(units, original_bits))
            rounded[candidate], error = rounding_error(original[candidate], rounded_bits)
            maxima["fp32_normalization_coordinate_error"] = max(
                maxima["fp32_normalization_coordinate_error"], error)
        ids = original.keys() - {0}
        require(ids == scores[name].keys() == actual[name].keys(), f"row coverage mismatch in {name}")
        actual_order = sorted(ids, key=lambda i: (-actual[name][i], i))
        require(list(actual[name]) == actual_order, f"unexpected in-memory order in {name}")
        c_exact_order_key, c_intervals, bc_error_bounds = {}, {}, {}
        for candidate in ids:
            # Multiplying the dyadic integers is exact even across 500+ exponent bits.
            a_terms = [q * v for q, v in zip(original[0], original[candidate])]
            numerator = sum(a_terms)
            radicand = square_sum(original[0]) * square_sum(original[candidate])
            c_exact_order_key[candidate] = Fraction(numerator * abs(numerator), radicand) if radicand else 0
            c_intervals[candidate] = sqrt_ratio_interval(numerator, radicand)
            b_exact = Fraction(sum(q * v for q, v in zip(rounded[0], rounded[candidate])), DOT_SCALE)
            a, b, c = map(Fraction, scores[name][candidate])
            gamma = Fraction(dimension, (1 << 53) - dimension)
            a_error = abs(a - Fraction(numerator, DOT_SCALE))
            checks = {
                "raw_dot_absolute_error": (a_error, gamma * Fraction(sum(map(abs, a_terms)), DOT_SCALE)),
                "normalized_dot_accumulation_error": (abs(b - b_exact), SCORE_TOL),
                "normalization_only_score_error": (interval_error(b_exact, c_intervals[candidate]), NORMALIZED_TOL),
                "explicit_cosine_error": (interval_error(c, c_intervals[candidate]), SCORE_TOL),
                "normalized_dot_vs_cosine_error": (abs(b - c), NORMALIZED_TOL),
                "in_memory_float_cosine_error": (interval_error(Fraction(actual[name][candidate]), c_intervals[candidate]), ACTUAL_TOL),
            }
            for label, (error, tolerance) in checks.items():
                require(error <= tolerance, f"{name}/{candidate}: {label} exceeds tolerance")
                maxima[label] = max(maxima[label], error)
            bc_error_bounds[candidate] = (abs(b - b_exact) + checks["normalization_only_score_error"][0]
                                          + checks["explicit_cosine_error"][0])
            if not radicand:
                for score in scores[name][candidate][1:]:
                    require(score == 0 and math.copysign(1, score) == 1, "zero operand did not yield +0")
            count_scored += 1

        observed = {}
        expected = {}
        for arm_index, arm in enumerate("ABC"):
            ordered = sorted(ids, key=lambda i: (-scores[name][i][arm_index], i))
            require(ordered == EXPECTED_RANKS[name][arm_index], f"{name}: unexpected {arm} ranking")
            for k in {1, min(2, len(ids)), len(ids)}:
                expected[(arm, k)] = ordered[:k]
            observed[arm] = ordered
        require(ranks[name] == expected, f"{name}: partial selection differs from score/ID order")
        reference = sorted(ids, key=lambda i: (-c_exact_order_key[i], i))
        if name == "binary64_near_tie":
            require(reference == [4, 2] != observed["C"], "lost the binary64 resolution control")
        else:
            require(reference == observed["C"], f"{name}: C differs from independent mathematical order")

        # Compare inversions against the pair's measured bounds, including
        # the normalization residual, not the global fixture tolerance.
        for i, j in itertools.combinations(observed["C"], 2):
            if observed["B"].index(i) > observed["B"].index(j):
                gap = interval_error(Fraction(0), tuple(
                    x - y for x, y in zip(c_intervals[i], reversed(c_intervals[j]))))
                require(gap <= bc_error_bounds[i] + bc_error_bounds[j], f"{name}: B/C changed a separated pair")

        if name == "cancellation":
            # An absolute tolerance alone would incorrectly pass an all-zero C here.
            require(scores[name][4][0] == 0 and scores[name][4][2] > 0 > scores[name][1][2],
                    "compensated cosine did not preserve the cancelled residual")
            require(actual[name][4] == 0, "unexpected FP32 resolution on cancellation")
        if name == "near_tie":
            require(actual_order == observed["B"] != observed["C"], "lost the score narrowing control")
        rank_summaries[name] = dict(observed, exact_cosine=reference, in_memory=actual_order)

    return {
        "protocol": "exact-semantic-cosine-controls-v1",
        "source_commit": expected_source,
        "native_sha256": hashlib.sha256(payload).hexdigest(),
        "native_bytes": len(payload),
        "fixture_count": len(vectors),
        "scored_pairs": count_scored,
        "boundary_refusals": sorted(EXPECTED_REFUSALS),
        "boundary_acceptance": "cap1024",
        "max_absolute_errors_or_upper_bounds": {key: float(value) for key, value in sorted(maxima.items())},
        "ranks": rank_summaries,
    }


def negative_controls(payload, expected_source):
    mutations = (
        (b"vector\tmagnitude\t6\t4000000000000000\t3f80000000000000",
         b"vector\tmagnitude\t6\t4000000000000000\t3f7fffff00000000", "incorrect FP32 normalization rounding"),
        (b"rank\tnear_tie\tC\t1\t4", b"rank\tnear_tie\tC\t1\t2", "partial selection differs"),
        (b"scores\tmagnitude\t6\t0x1p+1\t0x1p+0\t0x1p+0",
         b"scores\tmagnitude\t6\t0x1p+1\t0x1p+0\t0x0p+0", "explicit_cosine_error"),
    )
    # Parse numeric fields for the score mutation, whose exact hex formatting
    # can differ across standard libraries.
    for before, after, diagnostic in mutations:
        if diagnostic == "explicit_cosine_error":
            before, = (line for line in payload.splitlines() if line.startswith(b"scores\tmagnitude\t6\t"))
            after = before.rsplit(b"\t", 1)[0] + b"\t0x0p+0"
        require(payload.count(before) == 1, f"ambiguous negative control: {diagnostic}")
        try:
            audit(payload.replace(before, after, 1), expected_source)
        except ValueError as error:
            require(diagnostic in str(error), f"wrong negative control refusal: {error}")
        else:
            raise ValueError(f"oracle accepted deliberately corrupted {diagnostic}")
    return [diagnostic for _, _, diagnostic in mutations]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("native", type=Path)
    parser.add_argument("source_commit")
    parser.add_argument("--retain-native", type=Path)
    args = parser.parse_args()
    payload = subprocess.run([str(args.native.resolve())], check=True, stdout=subprocess.PIPE).stdout
    if args.retain_native:
        with args.retain_native.open("xb") as output:
            output.write(payload)
    result = audit(payload, args.source_commit)
    result["oracle_negative_controls"] = negative_controls(payload, args.source_commit)
    print(json.dumps(result, sort_keys=True, indent=2))


if __name__ == "__main__":
    main()
