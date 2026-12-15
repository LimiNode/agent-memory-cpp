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


def parse(file, expected):
    data = {}
    meta = {}
    for fields in csv.reader(file.read_text().splitlines()):
        kind = fields[0]
        if kind.startswith("# "):
            require(kind in ("# staged", "# active") and kind not in meta and
                    fields[1] == expected and len(fields) == 5, "header")
            meta[kind] = [float(v) for v in fields[2:]]
            continue
        require(kind == expected and len(fields) == 25, "layout/width")
        key = tuple(map(int, fields[1:6]))
        require(key not in data, "duplicate measurement")
        setup, storage, elapsed = map(float, fields[6:9])
        values, mapped, reads, hits, entries, cached_bytes = map(int, fields[9:15])
        require(0 < setup < elapsed and 0 < storage < elapsed and math.isfinite(elapsed), "timings")
        require(0 < values <= mapped and 0 < reads and 0 <= hits and 0 <= entries and
                0 <= cached_bytes <= 96 * 1024**2 and (key[2] or not hits), "proof accounting")
        ordinals = tuple(map(int, fields[15:]))
        require(len(set(ordinals)) == 10 and min(ordinals) >= 0 and max(ordinals) < 10**6,
                "top ten")
        data[key] = (ordinals, dict(setup_ms=setup, storage_ms=storage, total_ms=elapsed,
                                    value_bytes=values, mapped_bytes=mapped, reads=reads,
                                    hits=hits, cache_payload=cached_bytes))
    staged, active = meta["# staged"], meta["# active"]
    require(staged[1] > 1 and 0 < staged[2] <= 524288 and all(v > 0 for v in active), "limits")
    return data, dict(sha256=hashlib.sha256(file.read_bytes()).hexdigest(),
                      stage_ms=staged[0], batches=staged[1], max_batch=staged[2],
                      certify_and_activate_ms=active[0], activate_ms=active[1], file_bytes=active[2])


def summary(rows):
    return {name: dict(p50=median(values), p95=sorted(values)[math.ceil(.95 * len(values)) - 1],
                       maximum=max(values)) for name in rows[0]
            for values in [[row[name] for row in rows]]}


def audit(inputs):
    output, references = {}, {}
    for layout, file in inputs.items():
        data, info = parse(file, layout)
        cube = {(q, top, cache, 0, sample) for q in range(32, 48)
                for top in (0, 64, 128, 256) for cache in (0, 1) for sample in (0, 1)}
        points = {(q, 128, 0, 0, 2) for q in range(32, 48)}
        dense = {(q, 0, 0, 1, 0) for q in range(32, 35)}
        require(data.keys() == cube | points | dense, "missing or extra executions")
        groups = {}
        for (q, top, cache, full, sample), (result, work) in data.items():
            ref = references.setdefault((q, top, full), result)
            require(result == ref, "results change across repeats/layout/cache/traversal")
            if not sample and not full:
                continue
            key = ("dense" if full else "point128" if sample == 2 else
                   ("warm" if cache else "uncached") + str(top or "direct"))
            groups.setdefault(key, []).append(work)
        info["measurements"] = len(data)
        info["groups"] = {key: summary(rows) for key, rows in groups.items()}
        cell = info["groups"]["warm128"]
        info["meets_target"] = (cell["mapped_bytes"]["maximum"] < 3 * 1024**2 and
                                cell["total_ms"]["p50"] < 52)
        output[layout] = info
    return output


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("paired", "split", "packed"):
        parser.add_argument("--" + name, required=True, type=Path)
    print(json.dumps(audit(vars(parser.parse_args())), indent=2, allow_nan=False, sort_keys=True))
