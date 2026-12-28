"""Transparent post-hoc sensitivity review, separate from frozen exact scores."""

import argparse
import csv
import gzip
import json
from pathlib import Path

from evaluate import alternatives
from corpus import read
from local_model import encode
from receipts import parse, references
from corpus import TASKS


def review(folder, rows):
    labels = read("oracle")
    with gzip.open(folder / "calls.jsonl.gz", "rt", encoding="utf-8") as file:
        raw = [json.loads(line) for line in file]
    by_key = {(r["id"], r["arm"], r["mode"]): r for r in raw}
    records = []
    for row in rows:
        mode = "free" if row["mode"] == "free" else "C"
        i = int(row["id"])
        r = by_key[i, row["arm"], mode]
        note = dict(row, question=r["question"], output=r["output"],
                    slots=[slot[1] for slot in r["slots"]])
        if mode == "C":
            refs = references(TASKS[i - 1], r).cited
            note.update(short=parse(r)[0],
                        cited=[e.id for e in refs],
                        complete=any(roots <= {e.id for e in refs}
                                     for roots in alternatives(labels[i - 1])))
        records.append(note)
    assert len({(r["id"], r["arm"]) for r in rows if r["mode"] == "free"}) == 24
    return records


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("notes", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    with args.notes.open(encoding="utf-8", newline="") as stream:
        notes = list(csv.DictReader(stream, delimiter="\t"))
    with args.out.open("xb") as file:
        file.write(encode(review(args.folder, notes)) + b"\n")
