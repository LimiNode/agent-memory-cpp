"""Mutate a complete streamed smoke run in memory; never rewrite a measurement."""
import contextlib
import csv
import io
from pathlib import Path
import sys
from unittest.mock import patch

from audit import audit


def main(directory):
    with (directory / "measurements.csv").open(encoding="ascii", newline="") as src:
        data = list(csv.DictReader(src))
    if data[0]["population"] != "8192":
        raise ValueError("use a streamed smoke run")
    read_bytes = Path.read_bytes

    def verify(rows, corrupt=False):
        def contents(path):
            original = read_bytes(path)
            if corrupt and path.name == "selector-8":
                return original[:-1] + bytes([original[-1] ^ 1])
            return original
        with patch.object(Path, "read_bytes", contents), patch.object(csv, "DictReader", return_value=rows):
            with contextlib.redirect_stdout(io.StringIO()):
                audit(directory)

    verify(data)

    def rejected(rows, reason, corrupt=False):
        try:
            verify(rows, corrupt)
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


if __name__ == "__main__":
    main(Path(sys.argv[1]))
