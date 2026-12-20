"""Run one predeclared cell. Store the executable identity and check its result."""
import argparse
import json
from pathlib import Path
import subprocess
import hashlib

import numpy as np

from judge import read, rows, compare, summarize
from prepare_nf import require, sha
from prepare_screen import DE, LIVE, NF, NF_Q, check_order


def validate_inputs(root):
    path = root/"manifest.json"
    manifest = read(path)
    require(manifest["n"] > 0 and manifest["q"] > 0 and len(manifest["seeds"]) == 3,
            "incomplete manifest")
    nf = manifest["nf"]
    expected_query = NF_Q if nf else "8e69a8726595046af0851fb9a8fb037c3cb147a34f4d3077ae2b1b0aaca8bee8"
    require(manifest["q"] == (323 if nf else 32) and manifest["query_sha"] == expected_query and
            manifest["docs_sha"] == (NF if nf else DE), "wrong screen")
    expected = {"thresholds.f32", "lexical.bin"} if nf else {"queries.f32"}
    for label, item in zip(["ivf", *sorted(LIVE)], [manifest["ivf"], *manifest["seeds"]], strict=True):
        names = ["order", "counts", "mean"]
        if label != "ivf":
            names.append("bank")
        for field in names:
            file = label+"."+field
            require(Path(item[field]) == root/file, "misbound layout")
            expected.add(file)
    if nf:
        terms = json.dumps(manifest["lexical"], sort_keys=True, separators=(",",":")).encode()
        require(hashlib.sha256(terms).hexdigest() ==
                "77efec3635e1a990e9fd5d4f3f04cdb47bc10d5ca059a0996a8cfa448ca73ece" and
                manifest["hashes"]["lexical.bin"] ==
                "406cc3dd48b363dbc9267b624b15dfddc3aea4e301f7c4210b5cbd3806b9a6b3",
                "wrong lexical inputs")
        require(manifest["prefix_sha"] == NF and Path(manifest["thresholds"]) == root/"thresholds.f32"
                and manifest["n"] == 3633, "different transfer fixture")
    else:
        check_order(manifest["ordinals"])
    require(set(manifest["hashes"]) == expected, "missing or extra layout")
    for name, digest in manifest["hashes"].items():
        require(Path(name).name == name and sha(root/name) == digest, "changed input: " + name)
    require(sha(Path(manifest["queries"])) == manifest["query_sha"], "changed query file")
    return sha(path)


def verify(root):
    digest = validate_inputs(root)
    manifest = read(root/"manifest.json")
    require(sha(Path(manifest["docs"])) == manifest["docs_sha"], "wrong corpus bytes")
    docs = np.memmap(manifest["docs"], "<f4", "r", shape=(manifest["n"],384))
    require(hashlib.sha256(docs).hexdigest() == manifest["prefix_sha"], "wrong input population")
    if not manifest["nf"]:
        require(sha(Path(manifest["codes"])) ==
                "0a0c825720bccef97a0fd1af5c7727671b5e0a79be09b643e0fcb558236e2b70",
                "wrong THQ rows")
        require(sha(Path(manifest["thresholds"])) ==
                "ceaa7ed312525bfa81a96b9f53aa79fb7f210387eb190a752051165dbdbd37a4",
                "wrong THQ thresholds")
    if manifest["n"] == 1000000:
        for item, seed in zip(manifest["seeds"], sorted(LIVE), strict=True):
            for key, name in (("scale", "scale.f32"), ("coarse", "coarse.i8"), ("fine", "ff32.u8")):
                require(sha(Path(item[key])) == LIVE[seed][name], "wrong full-scale route")
    return digest


def dump(path, result):
    with path.open("x", encoding="utf-8") as f:
        print(json.dumps(result, sort_keys=True, allow_nan=False), file=f)


def run(exe, plan, args):
    raw = Path(plan["output"])
    root = Path(plan["input"])
    require(not raw.exists() and raw.parent.exists(), "result already present or missing parent")
    receipt = dict(manifest=verify(root), exe=sha(exe), runner=sha(Path(__file__)))
    if "test_b_queries" in plan:
        receipt["test_b_queries"] = sha(Path(plan["test_b_queries"]))
        require("held_queries" not in plan and receipt["test_b_queries"] ==
                "2d2f9bb83fea9060a5f4c8775aede76ab1023fbd2e54ce93f3046bcbba20a97d",
                "different out-of-sample queries")
    if "held_queries" in plan:
        receipt["held_queries"] = sha(Path(plan["held_queries"]))
        require(receipt["held_queries"] ==
                "abe14a8790bd488fc91b01b4b1d6ab664db1d2f2d69e67147ed8439f54c73191",
                "different verification queries")
    for path in (args.baseline, args.matched):
        if path:
            ref = read(path)
            require(ref["parameters"]["input"] == plan["input"] and
                    ref["parameters"].get("held_queries") == plan.get("held_queries") and
                    ref["parameters"].get("test_b_queries") == plan.get("test_b_queries") and
                    ref["parameters"].get("eligible") == plan.get("eligible") and
                    ref["population"] == read(root/"manifest.json")["n"], "wrong comparison")
    if plan["action"] != "build" and plan["database"]:
        build = read(args.built)
        require(build["parameters"]["action"] == "build" and
                all(plan.get(k) == build["parameters"].get(k)
                    for k in ("input","database","block","page","lsq")), "no completed import")
    subprocess.run([exe, "-"], text=True, input=json.dumps(plan), check=True)
    require(read(raw)["parameters"] == plan, "request mismatch")
    receipt["raw"] = sha(raw)
    if plan["action"] == "run":
        result = summarize(raw, args.baseline, None)
        if args.matched:
            other = rows(read(args.matched))
            data = rows(read(raw))
            require(data.keys() <= other.keys(), "missing RAM counterpart")
            compare(data, other)
            receipt["matched"] = sha(args.matched)
        if plan.get("writer"):
            require(all(any(r["writer_commits"] > 0 for r in samples)
                        for samples in rows(read(raw)).values()), "no concurrent commit")
        dump(raw.with_suffix(".stats.json"), result)
    dump(raw.with_suffix(".receipt.json"), receipt)
    print(raw.name, receipt["raw"])


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("exe", type=Path)
    p.add_argument("request", type=Path)
    p.add_argument("--baseline", type=Path)
    p.add_argument("--matched", type=Path)
    p.add_argument("--built", type=Path)
    params = p.parse_args()
    run(params.exe, read(params.request), params)
