#!/usr/bin/env python3
"""Source-bound evidence discovery calibration, with no answer model."""

import hashlib
import json
from pathlib import Path
import re
import subprocess


ROOT = Path(__file__).resolve().parent
TOKEN = re.compile(r"[a-z0-9_]+(?:[./-][a-z0-9_]+)*")
MAX_DOCS = 6
MAX_INDEX_BYTES = 192 * 1024
MAX_OPEN_BYTES = 96 * 1024
MAX_OPEN_DOCS = 4
MAX_SEARCHES = 3


def git(*args):
    return subprocess.check_output(["git", "-C", str(ROOT), *args])


def require(ok, message):
    if not ok:
        raise ValueError(message)


def words(text):
    return set(TOKEN.findall(text.lower()))


def load_sources(fixture):
    commit, tree = fixture["commit"], fixture["tree"]
    require(re.fullmatch(r"[a-f0-9]{40}", commit) and re.fullmatch(r"[a-f0-9]{40}", tree), "invalid source pin")
    require(git("rev-parse", f"{commit}^{{tree}}").strip().decode() == tree, "wrong source tree")
    require(0 < len(fixture["sources"]) <= MAX_DOCS, "source count allowance")
    index, total = {}, 0
    for path, digest in fixture["sources"].items():
        require(re.fullmatch(r"[a-f0-9]{40}", digest) and not path.startswith("/")
                and ".." not in path.split("/"), "invalid blob or tracked path")
        require(git("rev-parse", f"{commit}:{path}").strip().decode() == digest, "stale or foreign revision")
        size = int(git("cat-file", "-s", digest))
        require(0 < size <= MAX_INDEX_BYTES - total, "index byte allowance")
        total += size
        data = git("cat-file", "blob", digest)
        require(len(data) == size, "truncated blob")
        index[path] = (digest, size, words(data.decode("utf-8")))
    return index, total


def discover_and_open(index, task, mode):
    ranked_lists = []
    original = task["question"]
    pieces = list(dict.fromkeys(TOKEN.findall(original.lower())))
    generated = [" ".join(pieces[::2]), " ".join(pieces[1::2])]
    extra = {"one_shot": [], "generated": generated, "cue_assisted": task["cues"]}
    queries = [original, *extra[mode]]
    require(len(queries) <= MAX_SEARCHES, "search count allowance")
    for query in queries:
        needle = words(query)
        ranked = sorted(((-len(needle & vocabulary), path)
                         for path, (_, _, vocabulary) in index.items() if needle & vocabulary))
        ranked_lists.append([path for _, path in ranked[:2]])
    opened, decoded, omitted = {}, 0, 0
    for path in dict.fromkeys(path for ranking in ranked_lists for path in ranking):
        digest, size, _ = index[path]
        if len(opened) >= MAX_OPEN_DOCS or size > MAX_OPEN_BYTES - decoded:
            omitted += 1
            continue
        # Re-read by exact Git blob identity, not from HEAD or checkout bytes.
        data = git("cat-file", "blob", digest)
        actual = hashlib.sha1(f"blob {len(data)}\0".encode() + data).hexdigest()
        require(len(data) == size and actual == digest, "reopened source mismatch")
        decoded += len(data)
        opened[path] = " ".join(data.decode("utf8").split())
    return opened, {"searches": len(queries), "opens": len(opened), "opened_bytes": decoded, "omitted": omitted}


def proof_spans(body, ordered_spans):
    offset = 0
    for span in ordered_spans:
        match = body.find(span, offset)
        if match == -1:
            return False
        offset = match + len(span)
    return True


def main():
    frozen = (ROOT / "adaptive-evidence-calibration.json").read_bytes()
    gold_bytes = (ROOT / "adaptive-evidence-calibration-oracle.json").read_bytes()
    fixture, oracle = json.loads(frozen), json.loads(gold_bytes)
    index, index_bytes = load_sources(fixture)
    task_ids = [t["id"] for t in fixture["tasks"]]
    require(len(set(task_ids)) == len(task_ids) and set(task_ids) == oracle.keys(), "task/oracle IDs disagree")
    eval_bytes = 0
    for task in oracle.values():
        require(bool(task["proof"]), "empty oracle proof")
        for path, spans in task["proof"].items():
            raw = git("cat-file", "blob", index[path][0])
            eval_bytes += len(raw)
            pinned = " ".join(raw.decode("utf8").split())
            require(proof_spans(pinned, spans), f"invalid oracle quote order at {path}")
    rows = []
    for task in fixture["tasks"]:
        gold = oracle[task["id"]]
        row = {"id": task["id"], "target": "unknown_boundary" if gold["expected"] is None else "support"}
        for mode in ("one_shot", "generated", "cue_assisted"):
            opened, work = discover_and_open(index, task, mode)
            row[mode] = {**work, "proof_complete": all(
                proof_spans(opened.get(path, ""), spans) for path, spans in gold["proof"].items())}
        rows.append(row)
    print(json.dumps({"scope": "REAL_SOURCE_CALIBRATION_ONLY", "commit": fixture["commit"],
                      "fixture_sha256": hashlib.sha256(frozen).hexdigest(),
                      "oracle_sha256": hashlib.sha256(gold_bytes).hexdigest(),
                      "index_source_bytes": index_bytes, "oracle_preflight_bytes": eval_bytes, "rows": rows,
                      "answer_correctness": "NOT_RUN_NO_ANSWER_MODEL"}, sort_keys=True))


if __name__ == "__main__":
    main()
