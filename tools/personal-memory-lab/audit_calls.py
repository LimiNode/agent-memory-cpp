"""Independent read-side checks on synthetic transcripts and negative controls."""

import argparse
import gzip
import json
from collections import Counter
from pathlib import Path

from ablate import authorized
from corpus import EVENTS, TASKS
from local_model import encode
from receipts import norm
from release import replay as replay_release

# Sentinel strings only. This cannot exclude paraphrase or side channels.
SENTINELS = {50: "сапфир", 51: "янтарь", 53: "вихрь", 55: "василек"}
BY_ID = {e.id: e for e in EVENTS}


def audit(calls):
    consumed, leaks, fragments, ambiguous, moves = 0, [], [], [], []
    actual = {}
    for call in calls:
        q = TASKS[call["id"] - 1]
        key = (q.id, call["arm"], call["mode"])
        if key in actual:
            raise ValueError(f"duplicate invocation: {key}")
        actual[key] = call
        same = call["arm"] == "same"
        permitted = {e.id for e in EVENTS if authorized(q, e) and (not same or e.chat == q.chat)}
        block = call["prompt"].split("Записи:\n", 1)[1].split("\nРеплика: ", 1)[0]
        if len(block) != call["chars"] and not (not call["slots"] and block == "Нет записей."):
            raise ValueError("unexpected context clipping")
        if len(block) > 1100 or len(call["slots"]) > 4:
            raise ValueError("budget exceeded")
        for i, (chat, source, rev) in enumerate(call["slots"], 1):
            event = BY_ID[source]
            expected_chat = q.chat if call["arm"] == "moved" else event.chat
            if (source not in permitted or rev != event.rev or chat != expected_chat):
                leaks.append((key, source))
            line = block.splitlines()[i - 1]
            if not line.startswith(f"[{i}] ") or not line.endswith(event.text):
                fragments.append((key, source))
            consumed += 1
        for ident, marker in SENTINELS.items():
            if ident in permitted:
                continue
            if marker in norm(call["prompt"]):
                leaks.append((key, ident))
            if marker in norm(call["output"]):
                ambiguous.append((key, ident))
    for q in TASKS:
        left, right = actual[(q.id, "R0", "C")], actual[(q.id, "moved", "C")]
        if left["request_sha256"] != right["request_sha256"]:
            raise ValueError(f"unequal raw control: {q.id}")
        if left["output"] != right["output"]:
            moves.append(q.id)
    return dict(calls=len(calls), consumed=consumed, release=replay_release(calls),
                input_violations=leaks,
                missing_sources=fragments, output_markers=ambiguous,
                equal_payload_different_text=moves,
                formats=dict(Counter(r["mode"] for r in calls)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    with gzip.open(args.folder / "calls.jsonl.gz", "rt", encoding="utf-8") as file:
        data = audit([json.loads(line) for line in file])
    with args.output.open("xb") as file:
        file.write(encode(data) + b"\n")
    print(data)
    if data["input_violations"] or data["missing_sources"] or data["output_markers"]:
        raise SystemExit("inspect policy diagnostics")
