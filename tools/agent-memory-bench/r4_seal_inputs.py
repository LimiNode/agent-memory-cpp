"""Acquire opaque BEIR files by pinned revision. Do not parse or rank them."""
import argparse
import hashlib
import json
from pathlib import Path
import urllib.request

from r4_screen_inputs import require, sha

# CC BY-SA 4.0, see the reconstruction protocol for provenance.
OBJECTS = (
    ("BeIR/scidocs", "acebceec772628c6679d76d6cff30ad517d17f4e",
     "corpus/corpus-00000-of-00001.parquet", 18673258,
     "e1855cbf47a19e4ff1fc870674c3c441bc5a32a76ecc151851d4452a9aa43a28"),
    ("BeIR/scidocs", "acebceec772628c6679d76d6cff30ad517d17f4e",
     "queries/queries-00000-of-00001.parquet", 92568,
     "f9ad7adff7d396e652789de371f69b5a3adfa8f39e1f37fff728c231e7db3202"),
    ("BeIR/scidocs-qrels", "735ea1048e37b1ebce14c6dc3d33a5edaf66d3dc",
     "test.tsv", 2543906,
     "6d785925f7c2adefc567c9a4d21c32801382cbe7"),
    ("BeIR/nfcorpus", "b5026a0e96e8a7ac4f95f482a596389289d46269",
     "corpus/corpus-00000-of-00001.parquet", 3157570,
     "f2a1c0b570a5efdf23cfa36f5e573d062cc113c6e7251e22c69b323a33ea895e"),
    ("BeIR/nfcorpus", "b5026a0e96e8a7ac4f95f482a596389289d46269",
     "queries/queries-00000-of-00001.parquet", 80929,
     "edd2b878b8130fb3b5e3c4b9428ddc1e67fbd6eedf8ae099fca3b87838ba6b29"),
    ("BeIR/nfcorpus-qrels", "a451b3b26d3ae1358f259c1a3a4dd61fcea35a65",
     "test.tsv", 279572,
     "615081e6e8a76050060caf45d23fe68342d8d360"),
)


def fetch(record):
    repo, rev, filename, size, expected = record
    url = f"https://huggingface.co/datasets/{repo}/resolve/{rev}/{filename}"
    with urllib.request.urlopen(url, timeout=60) as response:
        data = response.read(size+1)
    require(len(data) == size, "unexpected size")
    digest = hashlib.sha256(data).hexdigest()
    pin = digest if len(expected) == 64 else hashlib.sha1(f"blob {size}\0".encode()+data).hexdigest()
    require(pin == expected, "different remote bytes")
    return url, data, digest


def run(root):
    root.mkdir()
    entries = []
    for record in OBJECTS:
        url, data, digest = fetch(record)
        name = record[0].split("/")[-1]+"-"+Path(record[2]).name
        path = root / name
        with path.open("xb") as file:
            file.write(data)
        require(sha(path) == digest, "staged file drift")
        entries.append(dict(source=url, name=name, bytes=len(data), sha256=digest))
        print(name, digest, flush=True)
    with (root / "sealed.json").open("x", encoding="utf-8") as file:
        json.dump(entries, file, indent=2)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("out", type=Path)
    run(cli.parse_args().out)
