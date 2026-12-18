"""Cross-check paired losses against the original native #829 records."""
import argparse
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from r4_match_codes import WINDOWS
from r4_screen_build import DOCS, matrix
from r4_screen_inputs import read_collection, require, sha
from r4_screen_verify import metrics, read_rows
from r4_screen_verify_codecs import decode, frozen_identity

COMMON = "fp pq tq lsq32 lsq48 plsq4 plsq6 int8 ip8 rslm1 rslm1cos".split()


def inspect(args, name):
    prior = args.previous
    native = prior / f"native-{name}-3"
    layers = prior / "layers-1"
    frozen_identity(prior / "training-1", layers, prior / f"routes-1/{name}.routes", native, name)
    evaluated = decode(args.source, args.raw, layers, name, native)
    n = DOCS[name][0]
    _, keys, positives, ignored = read_collection(args.source, name)
    q = matrix(args.source, name, True)
    source = args.quality / (name+".npz")
    summary = json.loads(source.with_suffix(".json").read_bytes())
    require(summary["windows"] == WINDOWS[name] and sha(source) == summary["samples"], "wrong scores")
    with np.load(source) as data:
        samples = dict(data)
    cases = {}
    checked = 0
    for i, _, _, _, rows in read_rows(native / "rows.txt", n, ignored):
        for tag in ("flat", "r4", "ivf"):
            for count in (64, 128, 256):
                for key in COMMON:
                    seen = rows[tag, count, key][0]
                    before = metrics(seen, positives[i], set())[0]
                    actual = samples[f"{tag}_{count}_{key}"][i]
                    require(abs(before-actual) < 1e-12, f"different nDCG {i}/{tag}/{count}/{key}")
                    checked += 1
        for tag, count in (("flat", 0), ("r4", 128)):
            teacher = rows[tag, count, "fp"][0][:10]
            ref = metrics(teacher, positives[i], set())[0]
            for key in COMMON:
                ranked = rows[tag, count, key][0][:10]
                after = metrics(ranked, positives[i], set())[0]
                label = f"{tag}_{count}_{key}"
                if label not in cases or cases[label]["loss"] < ref-after:
                    cases[label] = dict(loss=ref-after, ordinal=i, query=keys[i][0], method=key,
                                        fp=teacher, ranked=ranked, target=sorted(positives[i]),
                                        before=ref, after=after)
    require(checked == len(q)*99, "incomplete comparison")
    for label, item in cases.items():
        i, key = item["ordinal"], item["method"]
        values = evaluated(q[i])
        pair = sorted(set(item["fp"] + item["ranked"]))
        for mode, metric in (("fp", "fp"), ("ranked", key)):
            order = sorted(pair, key=lambda j: (-values[metric][j], j))[:10]
            require(order == item[mode], "native order drift")
        if label.startswith("r4"):
            other = summary["results"]["r4"]["128"]["arms"][key]
            require(abs(other["paired"]["worst"]-item["loss"]) < 1e-12, "worst loss drift")
        item["scores"] = [[j, float(values["fp"][j]), float(values[key][j])] for j in pair]
    return dict(paired=checked, worst=cases, original=sha(native / "rows.txt"), samples=sha(source))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for k in ("raw", "source", "previous", "quality", "out"):
        cli.add_argument(k, type=Path)
    options = cli.parse_args()
    with threadpool_limits(4):
        result = {name: inspect(options, name) for name in DOCS}
    with options.out.open("x", encoding="utf-8") as file:
        json.dump(result, file, indent=2, allow_nan=False)
    print({k: r["paired"] for k, r in result.items()})
