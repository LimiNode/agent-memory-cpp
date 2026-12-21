"""Capture actual C++ replay and the matched lexical inputs without shell redirection."""

import argparse
import subprocess
from pathlib import Path

from corpus import HERE
from local_model import digest, encode
from native_queries import lines


def check(binary, scratch, out):
    with (out / "lexical.tsv").open("x", encoding="utf-8", newline="\n") as file:
        for line in lines():
            print(line, file=file)
    result = subprocess.run([binary, HERE / "messages.tsv", scratch, out / "lexical.tsv"],
                            check=True, stdout=subprocess.PIPE)
    payload = dict(binary=digest(binary), queries=digest(out / "lexical.tsv"),
                   sources=digest(HERE / "messages.tsv"), log=result.stdout.decode().splitlines())
    with (out / "native.json").open("xb") as file:
        file.write(encode(payload) + b"\n")
    print(payload)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("binary", "scratch", "out"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    check(args.binary, args.scratch, args.out)
