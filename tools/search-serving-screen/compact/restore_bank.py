"""Rebuild the removed Bank8 blobs without altering the frozen screen."""
import argparse
import json
from pathlib import Path
import numpy as np
from prepare_nf import sha, require
from prepare_screen import LIVE
import r4_transfer_controls as transfer


def run(cfg):
    frozen = json.loads(cfg.manifest.read_bytes())
    require(frozen["n"] == 1000000 and frozen["bits"] == 16, "not the DE screen")
    require(sha(cfg.docs) == frozen["docs_sha"], "wrong input")
    docs = np.memmap(cfg.docs, "<f4", "r").reshape(-1, 384)
    cfg.out.mkdir(exist_ok=False)
    seen = np.zeros(len(docs), np.int32)
    rows = []
    for head in frozen["seeds"]:
        name = Path(head["bank"]).name
        seed = Path(name).stem
        path = cfg.live / seed / "postings.npz"
        require(sha(path) == LIVE[seed][path.name], "postings")
        with np.load(path) as a:
            counts, occupied, order = a["counts"], a["occupied"], a["order"]
        addresses = np.empty(len(docs), "<u4")
        addresses[order] = np.repeat(occupied, counts)
        index = transfer.width.scale.build_index(addresses, 16)
        cells, bank, effective, members = transfer.multi.build_nested_prototypes(
            docs, addresses, index, 8)
        require(np.array_equal(cells, occupied) and
                np.array_equal(effective, np.minimum(8, counts)), "wrong groups")
        ids = members[members >= 0]
        require(len(ids) == len(np.unique(ids)) == effective.sum()-len(cells), "slot reuse")
        seen[ids] += 1
        dest = cfg.out / name
        with dest.open("xb") as f:
            for i in range(0, len(cells), 4096):
                keep = np.arange(8) < effective[i:i+4096, None]
                bank[:, i:i+4096].transpose(1, 0, 2)[keep].tofile(f)
        del bank
        digest = sha(dest)
        require(digest == frozen["hashes"][name], "changed Bank8")
        head["bank"] = dest.resolve().as_posix()
        rows.append(dict(name=name, means=len(cells), exemplars=len(ids),
                         size=dest.stat().st_size, sha=digest))
        print(rows[-1], flush=True)
    queries = cfg.live / "2026082701" / "queries.f32"
    require(sha(queries) == "abe14a8790bd488fc91b01b4b1d6ab664db1d2f2d69e67147ed8439f54c73191",
            "wrong full development split")
    frozen["queries"] = queries.resolve().as_posix()
    with (cfg.out / "index.json").open("x") as f:
        json.dump({k: frozen[k] for k in ("n", "queries", "seeds", "ivf")}, f, indent=2)
    with (cfg.out / "receipt.json").open("x") as f:
        json.dump(dict(script=sha(Path(__file__)), manifest=sha(cfg.manifest), seeds=rows,
                       uses=np.bincount(seen).tolist()), f, indent=2)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for arg in ("manifest", "docs", "live", "out"):
        p.add_argument(arg, type=Path)
    run(p.parse_args())
