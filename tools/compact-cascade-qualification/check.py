"""Audit complete paired executions. Sample 1 is the prespecified warm repeat."""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
from statistics import median


def require(condition, message):
    if not condition:
        raise ValueError(message)


def timings(fields):
    setup, storage, elapsed = map(float, fields[6:9])
    # Query preparation and both reads are disjoint parts of one clock.
    # Each duration is printed independently with six significant digits.
    require(0 < setup < elapsed and 0 < storage < elapsed and math.isfinite(elapsed)
            and (setup + storage <= elapsed or
                 math.isclose(setup + storage, elapsed, rel_tol=1e-5)), "timings")
    return setup, storage, elapsed


def parse(file, expected):
    data = {}
    meta = {}
    raw = file.read_bytes()
    for fields in csv.reader(raw.decode("ascii").splitlines()):
        require(fields, "empty record")
        kind = fields[0]
        if kind.startswith("# "):
            require(not data and len(meta) < 2 and kind == ("# staged", "# active")[len(meta)] and
                    len(fields) == 5 and fields[1] == expected, "header")
            meta[kind] = [float(v) for v in fields[2:]]
            continue
        require(kind == expected and len(fields) == 25, "layout/width")
        key = tuple(map(int, fields[1:6]))
        require(key not in data, "duplicate measurement")
        setup, storage, elapsed = timings(fields)
        values, mapped, reads, hits, entries, cached_bytes = map(int, fields[9:15])
        n = 1_000_000 if key[3] else 5000
        side = 64 if expected.startswith("tq1-") else 36
        minimum = n*96 + (key[1] or n)*side
        # Each read charges a 52-byte block key. A 124-byte selector
        # probe is repeated once per layer, point call or 65,536 chunk.
        pins = 32 if key[3] else 5128 if key[4] == 2 else 2
        require(minimum <= values <= mapped <= 512 * 1024**2 and 0 < reads <= 2_000_000 and
                mapped == values + 52 * reads + 124 * pins and
                0 <= hits <= entries and 36 * entries <= cached_bytes <= 288 * entries and
                cached_bytes <= 96 * 1024**2 and cached_bytes % 36 == 0 and
                (not hits or key[2]),
                "proof accounting")
        ordinals = tuple(map(int, fields[15:]))
        require(len(set(ordinals)) == 10 and min(ordinals) >= 0 and max(ordinals) < 10**6,
                "top ten")
        data[key] = (ordinals, dict(setup_ms=setup, storage_ms=storage, total_ms=elapsed,
                                    value_bytes=values, mapped_bytes=mapped, reads=reads,
                                    hits=hits, entries=entries, cache_payload=cached_bytes))
    require(len(meta) == 2, "missing header")
    staged, active = meta["# staged"], meta["# active"]
    require(all(math.isfinite(x) and x > 0 for x in staged + active) and
            staged[1].is_integer() and staged[1] > 1 and staged[2].is_integer() and
            staged[2] <= 524288 and active[2].is_integer() and active[0] >= active[1], "limits")
    return data, dict(sha256=hashlib.sha256(raw).hexdigest(),
                      stage_ms=staged[0], batches=staged[1], max_batch=staged[2],
                      certify_and_activate_ms=active[0], activate_ms=active[1], file_bytes=active[2])


def summary(rows):
    return {name: dict(p50=median(values), p95=sorted(values)[math.ceil(.95 * len(values)) - 1],
                       maximum=max(values)) for name in rows[0]
            for values in [[row[name] for row in rows]]}


def audit(inputs):
    require(inputs and len({name.startswith("tq1-") for name in inputs}) == 1, "mixed scorers")
    output, references = {}, {}
    for layout, file in inputs.items():
        data, info = parse(file, layout)
        # A cache hit depends on the entire execution prefix, not just
        # the unordered set of requests or the final resident size.
        schedule = [(q, top, cache, 0, sample) for sample in (0, 1) for q in range(32, 48)
                    for top in (128, 64, 256, 0) for cache in (0, 1)]
        schedule.extend((q, 128, 0, 0, 2) for q in range(32, 48))
        schedule.extend((q, 0, 0, 1, 0) for q in range(32, 35))
        require(list(data) == schedule, "missing, extra or reordered executions")
        groups = {}
        entries = payload = 0
        for (q, top, cache, full, sample), (result, work) in data.items():
            ref = references.setdefault((q, top, full), result)
            require(result == ref, "results change across repeats/layout/cache/traversal")
            added = work["entries"] - entries
            amount = work["cache_payload"] - payload
            require(added >= 0 and 36*added <= amount <= 288*added, "cache growth")
            if cache:
                plain = data[q, top, 0, 0, sample][1]
                warm = data[q, top, 1, 0, 1][1]
                hits = work["hits"]
                saved = plain["value_bytes"] - work["value_bytes"]
                require(hits <= entries and hits + added == warm["hits"] > 0 and
                        hits + work["reads"] == plain["reads"] and
                        36*hits <= saved <= 288*hits and saved % 36 == 0 and
                        work["value_bytes"] == warm["value_bytes"] + amount and
                        warm["reads"] <= 5000 + (top or 5000), "paired proof reuse")
            else:
                require(not added, "uncached run populated cache")
            entries, payload = work["entries"], work["cache_payload"]
            if not sample and not full and not (cache and top == 128):
                continue
            key = ("dense" if full else "point128" if sample == 2 else
                   "priming128" if not sample else
                   ("warm" if cache else "uncached") + str(top or "direct"))
            groups.setdefault(key, []).append(work)
        info["measurements"] = len(data)
        info["groups"] = {key: summary(rows) for key, rows in groups.items()}
        cell = info["groups"]["warm128"]
        info["meets_target"] = (cell["mapped_bytes"]["maximum"] < 3 * 1024**2 and
                                cell["total_ms"]["p50"] < 52)
        output[layout] = info
    return output


def compare_copy(layout, original, reopened, image, publication):
    """Match the read-only replay to an independently audited fresh-build CSV."""
    expected = audit({layout: original})[layout]
    fresh = list(csv.reader(original.read_bytes().decode("ascii").splitlines()))[2:]
    raw = reopened.read_bytes()
    copy = list(csv.reader(raw.decode("ascii").splitlines()))
    require(len(copy) == len(fresh) + 1 and len(image) == 64 and
            all(c in "0123456789abcdef" for c in image) and
            0 < publication < 2**64 and copy[0] == ["# verified", layout, image, str(publication)],
            "invalid image, selector or row count")
    for row, prior in zip(copy[1:], fresh):
        require(row[:6] == prior[:6] and row[9:] == prior[9:], "different order or proof costs")
        timings(row)
    return dict(measurements=len(fresh), original=expected["sha256"], image=image,
                replay=hashlib.sha256(raw).hexdigest(), publication=publication)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("paired", "split", "packed"):
        parser.add_argument("--" + name, required=True, type=Path)
    parser.add_argument("--tq1", action="store_true", help="require ordinal TQ1+PQ8 side64 rows")
    options = vars(parser.parse_args())
    prefix = "tq1-" if options.pop("tq1") else ""
    print(json.dumps(audit({prefix + key: path for key, path in options.items()}),
                     indent=2, allow_nan=False, sort_keys=True))
