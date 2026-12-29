"""Mutate a complete streamed smoke run in memory; never rewrite a measurement."""
import argparse
import contextlib
import csv
import io
from pathlib import Path
from unittest.mock import patch

from audit import audit


def main(directory, group=None):
    with (directory / "measurements.csv").open(encoding="ascii", newline="") as src:
        data = list(csv.DictReader(src))
    if data[0]["population"] != "8192":
        raise ValueError("use a streamed smoke run")
    read_bytes = Path.read_bytes

    def verify(rows, corrupt=False, packing=group):
        def contents(path):
            original = read_bytes(path)
            if corrupt and path.name == "selector-8":
                return original[:-1] + bytes([original[-1] ^ 1])
            return original
        with patch.object(Path, "read_bytes", contents), patch.object(csv, "DictReader", return_value=rows):
            with contextlib.redirect_stdout(io.StringIO()):
                audit(directory, packing)

    verify(data)

    def rejected(rows, reason, corrupt=False, packing=group):
        try:
            verify(rows, corrupt, packing)
        except ValueError as exc:
            if reason not in str(exc):
                raise
            print("rejected:", reason)
            return
        raise AssertionError("accepted mutation: " + reason)

    rejected(data, "root mismatch", True)
    for op, field, reason in (
            ("post_edit", None, "mixed staging"),
            ("postorder_space", None, "mixed builders"),
            ("postorder_space", "checksum", "digest allocation"),
            ("chunks", "checksum", "oversize writer"),
            ("stage", "checksum", "stage extent"),
            ("overwrite", "checksum", "wrong stratified mutation"),
            ("reinsert", "write_bytes", "reinsert"),
            ("read", "metadata", "read")):
        rows = [r.copy() for r in data]
        row = next(r for r in rows if r["fanout"] == "8" and r["op"] == op)
        if field:
            row[field] = str(int(row[field]) + 1)
        else:
            rows.remove(row)
        rejected(rows, reason)
    changed = [dict(r, checksum="0") if r["op"] == "read" else r for r in data]
    rejected(changed, "checksum")
    if group:
        rejected(data, "root mismatch", packing=2 if group == 1 else 1)
        read_text = Path.read_text

        def same_stratum(path, **kw):
            value = read_text(path, **kw)
            if path.name == "ids-128-spread":
                first, rest = value.split("\n", 1)
                return f"{int(first) ^ 1}\n{rest}"
            return value

        with patch.object(Path, "read_text", same_stratum):
            rejected(data, "not the matched v5 trace")
        for op, field in (("read", "payload"), ("read", "reads"), ("overwrite", "payload")):
            rows = [r.copy() for r in data]
            row = next(r for r in rows if r["op"] == op and r["layers"] == "2")
            row[field] = str(int(row[field]) - 1)
            rejected(rows, op)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--group", type=int)
    args = parser.parse_args()
    main(args.directory, args.group)
