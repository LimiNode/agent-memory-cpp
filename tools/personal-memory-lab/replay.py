"""Verify retained PM1 evidence offline, without serving a language model."""

import argparse
import gzip
import hashlib
import json
import random
from pathlib import Path

import numpy as np

from ablate import ablate
from audit_calls import audit
from corpus import HERE, read
from evaluate import analyze, load_vectors
from local_model import SCHEMA, digest, encode
from native_queries import lines
from native_replay import match_deliveries
from plan_audit import compare as planning
from review import review
from roles import PAIR, evaluate as attribution, panel
from search import inputs
from corpus import TASKS
from sensitivity import controls, expiry


def match(path, content):
    # Compare exactly what the original create-only writer serializes.
    # Loading first would sort day keys as strings (365 before 7).
    if path.read_bytes() != encode(content) + b"\n":
        raise ValueError(f"{path.name}: replay mismatch")


def verify_roles(path, pair):
    """Rebuild the diagnostic requests including grammar and shuffled order."""
    events = list(panel())
    random.Random(331).shuffle(events)
    with gzip.open(path, "rt", encoding="utf-8") as file:
        for event, line in zip(events, file, strict=True):
            row = json.loads(line)
            body = dict(messages=[dict(role="user", content=row["prompt"])],
                        response_format=dict(type="json_object", schema=PAIR if pair else SCHEMA),
                        temperature=0., seed=2147, max_tokens=64, cache_prompt=False,
                        stream=False, chat_template_kwargs={"enable_thinking": False})
            if (event.id != row["id"] or row["mode"] != ("pair" if pair else "C")
                    or hashlib.sha256(encode(body)).hexdigest() != row["request_sha256"]):
                raise ValueError(f"{path.name}: role request mismatch")
    return attribution(path)  # Also reconstruct the prompt from the event.


def check(root, name):
    folder = root / name
    score = analyze(folder)
    match(root / f"{name}-results.json", score)
    for path in ("messages.tsv", "questions.tsv", "oracle.tsv", "extraction.tsv",
                 "corpus.py", "search.py", "run.py", "projection.py", "view.py"):
        # 2c15faa7: the same search and requests; vectors were then saved
        # after generation instead of before it. Every request is replayed.
        if (name == "q3" and path == "run.py" and score["info"]["files"][path] ==
                "0eef9159cbf2076e8de04fadc0826bf26e6b91ce0566c7aad4a1b64d6a0abb1e"):
            continue
        if score["info"]["files"][path] != digest(HERE / path):
            raise ValueError(f"{path}: scored input changed")
    with gzip.open(folder / "calls.jsonl.gz", "rt", encoding="utf-8") as file:
        calls = [json.loads(line) for line in file]
    control = audit(calls)
    match(root / f"{name}-release.json", control)
    match(root / f"{name}-planning.json", planning(folder))
    match(root / f"{name}-review.json", review(folder, read("review_" + name)))
    if control["input_violations"] or control["missing_sources"] or control["output_markers"]:
        raise ValueError(f"{name}: policy diagnostic")
    current = match_deliveries(root, calls)
    if current["delivered"] != control["consumed"]:
        raise ValueError(f"{name}: native coverage mismatch")
    roles = [verify_roles(root / f"{name}-{kind}.jsonl.gz", kind == "pair")
             for kind in ("roles", "pair")]
    print(name, "requests", len(calls), "delivered", control["consumed"],
          "roles", [r["cost"]["calls"] for r in roles], "invalidated", current["affected"])
    return load_vectors(folder)


def without_timings(result):
    return {key: {k: v for k, v in data.items() if k != "us"} for key, data in result["samples"].items()}


def replay(root):
    if not __debug__:
        raise RuntimeError("replay requires Python assertions")
    refs = check(root, "q3")
    second = check(root, "q25")
    for term in set(inputs(TASKS)):
        if not np.array_equal(refs[term], second[term]):
            raise ValueError("unmatched raw embedding inputs")
    baseline = json.loads((root / "q3-backends.json").read_bytes())
    ablation = ablate(refs)
    if baseline["frontiers"] != ablation["frontiers"] or without_timings(ablation) != without_timings(baseline):
        raise ValueError("backend ablation mismatch")
    match(root / "q3-sensitivity.json", dict(coverage=controls(refs), expiry=expiry()))
    lexical = root / "lexical.tsv"
    if lexical.read_text(encoding="utf-8").splitlines() != list(lines()):
        raise ValueError("wrong BM25 query stream")
    for path in [root / name for name in ("native.json", "native-x1.json", "native-x4.json",
                                         "native-x16.json", "boundary.json", "cached.json")]:
        result = json.loads(path.read_bytes())
        if result["sources"] != digest(HERE / "messages.tsv") or result["log"][-1] != "pm1: PASS":
            raise ValueError(path.name)
        if path.name.startswith("native") and result["queries"] != digest(lexical):
            raise ValueError(path.name)
    print("verified stored logs and offline results; timing and native execution were not rerun")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    replay(parser.parse_args().root)
