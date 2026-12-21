"""Reconstruct compact, non-normative tables from retained synthetic traces."""

import argparse
import json
from pathlib import Path

from corpus import TASKS, frontier, read
from evaluate import alternatives, analyze, paired
from interruption import read_trace
from receipts import references
from roles import evaluate as role_stats

ORDER = ("none", "same", "moved", "R0", "R1", "R2", "R3", "D", "R4", "link", "formal", "R5")


def number(stats):
    return round(stats["correct"] * stats["n"])


def triple(stats, factor=1):
    return "/".join(f"{stats[f'p{p}'] / factor:.2f}" for p in (50, 95, 99))


def table(headers, rows):
    yield "| " + " | ".join(headers) + " |"
    yield "|" + "---|" * len(headers)
    for row in rows:
        yield "| " + " | ".join(str(item) for item in row) + " |"
    yield ""


def metrics(data):
    for k in ORDER:
        arm = data["by_arm"][k]
        top = arm["retrieval"]
        yield [k, *(f"{top[m]:.3f}" for m in ("recall", "rr", "ndcg", "complete")),
               number(arm["answer"]), number(arm["positive_tasks"]),
               number(arm["unknown_tasks"]), arm["C"]["backed"]]


def intervals(data):
    for key, stats in data["paired"].items():
        row = [key]
        for field in ("recall", "correct"):
            item = stats[field]
            row.append(f"{item['delta']*100:+.2f}")
            row.append(" to ".join(f"{x*100:+.2f}" for x in item["ci95"]))
            row.append(f"{len(item['better'])}/{len(item['worse'])}")
        yield row


def slices(data):
    for k in ORDER:
        fields = data["by_arm"][k]["slices"]
        yield [k, *(f"{number(fields[s])}/{fields[s]['n']}" for s in
                    ("author", "identity", "time", "story", "inference", "forbidden"))]


def bottleneck(data):
    for k in ORDER:
        known = [r for r in data["samples"][k] if r["known"]]
        full = [r for r in known if r["complete"]]
        incomplete = [r for r in known if not r["complete"]]
        yield [k, len(full), sum(r["correct"] for r in full),
               len(incomplete), sum(r["correct"] for r in incomplete)]


def access_stratum(q, label):
    """Cheapest transfer allowing a complete support, not a permission rule."""
    if label["accepted"] == "?":
        return "unknown"
    local = {e.id for e in frontier(q, policy="same")}
    authored = local | {e.id for e in frontier(q) if e.author == q.viewer}
    for name, ids in (("local", local), ("own", authored)):
        if any(roots <= ids for roots in alternatives(label)):
            return name
    return "other"


def access_rows(data):
    scope = {q.id: access_stratum(q, l) for q, l in zip(TASKS, read("oracle"), strict=True)}
    for k in ORDER:
        for kind in ("local", "own", "other"):
            part = [r for r in data["samples"][k] if scope[r["id"]] == kind]
            yield [k, kind, len(part), sum(r["complete"] for r in part),
                   sum(r["correct"] for r in part), sum(r["C"]["backed"] for r in part)]


def grounded(data):
    for key in ("R0-same", "R2-R0", "R4-R0", "R5-R4", "formal-R4"):
        trial, base = key.split("-")
        a, b = [data["samples"][k] for k in (trial, base)]
        stat = paired(*zip(*[(r["C"]["backed"] - s["C"]["backed"], r["family"])
                             for r, s in zip(a, b, strict=True) if r["known"]]))
        yield [key, stat["n"], stat["clusters"], f"{100 * stat['delta']:+.2f}",
               " to ".join(f"{100 * x:+.2f}" for x in stat["ci95"])]


def gates(data):
    for k in ORDER:
        for mode in ("C", "D", "E"):
            g = data["by_arm"][k][mode]
            yield [k, mode, *(g[t] for t in
                   ("accepted", "claim", "backed", "unbacked", "correct", "rejected_correct"))]


def citation_sets(folder, data):
    """Sensitivity to citing a complete set plus other, possibly useful, roots."""
    labels = read("oracle")
    selected = {(r["arm"], r["id"]): r for r in read_trace(folder) if r["mode"] == "C"}
    for arm in ORDER:
        counts = []
        for gate in ("C", "E"):
            backed = [x for x in data["samples"][arm] if x[gate]["backed"]]
            minimal = 0
            for entry in backed:
                i = entry["id"]
                cited = {e.id for e in references(TASKS[i - 1], selected[arm, i]).cited}
                choices = alternatives(labels[i - 1])
                if not any(target <= cited for target in choices):
                    raise ValueError("no complete support")
                minimal += cited in choices
            counts.extend([len(backed), minimal])
        yield [arm, *counts]


def cost_rows(data):
    for k in (*ORDER, "plan", "A", "B", "free_plan", "free"):
        s = data["costs"][k]
        yield [k, s["calls"], s["tokens_in"], s["tokens_out"],
               s["finish"].get("length", 0), triple(s["warm_us"]), triple(s["latency_ms"], 1000)]


def render(root, name):
    data = analyze(root / name)
    retained = json.loads((root / (name + "-results.json")).read_bytes())
    if data != retained:
        raise ValueError(f"{name}: retained evaluation differs from replay")
    role = [role_stats(root / f"{name}-{suffix}.jsonl.gz") for suffix in ("roles", "pair")]
    yield "# " + data["info"]["model"]
    yield ""
    yield "## Retrieval on known tasks; exact answers and positive grounded yield"
    yield ""
    yield from table(["Route", "R@4", "MRR", "nDCG", "Full", "EM/80",
                      "Known/58", "Unknown/22", "Backed/58"], metrics(data))
    yield "## Exact answers per slice"
    yield ""
    yield from table(["Route", "All roots", "Exact with all", "Missing roots",
                      "Exact despite missing"], bottleneck(data))
    yield from table(["Route", "Speaker", "Identity", "Time", "Story", "Inference", "Denied"], slices(data))
    yield "## Post-hoc minimum necessary transfer on known tasks, fixed target sets"
    yield ""
    yield from table(["Route", "Stratum", "Known", "All roots", "Exact", "Backed"], access_rows(data))
    yield "## Post-hoc paired C backed yield, percentage points on known tasks"
    yield ""
    yield from table(["Contrast", "N", "Families", "Delta", "95%"], grounded(data))
    yield "## Paired percentage points, cluster percentiles and wins/losses"
    yield ""
    yield from table(["Delta", "Recall", "95%", "W/L", "Answer", "95%", "W/L"], intervals(data))
    yield "## Receipt gates (no regeneration)"
    yield ""
    for k in ("A", "B", "R4"):
        yield f"- {k}: {number(data['by_arm'][k]['answer'])}/80 exact"
    yield ""
    yield from table(["Route", "Gate", "Admit", "Positive", "Backed", "Unbacked",
                      "Exact retained", "Lost exact positive"], gates(data))
    yield "## Citation sensitivity: complete vs exactly one listed set, no other roots"
    yield ""
    yield from table(["Route", "C backed", "C exact set", "E backed", "E exact set"],
                     citation_sets(root / name, data))
    yield "## Costs (R5 additionally pays plan; server times include queueing)"
    yield ""
    yield from table(["Arm", "Calls", "Input", "Output", "At cap", "Search µs 50/95/99",
                      "LLM s 50/95/99"], cost_rows(data))
    yield "## Separate roles probe"
    yield ""
    for key, stats in zip(("list", "pair"), role):
        yield (f"- {key}: {stats['cost']['calls']} calls, "
               f"{stats['cost']['tokens_in']} + {stats['cost']['tokens_out']} tokens")
        for system in ("rule", "model"):
            for item in stats["scores"][system]:
                yield (f"  - {system}, n={item['n']}: {item['hits']} exact positives, "
                       f"F1 {item['f1']:.3f}, {item['invalid']} invalid")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("model", choices=("q3", "q25"))
    args = parser.parse_args()
    print("\n".join(render(args.root, args.model)))
