"""One-time materialization from the immutable, predeclared NFCorpus split."""
import argparse
import csv
import hashlib
import json
from pathlib import Path

import numpy as np


DIGESTS = {
    "corpus.parquet": "f2a1c0b570a5efdf23cfa36f5e573d062cc113c6e7251e22c69b323a33ea895e",
    "queries.parquet": "edd2b878b8130fb3b5e3c4b9428ddc1e67fbd6eedf8ae099fca3b87838ba6b29",
    "test.tsv": "f8fba6ef3d4dd9c3a242a8ba4ae38276fc3622fce7dcbae764766d564542fd2a",
}
E5 = "614241f622f53c4eeff9890bdc4f31cfecc418b3"


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def collection(root):
    import pyarrow.parquet as pq

    for name, expected in DIGESTS.items():
        require(sha(root / name) == expected, name)
    documents = pq.read_table(root / "corpus.parquet").to_pylist()
    rows = {r["_id"]: i for i, r in enumerate(documents)}
    qrels = {}
    with (root / "test.tsv").open(encoding="utf-8") as stream:
        for record in csv.DictReader(stream, delimiter="\t"):
            labels = qrels.setdefault(record["query-id"], {})
            row = rows[record["corpus-id"]]
            require(row not in labels, "duplicate judgment")
            labels[row] = int(record["score"])
    queries = sorted((r["_id"], r["text"]) for r in pq.read_table(
        root / "queries.parquet").to_pylist() if r["_id"] in qrels)
    require(len(rows) == len(documents) == 3633 and len(queries) == len(qrels) == 323 and
            {q[0] for q in queries} == qrels.keys() and all(max(v.values()) > 0 for v in qrels.values()),
            "incomplete NFCorpus split")
    return ([(r["title"] + " " + r["text"]).strip() for r in documents],
            [q[1] for q in queries], [qrels[q[0]] for q in queries])


def encode(model_dir, out, inputs, jobs):
    import torch
    from transformers import AutoModel, AutoTokenizer

    require(model_dir.name == E5 and sha(model_dir / "model.safetensors") ==
            "1a55775f53449dac10a2bcbc312469fac40b96d53198c407081a831f81c98477" and
            sha(model_dir / "tokenizer.json") ==
            "0b44a9d7b51c3c62626640cda0e2c2f70fdacdc25bbbd68038369d14ebdf4c39", "wrong encoder")
    out.mkdir(exist_ok=False)
    torch.set_num_threads(10)
    torch.use_deterministic_algorithms(True)
    tokenizer = AutoTokenizer.from_pretrained(model_dir, local_files_only=True)
    model = AutoModel.from_pretrained(model_dir, local_files_only=True, use_safetensors=True).eval()
    record = dict(model=E5, inputs=inputs, torch=torch.__version__, source=sha(Path(__file__)), files={})
    with torch.inference_mode():
        for name, prefix, texts in jobs:
            order = sorted(range(len(texts)), key=lambda i: len(texts[i]))
            vectors = np.empty((len(texts), 384), dtype="<f4")
            for begin in range(0, len(texts), 16):
                batch = order[begin:begin + 16]
                tokenized = tokenizer([prefix + texts[j] for j in batch], padding=True,
                                      truncation=True, max_length=512, return_tensors="pt")
                mask = tokenized["attention_mask"]
                states = model(**tokenized).last_hidden_state.masked_fill(~mask[..., None].bool(), 0.)
                pooled = states.sum(dim=1) / mask.sum(dim=1)[..., None]
                vectors[batch] = torch.nn.functional.normalize(pooled, p=2, dim=1).numpy()
                if begin % 512 == 0:
                    print(name, begin, flush=True)
            require(np.allclose(np.linalg.norm(vectors, axis=1), 1, atol=1e-5), "invalid encoder output")
            dest = out / (name + ".f32")
            with dest.open("xb") as target:
                vectors.tofile(target)
            record["files"][dest.name] = sha(dest)
    with (out / "inputs.json").open("x", encoding="utf-8") as target:
        print(json.dumps(record, indent=2), file=target)
    print(record)


def prepare(root, model_dir, out):
    docs, queries, _ = collection(root)
    encode(model_dir, out, DIGESTS, (("queries", "query: ", queries), ("docs", "passage: ", docs)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("root", "model", "out"):
        parser.add_argument(key, type=Path)
    args = parser.parse_args()
    prepare(args.root, args.model, args.out)
