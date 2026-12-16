"""Prepare immutable outside-study inputs for the Dec 14 routing screen."""
from pathlib import Path
import argparse
import csv
import hashlib
import json
import re
import tarfile

import numpy as np


DIGESTS = {
    "cran.tar.gz": "8c48a8412e4a7e6e0dd5af99c959f8d75fdf88135602adc1a56aa22770652d64",
    "arg-corpus.parquet": "18eedd19306ea9adbf83110d74a844dc9501a1bf084def48bfa5a8eab5600b86",
    "arg-queries.parquet": "6c08bf568afae82e10b5e93dcd6b589d55be1d2242c1ead8e5244608c6a1a1e7",
    "arg-qrels.tsv": "0c47b481fa8b47fb9ca5e74bc8a017bdea14518c0e4a5d21345291180b3aca76",
}
MODEL = "614241f622f53c4eeff9890bdc4f31cfecc418b3"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def read_collection(path, name):
    """Return texts and qrels in independent corpus ordinal order."""
    if name == "cran":
        require(sha(path / "cran.tar.gz") == DIGESTS["cran.tar.gz"], "cran digest")
        with tarfile.open(path / "cran.tar.gz") as bundle:
            def read(member):
                return bundle.extractfile(member).read().decode("utf-8").replace("\r", "")

            def items(member):
                chunks = re.split(r"(?m)^\.I +(\d+) *\n", read(member))[1:]
                for key, body in zip(chunks[::2], chunks[1::2], strict=True):
                    fields = re.split(r"(?m)^\.([A-Z]) *\n", body)[1:]
                    yield key, {n: " ".join(v.split()) for n, v in zip(fields[::2], fields[1::2], strict=True)}
            docs = [(key, f.get("T", ""), f.get("W", "")) for key, f in items("cran.all.1400")]
            queries = [(str(i), f["W"]) for i, (_, f) in enumerate(items("cran.qry"), 1)]
            relevant = [line.split() for line in read("cranqrel").splitlines() if line.strip()]
        require(len(docs) == 1400 and len(queries) == 225, "cran counts")
    else:
        import pyarrow.parquet as pq
        require(name == "arg", "unknown collection")
        for key, value in DIGESTS.items():
            if key.startswith("arg-"):
                require(sha(path / key) == value, key)
        docs = [(r["_id"], r["title"] or "", r["text"]) for r in
                pq.read_table(path / "arg-corpus.parquet").to_pylist()]
        with (path / "arg-qrels.tsv").open(encoding="utf-8") as source:
            relevant = list(csv.reader(source, delimiter="\t"))[1:]
        query_ids = {row[0] for row in relevant}
        queries = sorted((r["_id"], r["text"]) for r in
                         pq.read_table(path / "arg-queries.parquet").to_pylist() if r["_id"] in query_ids)
        require(len(docs) == 8674 and len(queries) == len(query_ids) == 1406, "arg counts")
        # Prespecified input-only amendment, before any retrieval. No
        # relevance score is defined for these five absent targets.
        missing = {
            "test-free-speech-debate-yfsdfkhbwu-con03a",
            "test-education-ufsdfkhbwu-con03a",
            "test-politics-dhwem-pro06a",
            "test-science-sghwbdgmo-con03a",
            "test-society-asfhwapg-con04a",
        }
        corpus_ids = {row[0] for row in docs}
        require({q for q, d, _ in relevant if d not in corpus_ids} == missing, "qrel coverage drift")
        queries = [item for item in queries if item[0] not in missing]
        relevant = [row for row in relevant if row[0] not in missing]
    rows = {key: i for i, (key, _, _) in enumerate(docs)}
    qids = {key: i for i, (key, _) in enumerate(queries)}
    require(len(rows) == len(docs) and len(queries) == len(qids), "duplicate input ID")
    positive = [set() for _ in queries]
    suppressed = [{rows[q]} if name == "arg" and q in rows else set() for q, _ in queries]
    seen = set()
    for q, d, label in relevant:
        require((q, d) not in seen and q in qids and d in rows, f"invalid judgment {q} {d}")
        seen.add((q, d))
        if int(label) > 0:
            positive[qids[q]].add(rows[d])
        elif int(label) == -1:
            suppressed[qids[q]].add(rows[d])
    require(all(p and not (p & s) for p, s in zip(positive, suppressed, strict=True)), "empty or conflicting")
    return docs, queries, positive, suppressed


def embed(directory, name, model_dir, threads):
    docs, queries, positive, suppressed = read_collection(directory, name)
    print(name, len(docs), len(queries), sum(map(len, positive)), sum(map(len, suppressed)), flush=True)
    if not model_dir:
        return
    require(model_dir.name == MODEL and sha(model_dir / "model.safetensors") ==
            "1a55775f53449dac10a2bcbc312469fac40b96d53198c407081a831f81c98477", "model revision")
    import torch
    from transformers import AutoModel, AutoTokenizer
    torch.set_num_threads(threads)
    torch.use_deterministic_algorithms(True)
    tokenizer = AutoTokenizer.from_pretrained(model_dir, local_files_only=True)
    model = AutoModel.from_pretrained(model_dir, local_files_only=True, use_safetensors=True).eval()
    record = {"inputs": DIGESTS, "model": MODEL, "weights": sha(model_dir / "model.safetensors"),
              "tokenizer": sha(model_dir / "tokenizer.json"), "threads": threads,
              "pytorch": torch.__version__, "files": {}}
    for group, texts in (("query", ["query: " + q for _, q in queries]),
                         ("document", ["passage: " + (title + " " + body).strip() for _, title, body in docs])):
        rows = np.empty((len(texts), 384), dtype="<f4")
        order = sorted(range(len(texts)), key=lambda i: len(texts[i]))
        with torch.inference_mode():
            for i in range(0, len(order), 16):
                batch = order[i:i+16]
                encoded = tokenizer([texts[j] for j in batch], padding=True, truncation=True,
                                    max_length=512, return_tensors="pt")
                mask = encoded["attention_mask"]
                output = model(**encoded).last_hidden_state.masked_fill(~mask[..., None].bool(), 0.)
                pooled = output.sum(dim=1) / mask.sum(dim=1)[..., None]
                rows[batch] = torch.nn.functional.normalize(pooled, p=2, dim=1).numpy()
                if i % 512 == 0:
                    print(name, group, i, flush=True)
        require(np.allclose(np.linalg.norm(rows, axis=1), 1, atol=1e-5), "invalid encoder output")
        dest = directory / f"{name}-{group}.f32"
        with dest.open("xb") as target:
            rows.tofile(target)
        record["files"][dest.name] = sha(dest)
    with (directory / f"{name}-encoding.json").open("x", encoding="utf-8") as target:
        json.dump(record, target, indent=2, sort_keys=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--model-dir", type=Path)
    parser.add_argument("--threads", type=int, default=8)
    parser.add_argument("--dataset", choices=("cran", "arg", "both"), default="both")
    args = parser.parse_args()
    for dataset in (("cran", "arg") if args.dataset == "both" else (args.dataset,)):
        embed(args.directory, dataset, args.model_dir, args.threads)
