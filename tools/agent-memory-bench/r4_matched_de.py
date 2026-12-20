#!/usr/bin/env python3
"""Replay canonical fused A8192 through the same screen scorers, without fitting."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess

import numpy as np

from r4_matched_oracle import ARMS, check_scores
from r4_screen_build import load
from r4_screen_layers import INPUTS, dump, require, sha


POOL = {
    "offsets_8192": "0aef061b46d2f5c76f93a55f13e5ca3e6c66118b8e8092df80cccae4bc7a9a23",
    "ids_8192": "e4f3272ba4aaefe88e92deaac84603bf696173d7702792407b34bb44f3a0250f",
    "offsets_16384": "535b24fbf5902fea49037a7d105c455ceef63ea7862066937c4e643d372c0e1d",
    "ids_16384": "9f28d47284bdb87a0cf6e7568972e4a99082468094315d86d39274689c03fa3c",
    "teachers": "bbb2e1b0010cf57eace33251d6844528eac54e9d699f8a9210c1128685e8594d",
    "held": "c030da5215737ee5d14267811d88cfe247e593da9aa3f0ef57248feba91ac4bf"
}
FLAT = {
    "lsq32": ("flat-finalist-materialization-v2/lsq32.payload.bin", 32,
              "04d4a744788e5789ad4e92f3a15122f8b2ce48d3ad82e5744e8c64ccc2645698"),
    "lsq48": ("flat-finalist-materialization-v2/lsq48.payload.bin", 48,
              "7c17a0c6a630ff86d01fe1fa3b24467bd4861b94c1d9d4ffa6cf2e328989f5b8"),
    "plsq4": ("flat-plsq8x4-materialization-v2/plsq8x4.payload.bin", 32,
              "ee1ae0ded176302f16f7c32e7b5fd4cd5abe5c7bf7371c0644799af3f8ccdb9f"),
    "plsq6": ("flat-plsq-materialization-v2/plsq8x6.payload.bin", 48,
              "6b93e7a33a4f789ab570c4c6c4fa95725f593418f13c3e651aaaaa87a3701387"),
}
QUERY = "abe14a8790bd488fc91b01b4b1d6ab664db1d2f2d69e67147ed8439f54c73191"
CORPUS = "d4f67ebe91faa159eaaeb7884281ad0d0057c27cdb67c4007f260c6442636007"
BASE = "0a0c825720bccef97a0fd1af5c7727671b5e0a79be09b643e0fcb558236e2b70"
LISTS = "66b7d21e11be91b6db79a979a905ff8bb23e25c098d0b1d2c84b14a2ec2caa85"


def verified(path, digest):
    require(sha(path) == digest, f"source mismatch: {path.name}")
    return path


def digest(a):
    return hashlib.sha256(np.ascontiguousarray(a)).hexdigest()


def pinned(path):
    with np.load(path) as a:
        require(sorted(a.files) == sorted(POOL), "wrong candidate payload")
        pools = dict(a)
    expected = {"teachers": ("<i8", (152, 10)), "held": ("<i8", (152,)),
                "ids_8192": ("<i4", (762082,)), "ids_16384": ("<i4", (762100,)),
                "offsets_8192": ("<i8", (153,)), "offsets_16384": ("<i8", (153,))}
    for name, (dtype, shape) in expected.items():
        array = pools[name]
        require(array.dtype == dtype and array.shape == shape and digest(array) == POOL[name],
                f"wrong candidate stream: {name}")
    return pools


def select(args, pools, native, legacy):
    root, layer = args.out, args.out / "pool"
    layer.mkdir()
    dump(root / "offsets", pools["offsets_8192"].astype("<u4"))
    dump(root / "ids", pools["ids_8192"].astype("<u4"))
    queries = np.fromfile(native / "e5/evaluation-query-vectors.f32", "<f4").reshape(305, 384)
    require(digest(queries[pools["held"]]) == QUERY, "wrong queries")
    dump(layer / "queries", queries[pools["held"]])
    base = verified(legacy / "canonical-thq4-table-v1/thq4-document-codes.u8", BASE)
    subprocess.run([args.exe, "--filter", args.artifacts, root], check=True)
    records = np.loadtxt(root / "selection.txt")
    require(records.shape == (152, 131) and np.array_equal(records[:, 0], np.arange(152)),
            "incomplete selection")
    ids = records[:, 3:].astype("<u4")
    require(np.array_equal(ids, records[:, 3:]) and ids.max() < 1_000_000, "bad id")
    path = legacy / "fidelity-heavy-batch-v1/native-matched-finalist-serving-v2/lsq32.native.jsonl"
    rows = [json.loads(line) for line in verified(path, LISTS).read_text().splitlines()]
    require([r["query"] for r in rows] == list(range(152)), "bad historical coverage")
    previous = np.array([r["thq4_top128_ids"] for r in rows])
    print("equal ranks, sets", int((ids == previous).sum()),
          int(np.all(np.sort(ids) == np.sort(previous), axis=1).sum()), flush=True)
    require(np.array_equal(ids, previous), "historical Top128 order differs")
    kept, ranks = np.unique(ids, return_inverse=True)
    dump(layer / "count", np.array([len(kept)], dtype="<u4"))
    dump(layer / "ranks", ranks.astype("<u4"))
    dump(layer / "docs", np.memmap(verified(native / "e5/evaluation-document-vectors.f32", CORPUS),
                                  "<f4", "r").reshape(-1, 384)[kept])
    codes = np.memmap(base, "u1", "r").reshape(-1, 96)[kept]
    dump(layer / "thq", codes)
    return kept


def sides(legacy, root, kept):
    source = load("audit-packed-tq-routed").load_payload(legacy.parent / INPUTS["tq"][0])
    require(np.array_equal(source["ids"], kept), "historical TQ selected population differs")
    dump(root / "pool/historical-side", np.column_stack((
        source["signs"], source["scales"][:, None].view("u1"), source["pq"],
        source["final_norms"][:, None].view("u1"))))
    # Same width is not model identity. The flat LSQ codes and the screen's
    # freshly encoded rows use different codebooks; never mix the two.
    for name, (path, width, identity) in FLAT.items():
        raw = np.memmap(verified(legacy / path, identity), "u1", "r")
        if name.startswith("lsq"):
            require(bytes(raw[:7]) == b"AMLSQ01" and
                    np.array_equal(raw[20:4000020].view("<i4"), np.arange(1000000)), "LSQ IDs")
            start = 4000020
            books = start + width * 1000000
            centers = books + width * 256 * 384 * 4
            norms = centers + 6144
            stop = norms + 4000000
        else:
            require(bytes(raw[:8]) == b"AMPLSQF1", "PLSQ header")
            start = 24
            norms = start + width * 1000000
            centers = norms + 4000000
            books = centers + 6144
            stop = books + width * 256 * 48 * 4
        require(stop == len(raw) and digest(raw[centers:centers+6144]) == INPUTS["base"][1],
                "different centroid table or extent")
        dump(root / name, raw[books:centers if name.startswith("lsq") else stop])
        saved = raw[norms:norms+4000000].view("<f4")[kept]
        require(np.all(np.isfinite(saved) & (saved > 0)), "invalid historic norm")
        codes = raw[start:start+width*1000000].reshape(-1, width)[kept]
        dump(root / "pool" / name, np.column_stack((codes, saved[:, None].view("u1"))))

    rslm = legacy / "rslm1-faithful-closure-v1"
    evidence = json.loads(verified(rslm / "materialization.receipt.json",
                                  "3c64494f57dfa04f082bdecfee4cabcaadc8bc8beb601c44b9edce759f59f2e9").read_bytes())
    all_ids = np.fromfile(verified(rslm / "candidate.ids.i4", evidence["candidate_ids_sha256"]), "<i4")
    selected = np.searchsorted(all_ids, kept)
    require(np.all(selected < len(all_ids)) and np.array_equal(all_ids[selected], kept),
            "RSLM1 missing selected ids")
    model = evidence["models"]["1"]
    pieces = []
    for field, role, width in (("symbols.u8", "symbols", 48), ("inner-scale.u16", "inner_scale", 2),
                               ("outer-scale.u16", "outer_scale", 2)):
        path = verified(rslm / ("rslm1." + field), model[role + "_sha256"])
        pieces.append(np.memmap(path, "u1", "r").reshape(-1, width)[selected])
    dump(root / "pool/rslm1", np.column_stack(pieces))


def grades(native, held):
    root = native / "e5"
    doc = verified(root / "evaluation-document-ids.jsonl",
                   "4496b62e6243a90d1b64cc97c7eb12239b397f71ddcf743ad18fa82b3dcf832c")
    query = verified(root / "evaluation-query-ids.jsonl",
                     "1a90547e872da84cd29d9eb02940813ae0471d914d5060ff100ad010f016d385")
    qrels = verified(root / "evaluation-qrels.tsv",
                     "5b3d22a491558ae0955a7a968c4fec9974ddc463cb5f83fc67334cbfc87ab071")
    wanted = [json.loads(line)["id"] for line in query.read_text(encoding="utf-8").splitlines()]
    with doc.open(encoding="utf-8") as stream:
        index = {json.loads(line)["id"]: i for i, line in enumerate(stream)}
    labels = {q: {} for q in wanted}
    for line in qrels.read_text(encoding="utf-8").splitlines():
        q, _, d, grade = line.split()
        labels[q][index[d]] = int(grade)
    return [labels[wanted[i]] for i in held]


def quality(ids, labels):
    discount = 1.0 / np.log2(np.arange(2, 12))
    samples = []
    for row, relevant in zip(ids, labels, strict=True):
        grades = np.array([relevant.get(k, 0) for k in row])
        ideal = sorted(relevant.values(), reverse=True)[:10]
        norm = sum((2.**g - 1) * d for g, d in zip(ideal, discount))
        rr = next((1.0 / j for j, g in enumerate(grades, 1) if g > 0), 0.)
        samples.append([np.dot(2.**grades - 1, discount) / norm if norm else 0., rr])
    return np.array(samples)


def distribution(delta):
    return {"mean": float(delta.mean()), "worse": int((delta < -1e-12).sum()),
            "better": int((delta > 1e-12).sum()), "loss_at_least_0.1": int((delta <= -0.1).sum()),
            "worst": int(np.argmin(delta)), "min": float(np.min(delta)),
            "p05": float(np.percentile(delta, 5))}


def decode(path, kept, ids):
    native = np.fromfile(path.with_name("scores.f64"), "<f8").reshape(152, len(ARMS), 128)
    methods = {}
    timings, results, preparation = {}, {}, []
    for line in path.read_text().splitlines():
        arm, number, *fields = line.split()
        i = int(number)
        require(0 <= i < 152 and arm in (*ARMS, "P"), "unknown query or scorer")
        if arm == "P":
            require(i == len(preparation) and len(fields) == 9 and
                    all(0 <= float(value) < np.inf for value in fields), "bad preparation samples")
            preparation.append(list(map(float, fields)))
            continue
        require(len(fields) == 22, "wrong timing row width")
        trial = int(fields[0])
        require(0 <= trial < 9 and 0 <= float(fields[1]) < np.inf, "bad timing")
        slots = np.array(fields[2::2], dtype=int)
        require(len(set(slots)) == len(slots) == 10 and 0 <= slots.min() and
                slots.max() < len(kept), "bad winner slots")
        scores = np.asarray(fields[3::2], float)
        actual = kept[slots]
        require(set(actual).issubset(ids[i]) and np.isfinite(scores).all() and
                np.array_equal(np.lexsort((actual, -scores)), np.arange(10)), "bad ranked list")
        if trial == 0:
            all_scores = native[i, ARMS.index(arm)]
            expected = np.lexsort((ids[i], -all_scores))[:10]
            require(np.array_equal(ids[i][expected], actual) and
                    np.array_equal(all_scores[expected], scores), "reported winners differ")
        require((arm, i, trial) not in methods, "duplicate timing row")
        methods[arm, i, trial] = fields
        if trial == 0:
            results.setdefault(arm, []).append(actual)
            timings.setdefault(arm, []).append([])
        require(len(results[arm]) == i + 1 and len(timings[arm][i]) == trial and
                methods[arm, i, 0][2:] == fields[2:], "non-reproducible query")
        timings[arm][i].append(float(fields[1]))
    require(len(preparation) == 152 and len(methods) == len(ARMS)*152*9 and
            set(results) == set(ARMS) and all(np.shape(t) == (152, 9) for t in timings.values()),
            "incomplete measurement grid")
    return results, timings, np.asarray(preparation)


def hits(reference, result):
    return np.array([len(set(a).intersection(b)) for a, b in zip(reference, result, strict=True)])


def summarize(args, native, pools):
    root, teachers = args.out, pools["teachers"]
    matrix = np.loadtxt(root / "selection.txt")
    ids = matrix[:, 3:].astype("<u4")
    kept = np.unique(ids)
    results, times, prep = decode(root / "matched.txt", kept, ids)
    parity = check_scores(root, args.artifacts, kept, ids, results)
    times_filter = matrix[:, 1:3]
    require(np.isfinite(times_filter).all() and (times_filter >= 0).all(), "invalid ADC timing")
    labels = grades(native, pools["held"])
    exact = quality(teachers, labels)
    ref = quality(results["fp"], labels)
    routed = hits(teachers, np.split(pools["ids_8192"], pools["offsets_8192"][1:-1]))
    shortlisted = hits(teachers, ids)
    require(routed.sum() == 1509 and np.all(routed >= shortlisted), "incorrect attribution")
    report = {"scope": "A8192 canonical THQ4 to top128; historical DE-1M, 76+76",
              "production_activation": False, "executable": sha(args.exe),
              "parity": parity, "runner": sha(Path(__file__)),
              "native_sources": {p.name: sha(p) for p in (Path(__file__).with_name("r4_matched_oracle.py"),
                  Path(__file__).parents[1] / "r4-composition-screen/main.cpp")},
              "raw": {name: sha(root / name) for name in ("selection.txt", "matched.txt",
                      "scores.f64", "historical-pq.f64", "side64.bin")},
              "filter_prepare_score_us": np.percentile(times_filter, [50, 95], axis=0).tolist(),
              "pool_digests": POOL, "flat": FLAT, "shortlists": digest(ids), "unique": len(kept),
              "exact": exact.mean(axis=0).tolist(), "route_losses": int(1520 - routed.sum()),
              "thq_losses": int((routed - shortlisted).sum()), "arms": {}}
    raw = {"exact": exact, "route_hits": routed, "thq_hits": shortlisted, "prep": prep}
    costs = {"pq": (1,), "tq": (3, 4), "lsq32": (2,), "lsq48": (3, 6), "plsq4": (3, 7),
             "plsq6": (3, 8), "rslm1": (3, 5), "rslm1cos": (5,), "thq": (0,)}
    for arm, top in results.items():
        scores = quality(top, labels)
        retained = hits(teachers, top)
        require(np.all(retained <= shortlisted), "unattributable teacher recovery")
        raw[arm] = np.column_stack((retained, scores, top, times[arm]))
        pacing = np.median(np.asarray(times[arm])[:, 1:], axis=1)
        prepare = prep[:, costs.get(arm, ())].sum(axis=1)
        report["arms"][arm] = {
            "configuration": scores[:76].mean(axis=0).tolist(),
            "hits_internal": int(retained[76:].sum()), "hits_configuration": int(retained[:76].sum()),
            "teacher": int(retained.sum()), "overlap_local_fp": int(hits(results["fp"], top).sum()),
            "final_losses": int((shortlisted-retained).sum()),
            "final_loss_hist": np.bincount(shortlisted-retained, minlength=11).tolist(),
            "quality": scores.mean(axis=0).tolist(), "internal": scores[76:].mean(axis=0).tolist(),
            "ndcg_vs_exact": distribution(scores[:, 0]-exact[:, 0]),
            "mrr_vs_exact": distribution(scores[:, 1]-exact[:, 1]),
            "ndcg_vs_matched": distribution(scores[:, 0]-ref[:, 0]),
            "mrr_vs_matched": distribution(scores[:, 1]-ref[:, 1]),
            "prepare_us": np.percentile(prepare, [50, 95]).tolist(),
            "gather_score_top10_us": np.percentile(pacing, [50, 95]).tolist(),
            "combined_us": np.percentile(prepare + pacing, [50, 95]).tolist()}
    np.savez(root / "per-query.npz", **raw)
    report["raw"]["per-query.npz"] = sha(root / "per-query.npz")
    report["layers"] = {p.name: sha(p) for p in (root / "pool").iterdir()}
    (root / "matched.json").write_text(json.dumps(report, indent=2, allow_nan=False) + "\n")


def run(args):
    legacy = args.artifacts / "legacy"
    native = args.artifacts / "legacy-tmp/native-ann-confirmation-v1/de-1m"
    pools = pinned(args.candidates)
    args.out.mkdir(parents=True, exist_ok=False)
    for role in ("base", "thresholds", "tq"):
        verified(args.artifacts / INPUTS[role][0], INPUTS[role][1])
    model = (args.artifacts / INPUTS["tq"][0]).read_bytes()[-399360:]
    require(model[:6144] == (args.artifacts / INPUTS["base"][0]).read_bytes(), "TQ base")
    dump(args.out / "pq", np.frombuffer(model[6144:], dtype="<f4"))
    kept = select(args, pools, native, legacy)
    sides(legacy, args.out, kept)
    subprocess.run([args.exe, "--matched", args.artifacts, args.out], check=True)
    summarize(args, native, pools)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("artifacts", "exe", "candidates", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    run(parser.parse_args())
