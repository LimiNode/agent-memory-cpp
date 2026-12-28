"""Fixture-only federation: three stores, overlapping canonical identities."""
import argparse
import json
from pathlib import Path
import subprocess
import numpy as np
from binding import check, LOCKS
from layout_lab import record, run, dispose, fingerprint
from prepare_nf import require, sha
from prepare_screen import build_ivf, write_table, dump


def build(root, source, disjoint):
    import faiss
    faiss.omp_set_num_threads(1)
    rng = np.random.default_rng(20261221)
    # Unequal stores. Preserve one stable tie order. Only replicas overlap.
    ids = rng.permutation(3633)
    docs = np.fromfile(source["fp"], "<f4").reshape(-1,384)
    shards = []
    slices = ((0, 2650), (2650, 3330), (3330, 3633)) if disjoint else (
             (0, 2650), (2350, 3330), (3150, 3633))
    for i, (start, end) in enumerate(slices):
        folder = root/f"space-{i}"
        folder.mkdir(exist_ok=False)
        members = np.sort(ids[start:end])
        item = dict(members=members.tolist(), path=(folder/"fresh.mdbx").as_posix())
        metadata = dict(context=i, members=fingerprint(item["members"]), revision=1,
                        identity=LOCKS["nf"], policy="all-admitted", version=1)
        if i < 2:
            index = build_ivf(docs[members], (64, 32)[i])
            flat = write_table(folder, "ivf", index)
            flat["mean"] = dump(folder, "ivf.mean", index["mean"])
            item["ivf"] = flat
            metadata["index"] = {k: sha(Path(flat[k])) for k in ("order", "counts", "mean")}
        item["envelope"] = fingerprint(metadata)
        record(folder/"metadata.json", metadata)
        shards.append(item)
    return shards

def execute(args):
    root = args.out.resolve()
    root.mkdir(exist_ok=False)
    data = json.loads(args.cfg.read_bytes())
    check(data, "nf", LOCKS)
    shards = build(root, data, args.disjoint)
    job = dict(shards=shards, books=data["books"])
    create = run(args.exe, build=True, input=data, **job)
    read = dict(build=False, queries=data["queries"], **job)
    record(root/"request.json", read)
    dbs = [Path(s["path"]) for s in shards]
    hashes = [sha(db/"data.mdb") for db in dbs]
    stale = json.loads(json.dumps(read))
    stale["shards"][1]["envelope"] = "0"*64
    p = subprocess.run([args.exe], input=json.dumps(stale), text=True, capture_output=True,
                       encoding="utf-8", errors="replace", timeout=60)
    require(p.returncode == 1 and not p.stdout and "federation: stale fixture" in p.stderr,
            "stale generation")
    results = run(args.exe, **read)
    require(len(results["queries"]) == 323, "queries")
    record(root/"samples.json", results)
    record(root/"receipt.json", dict(binary=sha(args.exe), script=sha(Path(__file__)),
           request=sha(root/"request.json"), results=sha(root/"samples.json"),
           create=create, data=hashes, rejected_stale=True, disjoint=args.disjoint))
    for db, digest in zip(dbs, hashes, strict=True):
        dispose(db, digest)
    print("verified", len(shards), len(results["queries"]), results["process_with_report"]["peak_ws"])


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--disjoint", action="store_true", help="retain the first copy of each member")
    for k in ("exe", "cfg", "out"):
        p.add_argument(k, type=Path)
    execute(p.parse_args())
