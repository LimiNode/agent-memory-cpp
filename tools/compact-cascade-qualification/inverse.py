"""Direct inverse-code audit. No score tables or measured top IDs as oracle inputs."""
import argparse
import hashlib
from pathlib import Path
import sys

import numpy as np
from threadpoolctl import threadpool_limits

from check import audit, parse, require


def read(path, digest, dtype):
    with path.open("rb") as file:
        require(hashlib.file_digest(file, "sha256").hexdigest() == digest, "input: " + path.name)
    return np.memmap(path, mode="r", dtype=dtype)


def decode(args):
    legacy = args.artifacts / "legacy"
    codes = read(legacy / "canonical-thq4-table-v1/thq4-document-codes.u8",
                 "0a0c825720bccef97a0fd1af5c7727671b5e0a79be09b643e0fcb558236e2b70", "u1")
    if args.side:
        raw = read(legacy / "codec-serving-closure-output/tq1-pq8-64.payload.bin",
                   "5b479224262413de885f9880d99cb046ea10e3c9051979b91b00621f8a31f0da", "u1")
        side = read(args.side, "bb614ddc9db3ff6a84c001a7faa139bbb9f3e9638a02f56619a3d939142bf391",
                    "u1").reshape(-1, 64)
        table = raw[-399360:-393216].view("<f4")
        books = raw[-393216:].view("<f4").reshape(8, 256, 48)
        rotation = tq_inverse(np.eye(384))
    else:
        raw = read(legacy / "flat-finalist-materialization-v2/lsq32.payload.bin",
                   "04d4a744788e5789ad4e92f3a15122f8b2ce48d3ad82e5744e8c64ccc2645698", "u1")
        require(np.array_equal(raw[20:4000020].view("<u4"), np.arange(1000000)), "LSQ ordinals")
        side = raw[4000020:36000020].reshape(-1, 32)
        books = raw[36000020:48582932].view("<f4").reshape(32, 256, 384)
        table = raw[48582932:48589076].view("<f4")
        norms = raw[48589076:].view("<f4")
    table = table.reshape(384, 4)
    for i in range(0, 1000000, 4096):
        sl = slice(i, i+4096)
        levels = unpack(codes.reshape(-1, 96)[sl])
        result = table[np.arange(384), levels].astype("f8")
        layer = side[sl]
        if args.side:
            signs = np.unpackbits(layer[:, :48], axis=1, bitorder="little")*2.0-1.0
            result += ((signs*.7978846) @ rotation)*float_column(layer[:, 48:52])[:, None]
            result += books[np.arange(8), layer[:, 52:60]].reshape(-1, 384)
            norm = float_column(layer[:, 60:])
        else:
            for j, book in enumerate(books):
                result += book[layer[:, j]]
            norm = norms[sl]
        yield i, normalized(result, norm)


def unpack(rows):
    return ((rows[:, :, None] >> np.arange(0, 8, 2, dtype="u1")) & 3).reshape(-1, 384)


def leaders(ids, scores):
    require(np.isfinite(scores).all(), "non-finite scores")
    return ids[np.lexsort((ids, -scores))[:10]]


def recompute(args):
    legacy = args.artifacts / "legacy"
    q = read(legacy / "fidelity-heavy-batch-v1/inputs/queries.f32",
             "abe14a8790bd488fc91b01b4b1d6ab664db1d2f2d69e67147ed8439f54c73191",
             "<f4").reshape(-1, 384)[32:48]
    thresholds = read(args.artifacts / "legacy-tmp/thq-full-scan-v1/thq4-quantile-thresholds.f32",
                      "ceaa7ed312525bfa81a96b9f53aa79fb7f210387eb190a752051165dbdbd37a4",
                      "<f4").reshape(384, 3)
    raw = read(legacy / "r4-fused-candidate-materialization-raw/candidate-fused-flat.bin",
               "df1d5504e3ffc2c0acd4af2e5bf573049e9464d4e1d4bff10fa96e4ac1c8dd1d", "<u4")
    routes = raw.reshape(-1, 5000, 37)[32:48, :, 0]
    codes = np.memmap(legacy / "canonical-thq4-table-v1/thq4-document-codes.u8",
                      mode="r", dtype="u1").reshape(-1, 96)
    # Three dense controls; evaluate the other queries on exactly their
    # 5000 routed documents, never on a union padded with arbitrary IDs.
    dense = np.full((3, 1000000), np.nan)
    score = np.full_like(routes, np.nan, dtype="f8")
    for start, vectors in decode(args):
        dense[:, start:start+len(vectors)] = q[:3].astype("f8") @ vectors.T
        mask = (routes >= start) & (routes < start+len(vectors))
        qi, di = np.nonzero(mask)
        score[mask] = np.einsum("ij,ij->i", q[qi], vectors[routes[qi, di] - start])

    expected, selected = {}, {}
    for i, ids in enumerate(routes):
        require(len(np.unique(ids)) == 5000 and ids.max() < 1000000, "route")
        thq = thq_cost(unpack(codes[ids]), q[i], thresholds)
        order = np.lexsort((ids, -thq))
        require(np.isfinite(thq).all(), "interval cost")
        for top in (64, 128, 256, 0):
            keep = order[:top] if top else order
            selected[i+32, top] = ids[keep]
            expected[i+32, top, 0] = leaders(ids[keep], score[i, keep])
    for i, row in enumerate(dense):
        expected[i+32, 0, 1] = leaders(np.arange(1000000), row)
    return expected, raw.reshape(-1, 5000, 37)[:32, :, 0], selected


def proof_cost(slots, width, group, cache, point=False):
    """Count physical blocks bottom-up, independently of native recursion."""
    # The qualification layers divide the full population exactly. A
    # final parent can still have fewer than eight child references.
    nodes = 1_000_000 // group
    blocks = slots // group
    if not point:
        blocks = np.unique(blocks)
    reads = len(blocks)
    size = reads*width*group
    hits = added = payload = 0
    level = 0
    while nodes > 1:
        blocks = blocks // 8
        if not point:
            blocks = np.unique(blocks)
        children = np.minimum(nodes-8*blocks, 8)
        nodes = (nodes+7)//8
        level += 1
        if cache is not None:
            present = cache.setdefault(level, np.zeros(nodes, bool))
            fresh = ~present[blocks]
            hits += len(blocks)-int(fresh.sum())
            present[blocks] = True
            children = children[fresh]
            added += len(children)
            payload += 36*int(children.sum())
        reads += len(children)
        size += 36*int(children.sum())
    return reads, size, hits, added, payload


def check_cost(data, layout, training, selected):
    """Recreate all slot addresses and verified directory cache contents."""
    slots = np.arange(1_000_000)
    if layout.endswith("packed"):
        counts = np.bincount(training.ravel(), minlength=len(slots))
        slots[np.argsort(-counts, kind="stable")] = np.arange(len(slots))
    layers = [(96, 2), (64 if layout.startswith("tq1-") else 36,
                        2 if layout.endswith("paired") else 8)]
    caches = [{}, {}]
    entries = payload = 0
    for (q, top, cached, dense, sample), (_, work) in data.items():
        reads = size = hits = pins = 0
        for layer, (width, group) in enumerate(layers):
            point = sample == 2
            ids = slots if dense else slots[selected[q, top if layer else 0]]
            for start in range(0, len(ids), 65536):
                chunk = ids[start:start+65536]
                # Dense reads are in physical order, including for packed.
                if dense:
                    chunk = np.arange(start, start+len(chunk))
                n, values, reused, inserted, bytes_added = proof_cost(
                    chunk, width, group, caches[layer] if cached else None, point)
                pins += len(chunk) if point else 1
                reads += n
                size += values
                hits += reused
                entries += inserted
                payload += bytes_added
        charge = (reads, size, size+52*reads+124*pins, hits, entries, payload)
        actual = tuple(work[key] for key in ("reads", "value_bytes", "mapped_bytes",
                                             "hits", "entries", "cache_payload"))
        require(payload <= 96*1024**2 and charge == actual,
                f"proof trace differs {layout} q{q} top{top} dense{dense} {charge} != {actual}")


def compare(data, expected, layout):
    for (q, top, _, dense, _), (ids, _) in data.items():
        require(np.array_equal(ids, expected[q, top, dense]), f"{layout} q{q} top{top} dense{dense}")


def main(args):
    inputs = {("tq1-" if args.side else "") + layout: getattr(args, layout)
              for layout in ("paired", "split", "packed") if getattr(args, layout)}
    require(inputs, "missing run")
    report = audit(inputs)
    expected, training, selected = recompute(args)
    require(len(expected) == 67, "incomplete oracle")
    for layout, path in inputs.items():
        data, _ = parse(path, layout)
        compare(data, expected, layout)
        check_cost(data, layout, training, selected)
        print(layout, report[layout]["sha256"], len(data), "matched")
    result = np.stack([expected[key] for key in sorted(expected)]).astype("<u4")
    print("ordered rows", result.shape, hashlib.sha256(result.tobytes()).hexdigest())


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("artifacts", type=Path)
    cli.add_argument("bench", type=Path, help="directory with independent #829 inverse controls")
    for option in ("side", "paired", "split", "packed"):
        cli.add_argument("--"+option, type=Path)
    options = cli.parse_args()
    sys.path.insert(0, str(options.bench))
    from r4_screen_verify_codecs import float_column, normalized, thq_cost, tq_inverse

    with threadpool_limits(4):
        main(options)
