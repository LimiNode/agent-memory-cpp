"""Build the frozen transfer inputs; do not train on the test questions."""
import argparse
import csv
from pathlib import Path

from prepare_nf import encode, require, sha


PIN = {
    "corpus.parquet": "243324b35f03d82bd6d98a5f575966876e86cad7ce16e5333a35b1b793dc4f45",
    "queries.parquet": "1c37956c5dc8b810b60302323c24d1a9e79e26411ba8f5ad9d0888642e2a9034",
    "test.tsv": "0864bb985e0ca2367ba217977e72004d549054b2b06666ed9d4825ac7c21284c",
}


def collection(root):
    import pyarrow.parquet as pq

    for name, digest in PIN.items():
        require(sha(root / name) == digest, name)
    corpus = pq.read_table(root / "corpus.parquet").to_pylist()
    rows = {r["_id"]: i for i, r in enumerate(corpus)}
    labels = {}
    with (root / "test.tsv").open(encoding="utf-8") as file:
        for record in csv.DictReader(file, delimiter="\t"):
            bucket = labels.setdefault(record["query-id"], {})
            row = rows[record["corpus-id"]]
            require(row not in bucket, "duplicate judgment")
            bucket[row] = int(record["score"])
    queries = sorted((r["_id"], r["text"]) for r in pq.read_table(
        root / "queries.parquet").to_pylist() if r["_id"] in labels)
    require(len(rows) == len(corpus) == 5183 and len(queries) == len(labels) == 300 and
            {i for i, _ in queries} == labels.keys() and all(max(y.values()) > 0 for y in labels.values()),
            "incomplete SciFact split")
    return ([(r["title"] + " " + r["text"]).strip() for r in corpus],
            [q for _, q in queries], [labels[i] for i, _ in queries])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("root", "model", "out"):
        parser.add_argument(key, type=Path)
    args = parser.parse_args()
    docs, queries, _ = collection(args.root)
    encode(args.model, args.out, PIN, (("queries", "query: ", queries), ("docs", "passage: ", docs)))
