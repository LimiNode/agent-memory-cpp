"""Report time, work, and paired relevance for corrected prepared walks only."""
import argparse
import hashlib
import json
from pathlib import Path
import runpy

import numpy as np

from check_classic_idf_delta import audit as check_classic
from check_prepared_walks import METHODS, POLICIES, summary
from check_shared_variants import audit as check_compilers
from compare_selected_lexical import FIXTURES, FIXTURE_SHA, INPUT_SHA, require, send, technical


def profile(args, name, data):
    # Check hashes, suppressions, FP64 Top-10, work, query-order FP32 scores
    # and identical returned windows before attributing cost or quality.
    send(args.inputs, name, data, None, 1.2, 0.5, verify=True)
    stats = check_compilers(args.inputs, args.gnu, args.msvc, name, corrected=True)
    stats["classic"] = check_classic(args.inputs, args.previous, args.gnu, name)
    _, queries, positive, _ = data
    require(len(positive) == len(queries), "missing judgment row")
    captures = {}
    for compiler, root in (("gnu", args.gnu), ("msvc", args.msvc)):
        records = [line.split() for line in (root / f"{name}.rows").read_text().splitlines()]
        captures[compiler] = {(int(row[0]), int(row[1])): row for row in records}
        require(len(records) == len(captures[compiler]) == len(queries)*len(POLICIES), "missing row")
    discount = 1 / np.log2(np.arange(2, 12))
    reports = {}
    for j, policy in enumerate(POLICIES):
        gains = []
        changed = 0
        def top(i, k):
            return [int(hit.split(":")[0]) - 1 for hit in captures["gnu"][i, k][19:29]]

        for i, gold in enumerate(positive):
            ids = top(i, j)
            if not gold:
                require(name == "tech" and queries[i][0] == "q-no-answer" and not ids, "no-answer control")
                continue
            changed += int(ids != top(i, 0))
            mask = [unit in gold for unit in ids]
            gains.append((float(discount[:len(ids)] @ mask) / sum(discount[:min(10, len(gold))]),
                          sum(mask)/len(gold)))
        y = np.array(gains)
        if j == 0:
            baseline = y
        paired = y[:, 0] - baseline[:, 0]
        report = {"judged": len(gains), "ndcg10": y[:, 0].mean(), "recall10": y[:, 1].mean(),
                  "top10_order_changed": changed,
                  "gain_loss_flat": [int((np.sign(paired) == sign).sum()) for sign in (1, -1, 0)],
                  "worst_ndcg_delta": paired.min()}
        for compiler, table in captures.items():
            current = [table[i, j] for i in range(len(queries))]
            require(all(row[2:7] == table[i, 0][2:7] for i, row in enumerate(current)), "unequal work")
            ledger = np.array([row[7:19] for row in current], dtype=float).reshape(-1, 4, 3)
            report[compiler] = {m: summary(ledger[:, k]) for k, m in enumerate(METHODS)}
        reports[policy] = report
    stats["policies"] = reports
    return stats


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for key in ("inputs", "previous", "gnu", "msvc", "reader", "source"):
        cli.add_argument(key, type=Path)
    args = cli.parse_args()
    raw = args.reader.read_bytes().replace(b"\r\n", b"\n")
    require(hashlib.sha256(raw).hexdigest() == INPUT_SHA, "collection reader drift")
    for file, digest in FIXTURE_SHA.items():
        raw = (FIXTURES / file).read_bytes().replace(b"\r\n", b"\n")
        require(hashlib.sha256(raw).hexdigest() == digest, f"fixture drift: {file}")
    read = runpy.run_path(str(args.reader))["read_collection"]
    result = {name: profile(args, name, technical() if name == "tech" else read(args.source, name))
              for name in ("tech", "cran", "arg")}
    print(json.dumps(result, indent=2, allow_nan=False))
