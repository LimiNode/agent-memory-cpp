"""Validate scale stdout for the fixed, two-scope population experiment."""
import argparse
from functools import lru_cache
import hashlib
import math
from pathlib import Path


SIZES = (1000, 10000, 100000, 1000000)
FIELDS = ("rows,create_us,audit_us,primary_size,full_size,physical,nodes,batches,"
          "largest,probes,bytes,scope50,scope95,scope99,member50,member95,member99,"
          "write50,write95,write99,delta50,delta95,delta99")
LIMIT = 512 * 1024


def require(ok, message):
    if not ok:
        raise ValueError(message)


def pack(lengths):
    batches = biggest = used = 0
    for length in lengths:
        if used + length > LIMIT:
            biggest = max(biggest, used)
            batches += 1
            used = 0
        used += length
    return batches + 1, max(biggest, used)


@lru_cache(None)
def geometry(n):
    # B key: 1 + 8 + 32 + 8 bytes. The one-digit alpha fixture has a
    # 355-byte v1 envelope. Each extra digit occurs in ID and both text
    # fields. Length-prefix widths do not change here; beta is one shorter.
    # Even a frame of nodes and all four smaller descriptors will hit
    # the byte limit before the 4096-record limit.
    base = pack(401 + 3 * len(str(i)) - (i % 5 == 0) for i in range(1, n + 1))
    # In scope digest order (alpha then beta), every full group
    # of at least 16 successive IDs includes both scopes.
    # The last group need not: alpha ends at n-1 and beta at n. The two
    # descriptors follow each index reduction. Check the original and
    # primary-first schedules without assuming identical frame boundaries.
    counts = [sum((end >> shift) + 1 for shift in range(4, 65, 4)) for end in (n - 1, n)]
    nodes = 2 * sum(counts)

    def totals(primary_first):
        lengths = [50 + 512] * (sum(counts) if primary_first else 0)
        for count in counts:
            lengths.extend([50 + 512] * (count if primary_first else 2 * count))
            lengths.extend([41 + 64] * 2)
        proof = pack(lengths)
        return 2 * n + 3, nodes, base[0] + proof[0], max(base[1], proof[1])

    expected = totals(False)
    require(expected == totals(True), f"schedule-specific receipt required at {n}")
    return expected


def check(lines):
    require(len(lines) == len(SIZES) + 3 and lines[0] == "# WRITEMAP, sync_durable"
            and lines[1] == FIELDS and lines[-1] == "population proofs: PASS",
            "expected complete successful durable WRITEMAP stdout")
    # The executable prints exactly one unquoted numeric record per size.
    # Never join physical lines and silently zip fewer records than sizes.
    for n, line in zip(SIZES, lines[2:-1]):
        row = line.split(",")
        require(len(row) == len(FIELDS.split(",")) and row[0] == str(n), f"size {n}")
        before, after = map(int, row[3:5])
        expected = geometry(n)
        # Conservative value-only floors: two copies of each envelope
        # after staging, plus 512 bytes for each physical node.
        require(354 * n <= before <= after and 708 * n + 512 * expected[1] <= after,
                f"invalid file extents at {n}")
        require(tuple(map(int, row[5:9])) == expected, f"wrong census or staging at {n}")
        require(row[9:11] == ["3", "234"], f"descriptor cost at {n}")
        costs = list(map(float, row[1:3] + row[11:]))
        require(all(math.isfinite(x) and x > 0 for x in costs), f"invalid time at {n}")
        for i in range(2, len(costs), 3):
            require(costs[i] <= costs[i + 1] <= costs[i + 2], f"percentile order at {n}")


def self_test(lines):
    damaged = [lines[:-1], lines + lines[-1:], ["# NOSYNC", *lines[1:]],
               [*lines[:-1], "FAIL"], [lines[0], lines[1] + ",noise", *lines[2:]]]
    split = lines[-3].rsplit(",", 1)[0] + ',"1e'
    damaged.append([*lines[:-3], split, '80"', lines[-1]])
    for i in range(2, len(lines) - 1):
        for field, value in ((0, "0"), (1, "nan"), (2, "-inf"), (3, "1"), (4, "1"),
                             (5, "-1"), (6, "0"), (7, "1"), (8, "524289"), (9, "2"),
                             (10, "235"), (11, "1e40"), (15, "-2"), (18, "inf"), (22, "0")):
            row = lines[i].split(",")
            row[field] = value
            damaged.append([*lines[:i], ",".join(row), *lines[i + 1:]])
    for index, case in enumerate(damaged):
        try:
            check(case)
        except ValueError:
            continue
        raise ValueError(f"accepted damaged report #{index}")
    print(len(damaged), "negative controls passed")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--self-test", action="store_true")
    cli.add_argument("outputs", nargs="+", type=Path)
    args = cli.parse_args()
    for path in args.outputs:
        raw = path.read_text(encoding="ascii")
        check(raw.splitlines())
        if args.self_test:
            self_test(raw.splitlines())
        print(path.name, "1k/10k/100k/1M pass; LF SHA-256:", hashlib.sha256(raw.encode()).hexdigest())
