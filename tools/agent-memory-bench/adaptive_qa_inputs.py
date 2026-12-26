"""Fetch only the frozen public QA input and model, never remote code."""
import argparse
from hashlib import sha256, sha1
from pathlib import Path
import subprocess

from adaptive_reference_holdout import require

MODEL = "Qwen/Qwen2.5-0.5B-Instruct/resolve/7ae557604adf67be50417f59c2c2f167def9a775/"
DATA = "datasets/hotpotqa/hotpot_qa/resolve/1908d6afbbead072334abe2965f91bd2709910ab/distractor/"
FILES = {
    "config.json": (659, "0dbb161213629a23f0fc00ef286e6b1e366d180f"),
    "generation_config.json": (242, "dfc11073787daf1b0f9c0f1499487ab5f4c93738"),
    "model.safetensors": (988097824, "fdf756fa7fcbe7404d5c60e26bff1a0c8b8aa1f72ced49e7dd0210fe288fb7fe"),
    "tokenizer.json": (7031645, "443909a61d429dff23010e5bddd28ff530edda00"),
    "tokenizer_config.json": (7305, "07bfe0640cb5a0037f9322287fbfc682806cf672"),
}
DEV = {"validation-00000-of-00001.parquet":
       (27452575, "c20b638ca82b21d04fe12e14ff417ad05153d4d215a65de54497fca4e972f7c6")}


def check(root, download=False):
    for folder, base, manifest in ((root, DATA, DEV), (root/"model", MODEL, FILES)):
        if download:
            folder.mkdir(parents=True, exist_ok=True)
        for key, (size, pin) in manifest.items():
            path = folder / key
            if download and not path.exists():
                with path.open("xb") as file:
                    subprocess.run(["curl", "--proto", "=https", "-fsSL", "--max-filesize", str(size),
                                    "--max-time", "1800", "https://huggingface.co/" + base + key],
                                   stdout=file, check=True)
            require(path.stat().st_size == size, "unexpected size: " + key)
            h = sha256() if len(pin) == 64 else sha1(f"blob {size}\0".encode())
            with path.open("rb") as file:
                for block in iter(lambda: file.read(1 << 20), b""):
                    h.update(block)
            require(h.hexdigest() == pin, "unexpected bytes: " + key)
            if download:
                print(key, size, pin, flush=True)
    return root / next(iter(DEV))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("root", type=Path)
    cli.add_argument("--fetch", action="store_true")
    args = cli.parse_args()
    check(args.root, args.fetch)
