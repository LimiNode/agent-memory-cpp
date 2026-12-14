"""Cross over walker order on fixed ArguAna queries. No new quality split."""
import argparse
import hashlib
import json
from pathlib import Path
import runpy
from statistics import median

from compare_selected_lexical import INPUT_SHA, NAMES, ranks, require, send, sha


def order(log, queries):
    entries = [line.split() for line in log.read_text().splitlines() if line.startswith("order ")]
    require(len(entries) == queries, "missing walker order")
    for i, entry in enumerate(entries):
        expected = "".join("TD"[(slot + i + i // 4) % 2] for slot in range(4))
        require(entry == ["order", str(i), expected], "incorrect walker order")
    return [entry[2] for entry in entries]


def paired(docs, queries, positives, suppressed):
    require(len(docs) == 8674 and len(queries) == 1401, "wrong ArguAna population")
    selected = [(2*i + 1) * len(queries) // 256 for i in range(128)]
    ids = [idx for i in range(0, 128, 4) for idx in selected[i:i+4] * 2]
    return ids, (docs, *[[part[i] for i in ids] for part in (queries, positives, suppressed)])


def compare(work, baseline, ids):
    reference = ranks(baseline / "arg.rows", 8674, 1401)
    observed = ranks(work / "paired.rows", 8674, len(ids))
    logs = order(work / "paired.log", len(ids))
    for i in range(len(ids)):
        require(list(observed[i]) == [(i + j) % 4 for j in range(4)], "unexpected policy rotation")
    arms = {}
    for k, policy in enumerate(NAMES):
        timings = {"T": [], "D": []}
        for i, q in enumerate(ids):
            row = observed[i][k]
            require(row[:4] == reference[q][k][:4], "paired results differ from full run")
            timings[logs[i][(k-i) % 4]].append(row[4:])
        require(all(len(s) == 128 for s in timings.values()), "unbalanced order")
        arms[policy] = {first: [median(x) for x in zip(*samples, strict=True)]
                        for first, samples in timings.items()}
    return arms


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("work", "binary", "input-reader", "source", "baseline"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--producer-sha256", required=True)
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    require(sha(args.baseline) == args.producer_sha256, "baseline receipt mismatch")
    original = json.loads(args.baseline.read_bytes())
    for name in ("arg.rows", "arg.input", "arg.words"):
        require(sha(args.baseline.parent / name) == original["collections"]["arg"]["files"][name],
                "full run artifact drift")
    raw = args.input_reader.read_bytes().replace(b"\r\n", b"\n")
    require(hashlib.sha256(raw).hexdigest() == INPUT_SHA == original["reader"], "different reader")
    load = runpy.run_path(str(args.input_reader))["read_collection"]
    ids, data = paired(*load(args.source, "arg"))
    if not args.verify:
        args.work.mkdir()
    files = send(args.work, "paired", data, args.binary, 1.2, .5, args.verify)
    result = {"binary": sha(args.binary), "baseline": args.producer_sha256, "ordinals": ids,
              "files": files, "median_taat_daat_us_by_first": compare(args.work, args.baseline.parent, ids)}
    report = args.work / "paired.json"
    encoded = json.dumps(result, sort_keys=True, indent=2, allow_nan=False) + "\n"
    if args.verify:
        require(report.read_text(encoding="utf-8") == encoded, "paired receipt mismatch")
    else:
        with report.open("x", encoding="utf-8") as file:
            file.write(encoded)
    print(sha(report), result["median_taat_daat_us_by_first"])


if __name__ == "__main__":
    main()
