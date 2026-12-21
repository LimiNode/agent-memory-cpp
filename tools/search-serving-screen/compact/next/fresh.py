"""Pin public inputs before measuring a fresh transfer. No remote code."""
import argparse
import csv
import hashlib
from pathlib import Path

from check_overlap import normalize
from layout_lab import record
from prepare_nf import encode, require, sha


# Under https://huggingface.co/datasets/. Only fetch the listed data files.
SOURCES = {
    "corpus.parquet": "BeIR/fiqa/resolve/979c07a7cb5ccc6ca009792241fa1250b98055dd/corpus/corpus-00000-of-00001.parquet",
    "queries.parquet": "BeIR/fiqa/resolve/979c07a7cb5ccc6ca009792241fa1250b98055dd/queries/queries-00000-of-00001.parquet",
    "test.tsv": "BeIR/fiqa-qrels/resolve/252958f2d646e22cab6d0c72dd3f0d5de6d0655a/test.tsv",
    "german.parquet": "deepset/germanquad/resolve/a2f3a59f0be843fc305d0417d7292ef0b1a66884/plain_text/test/0000.parquet"
}
LOCK = {
    "corpus.parquet": "b36bb07dab3bfad488190818828e749a52faf5ba391c1d51dac8b06064576f99",
    "queries.parquet": "e9b3863724ffd538d8efff19684ef8ae495bdbddd96b35e81bdc39e3e22860d6",
    "test.tsv": "6adc2a640dcdd22bb8b3858f89107adef2a7c3db20a63550dfa7a0f71e379e44",
    "german.parquet": "c154513e016e73e4e32b46b48010f24a435ad7b0e96cc3858cfc20c7d29649bc",
}
PRIOR = {
    "dev": "6b66ec2cfb4af383e6fe18a08899bfa3a0deeb5e6010758743fa93ab598321c9",
    "previous": "450757a2af9b9e0d810f7ce1871d7570efb1d2d9ef14a8384a58ea4109b876c6",
}


def german(args):
    import pyarrow.parquet as pq

    seen = set()
    for key, digest in PRIOR.items():
        path = getattr(args, key)
        require(sha(path) == digest, key)
        for line in path.read_text(encoding="utf-8").splitlines():
            _, text = line.split("\t")
            seen.add(normalize(text))
    ordered = {}
    raw = pq.read_table(args.data/"german.parquet", columns=["id","question"]).to_pylist()
    excluded = 0
    for index, row in enumerate(raw):
        norm = normalize(row["question"])
        require(norm and str(row["id"]), "empty topic")
        if norm in seen:
            excluded += 1
        else:
            ordered.setdefault(norm, (hashlib.sha256(norm.encode()).hexdigest(), index))
    chosen = sorted(ordered.values())[:256]
    ids = [str(raw[i]["id"]) for _, i in chosen]
    require(len(raw) == 2204 and len(set(ids)) == 256, "bad GermanQuAD selection")
    encode(args.model, args.out/"german", dict(previous=PRIOR, source=LOCK["german.parquet"]),
           [("queries", "query: ", [raw[i]["question"] for _, i in chosen])])
    record(args.out/"german"/"selection.json",
           dict(ids=ids, source_rows=len(raw), distinct_nonoverlap=len(ordered),
                excluded=excluded, normalized_sha256=[x[0] for x in chosen]))


def fiqa(args):
    import pyarrow.parquet as pq

    docs = pq.read_table(args.data/"corpus.parquet").to_pylist()
    rows = {r["_id"]:i for i, r in enumerate(docs)}
    labels = {}
    with (args.data/"test.tsv").open(encoding="utf-8") as fp:
        for r in csv.DictReader(fp, delimiter="\t"):
            judged = labels.setdefault(r["query-id"], {})
            row = rows[r["corpus-id"]]
            require(row not in judged, "duplicate judgment")
            judged[row] = int(r["score"])
    qs = pq.read_table(args.data/"queries.parquet").to_pylist()
    texts = {q["_id"]: q["text"] for q in qs}
    topics = sorted(labels)
    require(len(qs) == len(texts) == 6648 and len(docs) == len(rows) == 57638 and
            len(labels) == 648 and sum(map(len, labels.values())) == 1706 and
            all(max(x.values()) > 0 for x in labels.values()), "incomplete FiQA split")
    encode(args.model, args.out/"fiqa", {k:v for k,v in LOCK.items() if k != "german.parquet"},
           [("queries", "query: ", [texts[q] for q in topics]),
            ("docs", "passage: ", [(r["title"] + " " + r["text"]).strip() for r in docs])])
    record(args.out/"fiqa"/"selection.json",
           dict(ids=topics, qrels=[labels[q] for q in topics], rows=len(rows)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("model", "data", "dev", "previous", "out"):
        parser.add_argument("--"+key, type=Path, required=True)
    args = parser.parse_args()
    for key, digest in LOCK.items():
        require(sha(args.data/key) == digest, key)
    german(args)
    fiqa(args)
