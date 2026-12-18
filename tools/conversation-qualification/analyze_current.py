#!/usr/bin/env python3
"""Check trial coverage and summarize the Current experiment without exclusions."""
import collections
import json
import math
import sys


def stats(numbers):
    numbers = sorted(numbers)
    if not numbers or not all(math.isfinite(x) and x >= 0 for x in numbers):
        raise ValueError(numbers)
    return dict(n=len(numbers), median=numbers[(len(numbers) - 1) // 2],
                p95=numbers[math.floor(.95 * (len(numbers) - 1))], maximum=numbers[-1])


def summarize(path, count):
    ds = collections.defaultdict(list)
    with open(path, encoding="utf-8") as f:
        for line in f:
            row = json.loads(line)
            ds[row["db"]].append(row)
    if len(ds) != 5:
        raise ValueError(ds.keys())
    output = {}
    for db, lines in ds.items():
        first = next(x for x in lines if "before" in x)
        if not first["oracle"]["verified"] or first["before"] != lines[-1]["after"]:
            raise ValueError(db)
        if sum("variant" in x for x in lines) != count * 4:
            raise ValueError("unexpected rows")
        series = {}
        for variant in ["first", "profile", "alloc", "warm"]:
            rows = [x for x in lines if x.get("variant") == variant]
            if [x["trial"] for x in rows] != list(range(count)):
                raise ValueError((db, variant))
            series[variant] = [x["result"] for x in rows]
        firsts, profiles = series["first"], series["profile"]
        for r in firsts + profiles:
            if r["messages"] != 32 or r["generation"] != first["oracle"]["final_generation"]:
                raise ValueError((db, r))
        if any(r["phase_clock_reads"] for r in firsts):
            raise ValueError("baseline instrumented")
        if any(r["cache_hit_pages"] != 1 or r["refused"] for r in series["warm"]):
            raise ValueError("miss")
        fields = {}
        for key in ["generation", "physical_rows", "frame_decodes", "raw_bytes", "digest_calls", "digest_bytes"]:
            unique = {r[key] for r in profiles}
            if len(unique) != 1:
                raise ValueError((key, unique))
            fields[key] = unique.pop()
        fields["open"] = stats(r["open_ms"] for r in firsts)
        fields["read"] = stats(r["read_ms"] for r in firsts)
        fields["open_and_read"] = stats(r["open_ms"] + r["read_ms"] for r in firsts)
        fields["profile"] = stats(r["read_ms"] for r in profiles)
        fields["phase_ms"] = {
            k: stats(r["phase_ns"][k] / 1e6 for r in profiles) for k in profiles[0]["phase_ns"]
        }
        fields["unattributed_ms"] = stats(r["read_ms"] - sum(r["phase_ns"].values()) / 1e6 for r in profiles)
        for k in ("alloc", "warm"):
            fields[k] = stats(r["page"]["p95_ms"] for r in series[k])
        output[db] = fields
    return output


if __name__ == "__main__":
    print(json.dumps(summarize(sys.argv[1], int(sys.argv[2])), indent=2))
