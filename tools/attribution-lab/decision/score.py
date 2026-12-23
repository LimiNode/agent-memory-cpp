"""Score immutable raw outputs. Case IDs, not seeds or order swaps, are the units."""
import argparse
import collections
import hashlib
import json
import math
import re
from pathlib import Path

from run_diagnostics import HERE, HOLDOUT


def lines(path):
    with path.open(encoding="utf-8") as f:
        return [json.loads(line) for line in f]


def quantile(values, q):
    if not values:
        return None
    return round(sorted(values)[math.ceil(len(values) * q) - 1], 3)


def decode(row, case, names):
    group = row["group"]
    output = row["response"]
    if group.startswith("kev"):
        label = output["answers"]["who"]["choice"]
        return ("?" if label == "unknown" else names["ABCD".index(label)]), None, label
    choice = output["choices"][0]
    if choice["finish_reason"] != "stop":
        return None, None, None
    s = choice["message"]["content"].strip()
    if group in ("name", "confirm-name"):
        return ("?" if s == "неизвестно" else s if s in names else None), None, s
    if group in ("enough", "confirm-gate"):
        return ({"да": "+", "нет": "?"}.get(s.lower())), None, s
    refs = None
    if group != "label":
        try:
            obj = json.loads(s)
            if set(obj) != {"answer", "refs"} or type(obj["refs"]) is not list:
                raise ValueError
            s, refs = obj["answer"], obj["refs"]
            if not isinstance(s, str) or not refs_ok(refs, len(case["facts"])):
                raise ValueError
        except (ValueError, KeyError, TypeError):
            return None, None, None
    token = "?" if group.endswith("?") or group.startswith("sample?") else "N"
    if s == token:
        return "?", refs, s
    if len(s) == 1 and s in "ABCD"[:len(names)]:
        return names["ABCD".index(s)], refs, s
    return None, refs, s


def refs_ok(refs, count):
    return (len(refs) <= 2 and all(type(v) is int and 1 <= v <= count for v in refs)
            and len(set(refs)) == len(refs))


def rules(case, names):
    # Deliberately simple high-precision baseline. No use of gold, ID or tag.
    matches = []
    for i, fact in enumerate(case["facts"], 1):
        for who in names:
            if re.fullmatch(rf"({re.escape(who)} (?:написал[аи]?|составил[аи]?|создал[аи]?) .+|"
                            rf".+ (?:написал[аи]?|составил[аи]?|создал[аи]?) {re.escape(who)})[.]", fact):
                number = re.findall(r"\d+", case["question"])
                if not number or all(n in fact for n in number):
                    matches.append((who, [i]))
    return matches[0] if len(matches) == 1 else ("?", [])


def contrast(data, left, right, cases):
    a, b = data[left], data[right]
    assert len(a) == len(b) == 48
    for x, y in zip(a, b):
        assert (x["id"], x["order"]) == (y["id"], y["order"])
    def normalized(row, key):
        refs = row["refs"]
        if refs is not None and key.rstrip("?").endswith("/facts-reversed"):
            n = len(cases[row["id"] - 1]["facts"])
            refs = [n + 1 - i for i in refs]
        return row["guess"], sorted(refs) if refs is not None else None
    changed = [(x, y) for x, y in zip(a, b)
               if right.rstrip("?").endswith("/facts-reversed")
               and cases[x["id"] - 1]["facts"] != cases[x["id"] - 1]["facts"][::-1]]
    return dict(n=len(a), same_choice=sum(x["guess"] == y["guess"] for x, y in zip(a, b)),
                nontrivial_fact_swaps=len(changed),
                swaps_same_choice=sum(x["guess"] == y["guess"] for x, y in changed),
                swaps_same_choice_refs=sum(normalized(x, left) == normalized(y, right) for x, y in changed),
                same_choice_raw_refs=sum((x["guess"], x["refs"]) == (y["guess"], y["refs"])
                                         for x, y in zip(a, b)),
                same_choice_refs=sum(normalized(x, left) == normalized(y, right) for x, y in zip(a, b)))


def log_contrast(logs):
    # The server reports top-k log probabilities, not all unmasked logits.
    # A missing option has no measured score; never replace it with zero.
    results = {}
    deltas = {}
    for code in ("?", "N"):
        group = [r for r in logs if r["group"] == "probs-" + code]
        scores = {(r["id"], r["order"]): {t["token"]: t["logprob"]
                  for t in r["token"]["top_logprobs"]} for r in group}
        assert len(scores) == len(group)
        diffs = {k: v["A"] - v["B"] for k, v in scores.items() if "A" in v and "B" in v}
        deltas[code] = diffs
        results[code] = dict(reported=len(scores), ab_measured=len(diffs),
                             abstain_reported=sum(code in v for v in scores.values()),
                             median_logprob_A_minus_B=quantile(list(diffs.values()), .5),
                             top=dict(collections.Counter(r["token"]["token"] for r in group)))
    x, y = deltas["?"], deltas["N"]
    paired = [y[k] - x[k] for k in x.keys() & y.keys()]
    results["paired"] = dict(n=len(paired), increased=sum(d > 0 for d in paired),
                             median_delta=quantile(paired, .5))
    return results


def stats(items):
    known = [r for r in items if r["gold"] != "?"]
    unknown = [r for r in items if r["gold"] == "?"]
    pairs = collections.defaultdict(list)
    for r in items:
        pairs[r["id"]].append(r["guess"])
    assert len(items) == 48 and set(pairs) == set(range(1, 25))
    assert {(r["id"], r["order"]) for r in items} == {(i, j) for i in pairs for j in (0, 1)}
    comparable = [p for p in pairs.values() if None not in p]
    return {
        "cases": len(pairs), "requests": len(items), "known": len(known), "unknown": len(unknown),
        "correct_known": sum(r["guess"] == r["gold"] for r in known),
        "known_with_refs": (sum(r["exact"] for r in known) if items[0]["supports_refs"] else None),
        "answered_known": sum(r["guess"] not in (None, "?") for r in known),
        "invalid_known": sum(r["guess"] is None for r in known),
        "correct_both_orders_known": sum(all(g == r["gold"] for g in pairs[r["id"]])
                                          for r in known if r["order"] == 0),
        "false_either_order_unknown": sum(any(g not in (None, "?") for g in pairs[r["id"]])
                                          for r in unknown if r["order"] == 0),
        "abstain_known": sum(r["guess"] == "?" for r in known),
        "false_unknown": sum(r["guess"] not in (None, "?") for r in unknown),
        "correct_unknown": sum(r["guess"] == "?" for r in unknown),
        "invalid": sum(r["guess"] is None for r in items),
        "answered": sum(r["guess"] not in (None, "?") for r in items),
        "valid_pairs": len(comparable), "changed": sum(p[0] != p[1] for p in comparable),
        "labels": dict(collections.Counter(r.get("label") for r in items if r.get("label") is not None)),
        "ms_p50": quantile([r["ms"] for r in items if "ms" in r], .50),
        "ms_p95": quantile([r["ms"] for r in items if "ms" in r], .95),
        "cpu_s": round(sum(r.get("cpu_s", 0) for r in items), 3),
        "peak_rss": max(r.get("rss", 0) for r in items)}


def evaluate(opt):
    if not __debug__:
        raise RuntimeError("Run with Python assertions enabled")
    holdout = (HERE / "holdout.json").read_bytes().replace(b"\r\n", b"\n")
    assert hashlib.sha256(holdout).hexdigest() == HOLDOUT
    confirm = json.loads(holdout)["cases"]
    base = json.loads(opt.cases.read_text(encoding="utf-8"))["cases"]
    data = collections.defaultdict(list)
    copies = collections.Counter()
    audit = collections.Counter()
    if (opt.root / "kev08").is_dir() and (opt.root / "kev08cpu").is_dir():
        first = lines(opt.root / "kev08/decisions.jsonl")
        repeat = lines(opt.root / "kev08cpu/decisions.jsonl")
        assert len(first) == len(repeat) == 144
        for a, b in zip(first, repeat):
            assert (a["group"],a["case"],a["order"],a["request"]) == (
                b["group"],b["case"],b["order"],b["request"])
            x, y = a["response"]["answers"], b["response"]["answers"]
            audit["kev_repeated"] += 1
            audit["kev_same_choice"] += x["who"]["choice"] == y["who"]["choice"]
            audit["kev_same_scores"] += x == y
    logs = []
    orig = lines(opt.root / "main/replay.jsonl")
    fresh = lines(opt.root / "main/fresh.jsonl")
    crossed = lines(opt.root / "main/crossed.jsonl")
    assert (len(orig), len(fresh), len(crossed)) == (96, 744, 384)
    rendered = lines(opt.root / "main/rendered.jsonl")
    assert len(rendered) == 96
    for old, new, template in zip(orig, fresh[24:120], rendered):
        key = ("group", "case", "order")
        assert all(old[k] == new[k] == template[k] for k in key)
        assert old["request"] == new["request"]
        prompt = old["request"]["messages"][0]["content"]
        assert template["rendered"]["prompt"] == (
            "<|im_start|>user\n" + prompt + "<|im_end|>\n<|im_start|>assistant\n<think>\n\n</think>\n\n")
        audit["same_template"] += 1
        audit["same_original"] += old["response"] == json.loads(new["response"]["choices"][0]["message"]["content"])
    extra = opt.root / "main/permutations.jsonl"
    permutations = lines(extra) if extra.is_file() else []
    if extra.is_file():
        assert len(permutations) == 192
        originals = [r for r in fresh if r["group"] == "base?"]
        repeats = [r for r in permutations if r["group"] == "repeat?"]
        assert len(repeats) == len(originals) == 48
        for a, b in zip(originals, repeats):
            assert (a["case"], a["order"], a["request"]) == (b["case"], b["order"], b["request"])
    collections_ = [("q3", fresh + crossed + permutations)]
    for directory in opt.model:
        rows = lines(opt.root / directory / "decisions.jsonl")
        collections_.append((directory, rows))
    for model, rows in collections_:
        for r in rows:
            g, order, idx = r["group"], r["order"], r["case"]
            if not g.startswith("kev"):
                raw = json.dumps(r["request"], ensure_ascii=False, sort_keys=True).encode("utf-8")
                if hashlib.sha256(raw).hexdigest() != r["sha256"]:
                    raise ValueError(f"{model}/{g}/{idx}/{order}: request mismatch")
                audit[model + "_requests_verified"] += 1
                reason = r["response"]["choices"][0]["finish_reason"]
                audit[model + "_finish_" + reason] += 1
            if g.startswith("copy"):
                expected = json.loads(r["request"]["messages"][0]["content"].splitlines()[-1])
                got = json.loads(r["response"]["choices"][0]["message"]["content"])
                copies[g + "-exact"] += got == expected
                copies[g + "-letter"] += got["answer"] == expected["answer"]
                copies[g + "-refs"] += got["refs"] == expected["refs"]
                continue
            if g.startswith("probs"):
                tokens = r["response"]["choices"][0].get("logprobs", {}).get("content", [])
                pos = next((t for t in tokens if t["token"].strip() in ["A", "B", "?", "N"]), None)
                if pos:
                    logs.append({"group": g, "id": idx, "order": order, "token": pos})
                continue
            held = "confirm" in g
            case = (confirm if held else base)[idx - 1]
            names = r.get("names", ["Анна","Борис"][::1-2*order])
            guess, refs, label = decode(r, case, names)
            gold = case["gold"]
            if g in ("enough", "confirm-gate") and gold != "?":
                gold = "+"
            required = case["refs"]
            if g.rstrip("?") == "facts-reversed":
                required = sorted(len(case["facts"]) + 1 - n for n in required)

            def save(key, answer, refs_, label_=None, cost=False):
                capable = (not g.startswith("kev") and g not in ("name", "confirm-name", "enough",
                           "confirm-gate", "label")) if cost else key.endswith("-rule")
                row = dict(id=idx, order=order, gold=gold, guess=answer, refs=refs_, label=label_,
                           supports_refs=capable,
                           exact=gold == answer and refs_ is not None and sorted(refs_) == sorted(required))
                if cost:
                    row.update(ms=r["ms"], cpu_s=r["cpu_s"], rss=r["rss"])
                data[key].append(row)

            save(model + "/" + g, guess, refs, label, True)
            if g in ("name", "confirm-name", "enough", "confirm-gate", "label"):
                choice = r["response"]["choices"][0]
                value = choice["message"]["content"].strip().removesuffix(".").strip()
                cleaned = dict(r, response={"choices": [dict(choice, message={"content": value})]})
                norm, proof, letter = decode(cleaned, case, names)
                save(model + "/" + g + "-dot", norm, proof, letter, True)
            if g.startswith("kev"):
                gate = r["response"]["answers"]["enough"]["noul"]
                save(model + "/" + g + "-gated", guess if gate >= .5 else "?", None, cost=True)
            if model == "q3" and g in ("base?", "confirm-?"):
                prefix = "rule/" + ("confirm-" if held else "base-")
                for name, result in (("alwaysA", names[0]), ("first", names[0]), ("unknown", "?")):
                    save(prefix + name, result, None)
                pred, proof = rules(case, names)
                save(prefix + "rule", pred, proof)
            if model == "q3" and g == "reverse-list":
                save("rule/reverse-first", names[1], None)
                save("rule/reverse-A", names[0], None)
    for suffix in ("", "-dot"):
        for g, gate in (("base?", "enough"), ("confirm-?", "confirm-gate")):
            answers = data["q3/" + g]
            decisions = data["q3/" + gate + suffix]
            assert len(answers) == len(decisions) == 48
            for row, choice in zip(answers, decisions):
                assert (row["id"], row["order"]) == (choice["id"], choice["order"])
                case = (confirm if g.startswith("confirm") else base)[row["id"] - 1]
                names = case.get("names", ["Анна", "Борис"])
                # Exploratory: additionally require a unique statement from
                # the independent direct-pattern baseline and its actual line.
                literal, indices = rules(case, names)
                for label in ("gate-only", "staged", "direct-check"):
                    include = (choice["guess"] == "+" and row["guess"] not in (None, "?")
                               and (label == "gate-only" or bool(row["refs"])))
                    if label == "direct-check":
                        include = include and row["guess"] == literal and sorted(row["refs"]) == indices
                    # Recorded cost is for both calls, even if an online
                    # implementation would short-circuit after a rejection.
                    result = dict(row, ms=row["ms"] + choice["ms"], cpu_s=row["cpu_s"] + choice["cpu_s"],
                                  rss=max(row["rss"], choice["rss"]))
                    if not include:
                        result.update(guess="?", refs=[], label=None, exact=row["gold"] == "?")
                    data["q3/" + g + "-" + label + suffix].append(result)
    comparisons = [(x, y) for x, y in (("base?", "shared?"), ("baseN", "sharedN"),
                    ("shared?", "sharedN"), ("same-prompt-?", "same-prompt-N"),
                    ("baseN", "reverse-list"), ("baseN", "reverse-enum"), ("baseN", "facts-reversed"))]
    if permutations:
        comparisons += [("base?", g) for g in ("repeat?", "reverse-list?", "reverse-enum?", "facts-reversed?")]
    return dict(audit=audit, copy=copies, metrics={k: stats(v) for k,v in data.items()}, scores=data,
                logprobs=logs, log_contrast=log_contrast(logs),
                contrasts={x + " vs " + y: contrast(data, "q3/" + x, "q3/" + y, base) for x,y in comparisons})


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("cases", type=Path)
    p.add_argument("root", type=Path)
    p.add_argument("output", type=Path)
    p.add_argument("model", nargs="*")
    with (opt := p.parse_args()).output.open("x", encoding="utf-8") as file:
        json.dump(evaluate(opt), file, ensure_ascii=False, indent=2)
