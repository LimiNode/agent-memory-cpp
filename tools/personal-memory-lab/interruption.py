"""Descriptive transport/stability audit only. Never complete an arm by splicing."""

import gzip
import json
from pathlib import Path

from local_model import digest


def read_trace(folder):
    with gzip.open(folder / "calls.jsonl.gz", "rt", encoding="utf-8") as file:
        return [json.loads(line) for line in file]


def compare(root: Path):
    old_folder = root / "q25-interrupted"
    if digest(old_folder / "calls.jsonl.gz") != "16af87fa17901e8efc4629c6943be56668fc22b53c69f441280b58e7a9d0c3d2":
        raise ValueError("not the interrupted attempt")
    first = read_trace(old_folder)
    full = read_trace(root / "q25")
    if len(first) != 959 or len(full) != 1228:
        raise ValueError("wrong denominators")
    pairs, changed, changed_input = 0, 0, 0
    for a, b in zip(first, full):
        if any(a[k] != b[k] for k in ("id", "arm", "mode", "question")):
            raise ValueError("panel order changed")
        if a["request_sha256"] != b["request_sha256"]:
            if a["arm"] != "R5" or a["plan"] == b["plan"]:
                raise ValueError("unexpected divergence")
            changed_input += 1
            continue
        pairs += 1
        changed += int(a["output"] != b["output"])
    return dict(first_saved=len(first), complete=len(full), same_request=pairs,
                different_output=changed, changed_plan_input=changed_input)
