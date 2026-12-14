"""Independently account for every key/value operation in the directory probe."""
import argparse
import csv
import hashlib
import itertools
from pathlib import Path
import math
from statistics import median


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def expected(ids, cap, fan, layers, batch):
    # Enumerate visited parent ordinals, not the C++ traversal or seal.
    nodes, refs, count = 0, 0, cap
    if isinstance(ids, range):
        # Dense trace omits the final reserved slot.
        used = len(ids)
        while count > 1:
            parents = (used + fan - 1) // fan
            nodes += parents
            refs += min(parents * fan, count)
            count = (count + fan - 1) // fan
            used = parents
    else:
        while count > 1:
            ids = [i // fan for i in ids]
            if batch:
                ids = set(ids)
            nodes += len(ids)
            refs += sum(min(fan, count - i * fan) for i in ids)
            count = (count + fan - 1) // fan
    return nodes * layers, refs * layers * 36


def audit(path):
    report = path / "measurements.csv"
    with report.open(encoding="ascii", newline="") as src:
        rows = list(csv.DictReader(src))
    require(rows, "empty")
    n = int(rows[0]["population"])
    require(n in (8192, 1000000), "unexpected population")
    cap = n + 1
    traces = {(n, 1): range(n)}
    for count, local in itertools.product((128, 5000), (0, 1)):
        source = path / f"ids-{count}-{'local' if local else 'spread'}"
        ids = list(map(int, source.read_text(encoding="ascii").splitlines()))
        require(len(ids) == count and ids == sorted(set(ids)), "trace length or order")
        if local:
            require(ids == list(range((n-count)//2, (n-count)//2+count)), "not local")
        else:
            require(all(i*n//count <= v < (i+1)*n//count for i, v in enumerate(ids)), "not spread")
        traces[count, local] = ids
    samples = {}
    for row in rows:
        key = (int(row["fanout"]), row["op"], *[int(row[k]) for k in ("n", "layers", "local", "batch", "repeat")])
        require(int(row["population"]) == n and key not in samples, f"invalid row {key}")
        require(all(math.isfinite(float(row[k])) and float(row[k]) >= 0 for k in ("writer_ms", "ms")) and
                0 <= float(row["writer_ms"]) <= float(row["ms"]) and int(row["file_bytes"]) > 0, "time or file")
        samples[key] = row
    checksums = {}

    def check(key, meta=0, payload=0, reads=0, writes=0, size=0):
        require(key in samples, f"missing {key}")
        row = samples.pop(key)
        actual = tuple(int(row[x]) for x in ("metadata", "payload", "reads", "writes", "write_bytes"))
        require(actual == (meta, payload, reads, writes, size), f"{key}: {actual}")
        sig = key[2:5]
        if key[1] == "read":
            require(checksums.setdefault(sig, row["checksum"]) == row["checksum"], "checksum")
        return row

    print("fanout,n,layers,local,batch,metadata,payload,reads,median_ms")
    for fan in (cap, 8, 32, 128, 512):
        nodes, meta = expected(range(cap), cap, fan, 2, True)
        records, payload = 2*cap + nodes, 162*cap
        args = (cap, 2, 0, 1, 0)
        check((fan, "stage", *args), writes=records, size=records*32+meta+payload)
        check((fan, "writer_rollback", *args), meta, payload, records, 1, 97)
        check((fan, "certify", *args), meta, payload, records)
        check((fan, "activate", *args), writes=1, size=97)
        nodes, meta = expected([n], cap, fan, 2, True)
        for op in ("insert", "replace", "delete"):
            check((fan, op, 1, 2, 0, 1, 0), 96+meta, 162, nodes+3, nodes+3,
                  97+meta+162+(nodes+2)*32)
        for (count, local), layers in itertools.product(traces, (1, 2)):
            for batch in ((1,) if count == n or fan == cap else (1, 0)):
                nodes, meta = expected(traces[count, local], cap, fan, layers, batch)
                key = (fan, "read", count, layers, local, batch)
                counters = (96+meta, count*(97 if layers == 1 else 162), 1+nodes+count*layers)
                times = [float(check((*key, i), *counters)["ms"])
                         for i in range(2 if count == n else 5)]
                print(fan, count, layers, local, batch, *counters, median(times), sep=",")
    require(not samples, "unexpected measurements")
    for item in sorted(path.iterdir()):
        if item == report or item.name.startswith("ids-"):
            print(item.name, hashlib.sha256(item.read_bytes()).hexdigest())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    audit(parser.parse_args().directory)
