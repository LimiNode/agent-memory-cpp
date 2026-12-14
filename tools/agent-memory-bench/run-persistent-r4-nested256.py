#!/usr/bin/env python3
"""Run the bounded, hash-pinned persistent compact INT8/THQ characterization."""

import argparse
import csv
import hashlib
import io
import json
from pathlib import Path
import subprocess


MANIFEST_SHA = "7fc86a7a76bab86080b51bd4cb941e3a51c921174a733919a157fe2e5b329bbd"


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fixture", type=Path, required=True)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--database-directory", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    fixture = args.fixture.resolve(strict=True)
    binary = args.binary.resolve(strict=True)
    manifest_path = fixture / "manifest.json"
    if sha(manifest_path) != MANIFEST_SHA:
        raise ValueError("unexpected compact cohort manifest")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    for name, binding in manifest["outputs"].items():
        path = fixture / name
        if path.stat().st_size != binding["bytes"] or sha(path) != binding["sha256"]:
            raise ValueError(f"compact cohort hash/size mismatch: {name}")
    args.database_directory.mkdir()
    args.output.mkdir()
    database = args.database_directory.resolve()

    def run(mode, *more):
        return subprocess.run([str(binary), mode, str(database), str(fixture), *more],
                              text=True, capture_output=True, check=True).stdout

    route = run("build-real").strip()
    if len(bytes.fromhex(route)) != 32:
        raise ValueError("wrong builder route digest")
    raw = run("query-real", route)
    csv_path = args.output / "rows.csv"
    with csv_path.open("x", encoding="utf-8", newline="") as stream:
        stream.write(raw)
    table = list(csv.DictReader(io.StringIO(raw)))
    if [(int(r["query"]), int(r["shortlist"])) for r in table] != [(q, n) for q in range(2) for n in (0, 16, 32, 64, 256)]:
        raise ValueError("missing real cohort arm or query")
    oracle = json.loads((fixture / "exhaustive-oracles.json").read_text(encoding="utf-8"))["queries"]
    metrics = []
    for q in range(2):
        direct = list(map(int, table[q * 5]["leader_ids"].split()))
        exhaustive = {1 + i for i in oracle[q]["built_int8_expected"]["source_ordinals"][:10]}
        for row in table[q * 5:(q + 1) * 5]:
            ids = list(map(int, row["leader_ids"].split()))
            if len(ids) != 10 or len(set(ids)) != 10 or row["posting_visits"] != table[q * 5]["posting_visits"]:
                raise ValueError("invalid matched candidate results")
            metrics.append({"query": q, "shortlist": int(row["shortlist"]),
                            "direct_survival": len(set(ids) & set(direct)),
                            "exhaustive_int8_top10_overlap": len(set(ids) & exhaustive)})
    receipt = {"fixture_manifest_sha256": MANIFEST_SHA, "binary_sha256": sha(binary), "routing_identity": route,
               "csv_sha256": sha(csv_path), "mdbx_file_bytes": (database / "r4.mdbx").stat().st_size,
               "result": "CHARACTERIZATION_ONLY", "semantic_quality_eligible_queries": 0,
               "limitations": ["two exposed-complement queries, not independent holdout",
                               "fixture bindings are not real canonical authority/source admission",
                               "one wall-clock observation per cell; not a latency conclusion",
                               "record bytes are logical work, not physical IO"],
               "metrics": metrics}
    (args.output / "receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(receipt, indent=2))


if __name__ == "__main__":
    main()
