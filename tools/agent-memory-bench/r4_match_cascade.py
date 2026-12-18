"""Direct and filtered C++ scorers on complete DE routing windows. Quality only."""
import argparse
import itertools
import json
from pathlib import Path
import subprocess

import numpy as np
from threadpoolctl import threadpool_limits

from r4_match_codes import windows
from r4_match_quality import FLAT, graded, loss, survival
from r4_match_windows import DEPTHS, HISTORICAL, order
from r4_matched_k1 import FAMILIES, frozen
from r4_matched_sweep import PIN, controls
from r4_reconstruct_heads import CORPUS
from r4_screen_inputs import require, sha
from r4_screen_verify_codecs import normalized, pq_vectors, thq_cost

DEPTH = (0, *DEPTHS)
ARMS = ("fp", "pq", "lsq32")
FIXED = {"legacy": "legacy", "rebuilt-k1-fp32-fp32": "rebuilt",
         "spherical-k1-fp32-fp32": "spherical"}


def routes(args):
    bits = args.bits
    legacy = args.raw / "legacy/r4-fused-candidate-materialization-raw/candidate-fused-flat.bin"
    proto = args.work / "prototype-1"
    before, saved = proto/"candidate.bin", proto/"comparison.npz"
    require(sha(legacy) == HISTORICAL and sha(before) ==
            "01b05351d440bccbe6a396823a8ae58414bc2c06c5407188547d44c1a44cf737" and
            sha(saved) == "b584a5290b03440690fdc72d74ffdeba14ee074051e55df721ed318b273ec2bc",
            "baseline lineage")
    with np.load(saved) as z:
        yield "prototype", np.fromfile(before, "<i4").reshape(305, 5000)[z["matched"]], sha(before)
    yield "legacy", np.memmap(legacy, "<u4", mode="r").reshape(152, 5000, 37)[:, :, 0], HISTORICAL
    for family, coarse, fine in itertools.product(FAMILIES, ("fp32", "thq", "tqpq"),
                                                   ("fp32", "fp16", "int8")):
        label = f"k1-{coarse}-{fine}"
        path = args.work / "rebuilt" / f"{family}-{bits}-{label}.npz"
        evidence = json.loads(path.with_suffix(".json").read_bytes())
        require(evidence["family"] == family and evidence["label"] == label and
                evidence["corpus"] == CORPUS and evidence["controls"] == PIN and
                evidence["bits"] == bits and evidence["sha256"] == sha(path), "K1 provenance")
        with np.load(path) as z:
            yield family+"-"+label, [z[f"q{i}"] for i in range(152)], evidence["sha256"]


def encode(args, q, merged):
    root, dest = args.raw, args.out
    offsets = np.cumsum([0]+[len(v) for v in merged])
    require(len(merged) == 152 and np.max(np.diff(offsets)) <= 131072, "union shape")
    dest.mkdir()
    offsets.astype("<u4").tofile(dest / "offsets")
    np.concatenate(merged).astype("<u4").tofile(dest / "slots")
    q.tofile(dest / "queries")
    payload = frozen(root, "tq").read_bytes()
    base, thresholds = frozen(root, "base"), frozen(root, "thresholds")
    require(payload[-399360:-393216] == base.read_bytes(), "base")
    (dest/"pq").write_bytes(payload[-393216:])
    common = root / "legacy/canonical-thq4-table-v1/thq4-document-codes.u8"
    pq = args.work / "full-side-1/side64.bin"
    additive = root / "legacy/flat-finalist-materialization-v2/lsq32.payload.bin"
    require(sha(common) == "0a0c825720bccef97a0fd1af5c7727671b5e0a79be09b643e0fcb558236e2b70"
            and sha(pq) == "bb614ddc9db3ff6a84c001a7faa139bbb9f3e9638a02f56619a3d939142bf391"
            and sha(additive) == FLAT["lsq32"], "row drift")
    result = dest/"scores"
    subprocess.run([args.binary, "--score-union", dest, thresholds, base, dest/"pq",
                    common, pq, additive, result], check=True)
    require(result.stat().st_size == 20*offsets[-1], "incomplete native scores")
    return common, pq, additive

def inverse(args, paths, queries, combined):
    common, pq, lsq = paths
    base = np.memmap(common, "u1", mode="r").reshape(-1, 96)
    sides = np.memmap(pq, "u1", mode="r").reshape(-1, 64)
    lsq = np.memmap(lsq, "u1", mode="r")
    require(np.array_equal(lsq[20:4000020].view("<u4"), np.arange(1000000)), "LSQ ordinals")
    codes = lsq[4000020:36000020].reshape(-1, 32)
    books = lsq[36000020:48582932].view("<f4").reshape(32, 256, 384)
    tables = lsq[48582932:48589076].view("<f4").reshape(384, 4)
    norms = lsq[48589076:].view("<f4")
    thresholds = np.fromfile(frozen(args.raw, "thresholds"), "<f4").reshape(384, 3)
    with (args.out/"scores").open("rb") as file:
        for i, ids in enumerate(combined):
            n, q = len(ids), queries[i]
            cost = -np.fromfile(file, "<f4", n)
            side = [np.fromfile(file, "<f8", n) for _ in range(2)]
            require(all(len(s) == n and np.isfinite(s).all() for s in (cost, *side)), "native shape")
            peak = np.zeros(2)
            query = q.astype("f8")
            query /= np.linalg.norm(query)
            for lo in range(0, n, 4096):
                batch = slice(lo, lo+4096)
                subset = ids[batch]
                levels = ((base[subset, :, None] >> np.arange(0, 8, 2, dtype="u1")) & 3).reshape(-1, 384)
                require(np.array_equal(thq_cost(levels, q, thresholds), cost[batch]), "THQ drift")
                x = tables[np.arange(384), levels]
                decoded, length, _ = pq_vectors(x, sides[subset], args.out)
                approx = x.astype("f8")
                for j, book in enumerate(books):
                    approx += book[codes[subset, j]]
                controls = (normalized(decoded, length), normalized(approx, norms[subset]))
                for j, rows in enumerate(controls):
                    peak[j] = max(peak[j], np.max(abs(rows @ query-side[j][batch])))
            require(np.all(peak < 1e-10), f"scoring drift {peak}")
            yield cost, side, peak


def top10(keys, pos, scores):
    return order(keys[pos], scores[pos])[:10]


def checked(ids):
    require(ids.ndim == 1 and np.issubdtype(ids.dtype, np.integer) and 5000 <= len(ids) <= 65536
            and ids.min() >= 0 and ids.max() < 1_000_000 and len(np.unique(ids)) == len(ids), "route shape")
    return ids.astype("<u4")


def run(args):
    docs, queries, teacher, positive = controls(args.raw)
    batch, source = {}, {}
    for key, route, digest in routes(args):
        require(key not in batch and len(route) == len(queries), "duplicate or missing route")
        batch[key] = [checked(ids) for ids in route]
        source[key] = digest
    require(len(batch) == 20, "composition count")
    combined = [np.unique(np.concatenate(group)) for group in zip(*batch.values(), strict=True)]
    _, sealed = windows(args.work/"windows-1", "de")
    paths = encode(args, queries, combined)
    stats = inverse(args, paths, queries, combined)
    high = np.zeros(2)
    rankings = {(key, cut, arm): [] for key in batch for cut in DEPTH for arm in ARMS}
    for i, (keys, (cost, sides, peak)) in enumerate(zip(combined, stats, strict=True)):
        high = np.maximum(peak, high)
        x = docs[keys].astype("f8") @ queries[i]
        for tag, route in batch.items():
            pos = np.searchsorted(keys, route[i])
            require(np.array_equal(keys[pos], route[i]), "wrong ordinals")
            keep = pos[np.lexsort((keys[pos], -cost[pos]))[:512]]
            if tag == "legacy" or (args.bits == 16 and tag in FIXED):
                require(np.array_equal(keys[keep], sealed[FIXED[tag]+"_ids"][i]), "changed filter")
            for cutoff in DEPTH:
                selected = keep[:cutoff] if cutoff else pos
                for arm, scores in zip(ARMS, (x, *sides), strict=True):
                    rankings[tag, cutoff, arm].append(top10(keys, selected, scores))
        if i % 16 == 0:
            print(i, high, flush=True)
    exact = graded(teacher, positive)
    metrics, arrays = {}, {}
    for (tag, cut, arm), leaders in rankings.items():
        ids = np.stack(leaders)
        arrays[f"{tag}/{cut}/{arm}"] = ids
        fp = np.stack(rankings[tag, cut, "fp"])
        values = graded(ids, positive)
        metrics.setdefault(tag, {}).setdefault(cut, {})[arm] = dict(
            survival=float(survival(ids, teacher).mean()), ndcg=float(values.mean()),
            paired=loss(graded(fp, positive), values), total=loss(exact, values))
    ranked = args.out / "rankings.npz"
    with ranked.open("xb") as file:
        np.savez(file, **arrays)
    record = dict(source=source, bits=args.bits, runner=sha(Path(__file__)), binary=sha(args.binary),
                  exact=float(exact.mean()), comparisons=len(rankings)*len(exact),
                  requests=sum(map(len, combined)), peak=high.tolist(), results=metrics,
                  files={f: sha(args.out/f) for f in ("slots", "offsets", "scores", ranked.name)})
    with (args.out/"summary.json").open("x", encoding="utf-8") as file:
        json.dump(record, file, indent=2, allow_nan=False)
    print(record["comparisons"], record["requests"], record["peak"])


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--bits", type=int, choices=(16, 18), default=16)
    for k in ("raw", "work", "binary", "out"):
        cli.add_argument(k, type=Path)
    with threadpool_limits(4):
        run(cli.parse_args())
