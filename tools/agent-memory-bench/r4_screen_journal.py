"""Run physical delta, enumerate every durable version and check recovery."""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess
import time

import numpy as np
import psutil

from r4_screen_inputs import sha, require
from r4_screen_layers import INPUTS
from r4_screen_stream import (PREFIX, FLUSH, EVENTS, WIDTH, HEADER, INSERT, UPDATE, DELETE,
                              LOCK, distribution, receipt, elapsed)


def cold(source, raw, layers, native, directory):
    # This slice is small by design. Check *all* winners against a direct
    # Walsh-matrix reconstruction, never against a native precomputed rank.
    from r4_screen_inputs import read_collection
    from r4_screen_build import matrix
    from r4_screen_verify_codecs import decode
    from threadpoolctl import threadpool_limits

    _, _, _, skipped = read_collection(source, "arg")
    require(all(all(uid >= 2048 for uid in row) for row in skipped[:64]), "cold scope includes self")
    queries = matrix(source, "arg", True)[:64].astype(np.float64)
    docs = matrix(source, "arg")[:2048].astype(np.float64)
    with threadpool_limits(1):
        packed = decode(source, raw, layers, "arg", native, pq_only=True)[:2048]
        truth = queries @ docs.T
        cosine = queries @ packed.T
    result = {}
    with (directory / "cold.txt").open(encoding="ascii") as file:
        for n in (1, 16, 128, 512, 1024, 2048):
            values = []
            k = min(n, 10)
            for i in range(len(queries)):
                size, query, prep, opening, score, total, *ids = next(file).split()
                require(int(size) == n and int(query) == i, "cold query identity")
                gold = set(np.argsort(-truth[i, :n], kind="stable")[:k])
                reference = np.argsort(-cosine[i, :n], kind="stable")[:k]
                require(list(map(int, ids)) == reference.tolist(), f"packed prefix drift {i}/{n}")
                values.append([float(prep), float(opening), float(score), float(total),
                               len(gold.intersection(reference))/k])
            a = np.array(values)
            result[n] = {"teacher": round(a[:, -1].mean(), 6),
                         "prepare_read_rank_total_us": np.percentile(a[:, :4], [50, 95, 99], axis=0).T.tolist()}
        require(not file.read(1), "extra prefix")
    return result


def concurrent(source, raw, layers, folder, versions, excluded):
    from r4_screen_build import matrix
    from r4_screen_verify_codecs import pq_vectors, normalized
    from threadpoolctl import threadpool_limits

    # Decode the physical versions, including replacements, without
    # either lookup table. Use the op log alone as the snapshot oracle.
    codes = np.zeros((EVENTS, 160), dtype="u1")
    rows = np.flatnonzero(versions[:, 1] != DELETE)
    with (folder / "dump").open("rb") as file:
        for i, record in enumerate(versions):
            file.read(HEADER.size+32)
            if record[1] != DELETE:
                codes[i] = np.frombuffer(file.read(160), "u1")
        require(not file.read(1), "extra revision")
    table = np.fromfile(raw / INPUTS["base"][0], "<f4").reshape(384, 4)
    packed = codes[rows, :96]
    levels = ((packed[:, :, None] >> np.arange(0, 8, 2, dtype="u1")) & 3).reshape(len(rows), 384)
    base = table[np.arange(384), levels]
    queries = matrix(source, "arg", True)[:64].astype(np.float64)
    scores = np.full((len(queries), EVENTS), -np.inf)
    with threadpool_limits(1):
        vectors, norm, _ = pq_vectors(base, codes[rows, 96:], layers)
        scores[:, rows] = queries @ normalized(vectors, norm).T

    heads = np.zeros(8674, dtype="<u4")
    seen, timings = [], []
    cursor = 0
    for line in (folder / "read.txt").read_text(encoding="ascii").splitlines():
        high, query, prepare, read, rank, total, n, digest, *top = line.split()
        seq, qi = int(high), int(query)
        require(PREFIX < seq <= EVENTS and seq >= cursor and qi == len(seen) % 64, "invalid frontier")
        while cursor < seq:
            heads[versions[cursor, 0]] = cursor + 1
            cursor += 1
        require(hashlib.sha256(heads.tobytes()).hexdigest() == digest, "incomplete selector snapshot")
        live = heads.astype(np.int64)-1
        live[excluded[qi]] = -1
        live = live[live >= 0]
        live = live[versions[live, 1] != DELETE]
        ordered = live[np.argsort(-scores[qi, live], kind="stable")[:10]]
        require(int(n) == len(live) and list(map(int, top)) == ordered.tolist(), "wrong live packed top10")
        seen.append(seq)
        timings.append([float(prepare), float(read), float(rank), float(total)])
    require(len(set(seen)) >= 2, "no writer progress during queries")
    return {"frontiers": len(set(seen)), "min": seen[0], "max": seen[-1],
            **{name + "_us": distribution(values) for name, values in
               zip(("prepare", "read", "rank", "total"), np.array(timings).T, strict=True)}}


def journal(source, edits, raw, layers, native, binary, out):
    inputs = json.loads((edits / "prefix.json").read_bytes())["frozen"]
    require(all(sha(edits / name) == inputs[name] == value
                for name, value in LOCK["journal"]["frozen"].items()), "input event identity")
    require(sha(layers / "pq") == LOCK["models"]["pq"] and
            sha(layers / "arg" / "thq") == LOCK["arg"]["layers"]["thq"] and
            sha(native / "side64.bin") == LOCK["arg"]["side64"], "changed document codec")
    thresholds, base = [raw / INPUTS[k][0] for k in ("thresholds", "base")]
    require(sha(thresholds) == INPUTS["thresholds"][1] and sha(base) == INPUTS["base"][1], "producer")
    from r4_screen_inputs import read_collection
    _, _, _, skip = read_collection(source, "arg")
    require(all(len(s) == 1 for s in skip[:64]), "expected one suppressed UID")
    excluded = np.array([next(iter(s)) for s in skip[:64]], dtype="<u4")
    out.mkdir()
    with (out / "skip").open("xb") as file:
        excluded.tofile(file)
    prefix = out / "partial"
    live = out / "journal"
    steps = {}

    def execute(mode, path, expected=0):
        start = time.perf_counter()
        args = [binary, mode, path, thresholds, base, layers / "pq", edits / "events", source / "arg-query.f32", out / "skip"]
        with subprocess.Popen(args) as child:
            rss, disk = 0, 0
            process = psutil.Process(child.pid)
            while child.poll() is None:
                try:
                    memory = process.memory_info()
                    rss = max(rss, getattr(memory, "peak_wset", memory.rss))
                except psutil.NoSuchProcess:
                    break
                disk = max(disk, sum(p.stat().st_size for p in path.glob("*.dat")))
                time.sleep(0.005)
            require(child.wait() == expected, f"invalid exit {mode}: {child.returncode}")
        steps[mode] = {"process_us": elapsed(start), "peak_rss": rss, "sample_db_bytes": disk, "exit": expected}

    execute("init", prefix)
    execute("before", prefix, 21)
    execute("prior", prefix)
    execute("after", prefix, 22)
    execute("next", prefix)
    execute("cold", out / "cold")
    execute("run", live)
    batched = out / "batched"
    execute("batch", batched)
    full = out / "full"
    execute("full", full)
    require(sha(full / "dump") == sha(live / "dump") == LOCK["journal"]["dump"],
            "concurrent version drift")
    versions = verify(edits, layers, native, live)
    require(sha(batched / "dump") == sha(live / "dump"), "batched version drift")
    batches = np.loadtxt(batched / "batches.txt", ndmin=2)
    starts = np.arange(PREFIX, EVENTS, 32)
    require(batches.shape == (len(starts), 6) and np.array_equal(batches[:, 0], starts)
            and np.array_equal(batches[:, 1], np.minimum(starts+32, EVENTS)), "batch extent")
    ops = np.loadtxt(live / "ops.txt", ndmin=2)
    require(ops.shape == (EVENTS-PREFIX, 8) and np.array_equal(ops[:, 0], np.arange(PREFIX+1, EVENTS+1))
            and np.array_equal(ops[:, 1], versions[PREFIX:, 1]), "op coverage")
    reads = np.loadtxt(live / "read.txt", ndmin=2)
    require(len(reads) > 0 and reads.shape[1] == 4 and np.all(np.diff(reads[:, 0]) >= 0)
            and np.all(reads[:, 1] == 1 + (reads[:, 0] - PREFIX - 1) % FLUSH)
            and np.all(reads[:, 2] <= reads[:, 1]), "concurrent frontier")
    result = {"events": inputs["events"], "journal_sha": sha(live / "dump"), "binary": sha(binary),
              "steps": steps, "read_us": distribution(reads[:, -1]), "read_rows": distribution(reads[:, 2])}
    for op, name in [(INSERT, "insert"), (UPDATE, "replace"), (DELETE, "delete")]:
        group = ops[ops[:, 1] == op]
        result[name] = {key: distribution(group[:, j]) for j, key in
                        enumerate(("encoding_us", "commit_us", "readback_us", "visible_us", "logical_put_bytes"), 2)}
        require((group[:, 6] == (75 if op == DELETE else 235)).all(), "logical write mismatch")
        require((group[:, 7] >= group[:, 6]).all(), "no dirty-page telemetry")
        result[name]["dirty_bytes"] = distribution(group[:, 7])
        result[name]["precommit_dirty_per_put_byte"] = round(group[:, 7].sum()/group[:, 6].sum(), 3)
    result["full"] = concurrent(source, raw, layers, full, versions, excluded)
    result["db_files"] = {p.name: p.stat().st_size for p in live.glob("*.dat")}
    result["batch"] = {"commit_us": distribution(batches[:, 2]), "visible_us": distribution(batches[:, 3]),
                       "dirty_bytes": distribution(batches[:, 5]),
                       "precommit_dirty_per_put_byte": round(batches[:, 5].sum()/batches[:, 4].sum(), 3)}
    result["single_ratio"] = round(ops[:, 7].sum()/ops[:, 6].sum(), 3)
    result["cold"] = cold(source, raw, layers, native, out / "cold")
    require(result["db_files"] and steps["run"]["sample_db_bytes"], "missing physical size")
    return result


def verify(edits, layers, native, live):
    original = (layers / "arg" / "thq").read_bytes()
    side = (native / "side64.bin").read_bytes()
    with (edits / "events").open("rb") as src, (live / "dump").open("rb") as file:
        versions = []
        for _ in range(EVENTS):
            event = src.read(WIDTH)
            uid, op, *cells = HEADER.unpack_from(event)
            require(len(event) == WIDTH and file.read(HEADER.size) == event[:HEADER.size]
                    and file.read(32) == hashlib.sha256(event).digest(), "source or assignment drift")
            if op != DELETE:
                row = file.read(160)
                require(len(row) == 160, "truncated code")
                if op == INSERT:
                    require(row == original[uid*96:uid*96+96] + side[uid*64:uid*64+64],
                            "packed document identity")
            versions.append([uid, op, *cells])
        require(not src.read(1) and not file.read(1), "trailing bytes")
    return np.array(versions)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "edits", "raw", "layers", "native", "binary", "out"):
        parser.add_argument(key, type=Path)
    args = parser.parse_args()
    output = journal(**vars(args))
    receipt(args.out / "physical.json", output)
    print(json.dumps(output, indent=2))
