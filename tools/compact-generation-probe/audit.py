"""Independently account for every key/value operation in the directory probe."""
import argparse
import csv
import hashlib
import itertools
from pathlib import Path
import math
import struct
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


def stage_shape(cap, fan):
    # Reconstruct each chunk only from layer widths, counts and arity.
    limit = 512 * 1024
    batches = peak = over = 0
    for size in (97, 65):
        count, record, last = cap, size + 32, size + 32
        while True:
            if count > 1:
                k = min(4096, limit // record)
                full, tail = divmod(count - 1, k)
                remaining = tail * record + last
                batches += full + 1
                peak = max(peak, k * record if full else 0, remaining)
            else:
                batches += 1
                peak = max(peak, last)
                over += int(last > limit)
                break
            last = 32 + ((count - 1) % fan + 1) * 36
            record = 32 + fan * 36
            count = (count + fan - 1) // fan
    return batches, peak, over


def streamed_batches(cap, fan):
    # Independent postorder: each successive slot closes every parent
    # whose last child just arrived, including the final short pages.
    height, nodes, scratch = 0, cap, 0
    while nodes > 1:
        scratch += 36 * min(fan, nodes)
        nodes = (nodes + fan - 1) // fan
        height += 1
    limit = 512 * 1024
    batches = peak = oversize = 0
    for leaf in (97, 65):
        used = records = 0
        for ordinal in range(cap):
            index, count, size = ordinal, cap, leaf + 32
            while True:
                if records and (records == 4096 or used + size > limit):
                    peak = max(peak, used)
                    batches += 1
                    used = records = 0
                used += size
                records += 1
                oversize += int(size > limit)
                if count <= 1 or ((index + 1) % fan and index + 1 != count):
                    break
                size = 32 + 36 * (index % fan + 1)
                index //= fan
                count = (count + fan - 1) // fan
        batches += 1
        peak = max(peak, used)
    return batches, peak, oversize, height, scratch


def reference_roots(cap, fans, layout):
    # Reconstruct the old level-at-a-time layout from the generator,
    # independent of MDBX, the streamed builder and its readback routine.
    def words(*values):
        return struct.pack(">" + "I" * len(values), *values)

    def edge(layer, level, slot, block):
        key = words(42, 17, 1, 1, 2 if level else 1, layer, level, slot)
        return words(1) + hashlib.sha256(key + block).digest()

    roots = {f: words(layout, 42, 17, cap, f, 1) for f in fans}
    for l, width in enumerate((96, 64)):
        leaves = bytearray()
        for ordinal in range(cap):
            data = bytearray(width + 1)
            if ordinal + 1 < cap:
                state = (l + 1) * 0x9e3779b9 ^ ordinal ^ (1 << 26)
                data[0] = 1
                for i in range(1, len(data)):
                    state = (1664525 * state + 1013904223) & 0xffffffff
                    data[i] = state >> 24
            leaves.extend(edge(l, 0, ordinal, data))
        for fan in fans:
            children, level, stride = leaves, 0, fan * 36
            while len(children) > 36:
                level += 1
                children = b"".join(edge(l, level, offset // stride, children[offset:offset+stride])
                                    for offset in range(0, len(children), stride))
            roots[fan] += children
    return roots


def trace_checksums(traces):
    # Compose the generator's affine recurrence once per row width. Check
    # the last byte independently even if every layout reports the same lie.
    result = {}
    for layer, width in enumerate((96, 64)):
        mul, add = 1, 0
        for _ in range(width):
            mul = (1664525 * mul) & 0xffffffff
            add = (1664525 * add + 1013904223) & 0xffffffff
        seed = (layer + 1) * 0x9e3779b9 ^ (1 << 26)
        for (n, local), ids in traces.items():
            total = sum((((seed ^ i) * mul + add) >> 24) & 255 for i in ids)
            result[n, layer + 1, local] = total + result.get((n, layer, local), 0)
    return result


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
    layouts = {int(r["fanout"]) for r in rows if r["op"] == "post_edit"}
    require(not layouts or layouts == {cap, 8, 32, 128, 512}, "mixed staging protocols")
    layout = 2 if any(r["op"] == "postorder_space" for r in rows) else 1
    memory_op = "postorder_space" if layout == 2 else "digest_space"
    streamed = {int(r["fanout"]) for r in rows if r["op"] == memory_op}
    selectors = {int(p.name[9:]) for p in path.glob("selector-*")}
    require(streamed == selectors and (not streamed or streamed == layouts), "mixed builders")
    if streamed:
        for fan, expected_root in reference_roots(cap, streamed, layout).items():
            require((path / f"selector-{fan}").read_bytes() == expected_root, "root mismatch")
    samples = {}
    for row in rows:
        key = (int(row["fanout"]), row["op"], *[int(row[k]) for k in ("n", "layers", "local", "batch", "repeat")])
        require(int(row["population"]) == n and key not in samples, f"invalid row {key}")
        require(all(math.isfinite(float(row[k])) and float(row[k]) >= 0 for k in ("writer_ms", "ms")) and
                0 <= float(row["writer_ms"]) <= float(row["ms"]) and int(row["file_bytes"]) > 0, "time or file")
        samples[key] = row
    checksums = trace_checksums(traces)

    def check(key, meta=0, payload=0, reads=0, writes=0, size=0):
        require(key in samples, f"missing {key}")
        row = samples.pop(key)
        actual = tuple(int(row[x]) for x in ("metadata", "payload", "reads", "writes", "write_bytes"))
        require(actual == (meta, payload, reads, writes, size), f"{key}: {actual}")
        if key[1] == "read":
            require(checksums[key[2:5]] == int(row["checksum"]), "checksum")
        return row

    print("fanout,n,layers,local,batch,metadata,payload,reads,median_ms")
    for fan in (cap, 8, 32, 128, 512):
        nodes, meta = expected(range(cap), cap, fan, 2, True)
        records, payload = 2*cap + nodes, 162*cap
        args = (cap, 2, 0, 1, 0)
        baseline = check((fan, "stage", *args), writes=records, size=records*32+meta+payload)
        if (fan, "post_edit", *args) in samples:
            if streamed:
                batches, peak, over, height, memory = streamed_batches(cap, fan)
                space = check((fan, memory_op, height, 2, 0, 1, 0))
                require(int(space["checksum"]) == memory, "digest allocation")
            else:
                batches, peak, over = stage_shape(cap, fan)
            require(int(baseline["checksum"]) == peak, "stage extent")
            counts = check((fan, "chunks", batches, 2, 0, 1, 0))
            require(int(counts["checksum"]) == over and (not over or fan == cap), "oversize writer")
            check((fan, "post_edit", *args), 96+meta, payload, records+1)
            for i in range(4 if fan == cap else 32):
                ordinal = traces[128, 0][2 + ((i * 9) % 32)*4]
                touched, read = expected([ordinal], cap, fan, 2, True)
                for op in ("overwrite", "tombstone", "reinsert"):
                    result = check((fan, op, 1, 2, 0, 1, i), 96+read, 162, touched+3, touched+3,
                                   97+read+162+(touched+2)*32)
                    require(int(result["checksum"]) == ordinal, "wrong stratified mutation")
        else:
            require(int(baseline["checksum"]) == 0, "missing post-edit verification")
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
        if item == report or item.name.startswith(("ids-", "selector-")):
            print(item.name, hashlib.sha256(item.read_bytes()).hexdigest())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    audit(parser.parse_args().directory)
