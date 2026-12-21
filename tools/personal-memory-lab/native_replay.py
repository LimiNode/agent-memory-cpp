"""Capture actual C++ replay and the matched lexical inputs without shell redirection."""

import argparse
import subprocess
from pathlib import Path

from corpus import HERE
from local_model import digest, encode
from native_queries import lines


def check(binary, scratch, out, copies=None, boundary=False, cached=False):
    source = out / "lexical.tsv"
    if not copies and not boundary and not cached:
        with source.open("x", encoding="utf-8", newline="\n") as file:
            for line in lines():
                print(line, file=file)
    if source.read_text(encoding="utf-8").splitlines() != list(lines()):
        raise ValueError("unmatched token stream")
    request = "--cached" if cached else "--boundary" if boundary else source
    command = [binary, HERE / "messages.tsv", scratch, request]
    if copies:
        command.append(str(copies))
    result = subprocess.run(command, check=True, stdout=subprocess.PIPE)
    payload = dict(binary=digest(binary), queries=digest(out / "lexical.tsv"),
                   sources=digest(HERE / "messages.tsv"), log=result.stdout.decode().splitlines())
    target = f"native-x{copies}.json" if copies else "native.json"
    if boundary or cached:
        target = "cached.json" if cached else "boundary.json"
        del payload["queries"]
    with (out / target).open("xb") as file:
        file.write(encode(payload) + b"\n")
    print(payload)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("binary", "scratch", "out"):
        parser.add_argument(name, type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--copies", type=int, choices=[1, 4, 16])
    mode.add_argument("--boundary", action="store_true")
    mode.add_argument("--cached", action="store_true")
    args = parser.parse_args()
    check(args.binary, args.scratch, args.out, args.copies, args.boundary, args.cached)
