"""Independently account for every key/value operation in the directory probe."""
import argparse
import csv
import hashlib
import itertools
import json
from pathlib import Path
import math
import struct
from statistics import median


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def expected(ids, cap, fan, layers, batch, group):
    # Map logical IDs to physical extents independently of the walk.
    nodes = refs = 0
    count = (cap + group - 1) // group
    if isinstance(ids, range):
        used = blocks = (len(ids) + group - 1) // group
        slots = min(cap, blocks * group)
        while count > 1:
            parents = (used + fan - 1) // fan
            nodes += parents
            refs += min(parents * fan, count)
            count = (count + fan - 1) // fan
            used = parents
    else:
        ids = [i // group for i in ids]
        if batch:
            ids = set(ids)
        blocks = len(ids)
        slots = sum(min(group, cap - i * group) for i in ids)
        while count > 1:
            ids = [i // fan for i in ids]
            if batch:
                ids = set(ids)
            nodes += len(ids)
            refs += sum(min(fan, count - i * fan) for i in ids)
            count = (count + fan - 1) // fan
    return (nodes + blocks) * layers, refs * layers * 36, slots * (97 if layers == 1 else 162)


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


def streamed_batches(cap, fan, group):
    # Independent postorder: each successive slot closes every parent
    # whose last child just arrived, including the final short pages.
    blocks = (cap + group - 1) // group
    height, nodes, scratch = 0, blocks, 0
    while nodes > 1:
        scratch += 36 * min(fan, nodes)
        nodes = (nodes + fan - 1) // fan
        height += 1
    limit = 512 * 1024
    batches = peak = oversize = 0
    for leaf in (97, 65):
        used = records = 0
        for ordinal in range(blocks):
            index, count = ordinal, blocks
            size = leaf * min(group, cap - ordinal * group) + 32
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


def reference_roots(cap, fans, layout, group=1):
    # Reconstruct the old level-at-a-time layout from the generator,
    # independent of MDBX, the streamed builder and its readback routine.
    def words(*values):
        return struct.pack(">" + "I" * len(values), *values)

    domain = (group - 1) * 256

    def edge(layer, level, slot, block, fan):
        key = words(42, 17, domain + 1, 1, 2 if level else 1, layer, level, slot)
        if group > 1:
            key += words(cap, fan)
        return words(1) + hashlib.sha256(key + block).digest()

    roots = {f: words(domain + layout, 42, 17, cap, f, 1) for f in fans}
    for l, width in enumerate((96, 64)):
        leaves = {f: bytearray() for f in (fans if group > 1 else [0])}
        block = bytearray()
        for ordinal in range(cap):
            data = bytearray(width + 1)
            if ordinal + 1 < cap:
                state = (l + 1) * 0x9e3779b9 ^ ordinal ^ (1 << 26)
                data[0] = 1
                for i in range(1, len(data)):
                    state = (1664525 * state + 1013904223) & 0xffffffff
                    data[i] = state >> 24
            block.extend(data)
            if (ordinal + 1) % group == 0 or ordinal + 1 == cap:
                for fan, output in leaves.items():
                    output.extend(edge(l, 0, ordinal // group, block, fan))
                block.clear()
        for fan in fans:
            children, level, stride = leaves[fan if group > 1 else 0], 0, fan * 36
            while len(children) > 36:
                level += 1
                children = b"".join(edge(l, level, offset // stride, children[offset:offset+stride], fan)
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


def audit(path, packing=None):
    group = 1 if packing is None else packing
    require(group in (1, 2, 4, 8, 64), "unsupported packing")
    report = path / "measurements.csv"
    with report.open(encoding="ascii", newline="") as src:
        rows = list(csv.DictReader(src))
    require(rows, "empty")
    n = int(rows[0]["population"])
    require(n in (8192, 1000000), "unexpected population")
    cap = n + 1
    traces = {(n, 1): range(n)}
    if packing:
        receipt = Path(__file__).resolve().parents[2] / "guides/experiments/compact-authenticated-pages.receipt.json"
        frozen = json.loads(receipt.read_text(encoding="utf-8"))["streamed"]["v5"]["artifacts_sha256"]
        size = "1m" if n == 1000000 else "smoke"
    for count, local in itertools.product((128, 5000), (0, 1)):
        source = path / f"ids-{count}-{'local' if local else 'spread'}"
        ids = list(map(int, source.read_text(encoding="ascii").splitlines()))
        require(len(ids) == count and ids == sorted(set(ids)), "trace length or order")
        if local:
            require(ids == list(range((n-count)//2, (n-count)//2+count)), "not local")
        else:
            require(all(i*n//count <= v < (i+1)*n//count for i, v in enumerate(ids)), "not spread")
        if packing:
            # Hash the ordinal sequence using v5's Windows text convention.
            normalized = "".join(f"{i}\r\n" for i in ids).encode("ascii")
            require(hashlib.sha256(normalized).hexdigest() == frozen[f"{size}/{source.name}"],
                    "not the matched v5 trace")
        traces[count, local] = ids
    layouts = {int(r["fanout"]) for r in rows if r["op"] == "post_edit"}
    fans = (4, 8) if packing else (cap, 8, 32, 128, 512)
    require((not packing and not layouts) or layouts == set(fans), "mixed staging protocols")
    layout = 2 if any(r["op"] == "postorder_space" for r in rows) else 1
    memory_op = "postorder_space" if layout == 2 else "digest_space"
    streamed = {int(r["fanout"]) for r in rows if r["op"] == memory_op}
    selectors = {int(p.name[9:]) for p in path.glob("selector-*")}
    require(streamed == selectors and (not streamed or streamed == layouts), "mixed builders")
    require(not packing or (streamed and layout == 2), "missing grouped builder")
    if streamed:
        for fan, expected_root in reference_roots(cap, streamed, layout, group).items():
            require((path / f"selector-{fan}").read_bytes() == expected_root, "root mismatch")
            if packing == 1 and fan == 8:
                require(hashlib.sha256(expected_root).hexdigest() == frozen[f"{size}/selector-8"],
                        "single-row control drift")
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
    for fan in fans:
        records, meta, payload = expected(range(cap), cap, fan, 2, True, group)
        args = (cap, 2, 0, 1, 0)
        baseline = check((fan, "stage", *args), writes=records, size=records*32+meta+payload)
        if (fan, "post_edit", *args) in samples:
            if streamed:
                batches, peak, over, height, memory = streamed_batches(cap, fan, group)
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
                touched, read, copied = expected([ordinal], cap, fan, 2, True, group)
                for op in ("overwrite", "tombstone", "reinsert"):
                    result = check((fan, op, 1, 2, 0, 1, i), 96+read, copied, touched+1, touched+1,
                                   97+read+copied+touched*32)
                    require(int(result["checksum"]) == ordinal, "wrong stratified mutation")
        else:
            require(int(baseline["checksum"]) == 0, "missing post-edit verification")
        check((fan, "writer_rollback", *args), meta, payload, records, 1, 97)
        check((fan, "certify", *args), meta, payload, records)
        check((fan, "activate", *args), writes=1, size=97)
        touched, meta, copied = expected([n], cap, fan, 2, True, group)
        for op in ("insert", "replace", "delete"):
            check((fan, op, 1, 2, 0, 1, 0), 96+meta, copied, touched+1, touched+1,
                  97+meta+copied+touched*32)
        for (count, local), layers in itertools.product(traces, (1, 2)):
            for batch in ((1,) if count == n or fan == cap else (1, 0)):
                touched, meta, copied = expected(traces[count, local], cap, fan, layers, batch, group)
                key = (fan, "read", count, layers, local, batch)
                counters = (96+meta, copied, 1+touched)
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
    parser.add_argument("--group", type=int)
    args = parser.parse_args()
    audit(args.directory, args.group)
