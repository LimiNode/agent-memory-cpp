"""Separate constrained attribution probe. No reference labels enter the prompt."""

import argparse
import concurrent.futures
import gzip
import json
import random
from pathlib import Path

from corpus import EVENTS, NAMES, Event, read
from local_model import encode, serve
from projection import extract
from receipts import parse

PEOPLE = tuple(NAMES)
KINDS = {"self", "report", "hypothesis", "conditional", "quote", "retelling", "unknown"}


def panel():
    # Project test inputs only; no question or prior memory.
    yield from EVENTS
    for row in read("wording"):
        yield Event(int(row["id"]), 1, 1, row["chat"], row["account"], row["text"])


def ask(e):
    def person(i):
        return f"{NAMES[i]}({PEOPLE.index(i)+1})" if i else "не подтверждён"
    options = ", ".join(person(i) for i in PEOPLE)
    note = ("В клубе несколько разных Петь, не выбирай одного по имени." if e.chat == "club"
            else "В этой группе одно имя Петя обозначает Петю(1).")
    return (f"Участники: {options}. {note}\n"
            f"Автор: {person(e.author)}. Сообщение: {e.text}\n"
            "О ком сведения? В refs укажи номера субъектов в порядке упоминания, "
            "а не просто автора. В answer укажи тип: self (о себе), report (о другом), "
            "hypothesis (гипотеза), conditional (условие), quote (цитата), "
            "retelling (пересказ). Если субъект неясен или факта нет: unknown и [].")


def run(args):
    items = list(panel())
    random.Random(331).shuffle(items)
    with serve(args.server, args.model) as llm:
        def call(e):
            return dict(id=e.id, mode="C", **llm.complete(ask(e)))
        with gzip.open(args.output, "xb") as target, concurrent.futures.ThreadPoolExecutor(4) as pool:
            for n, result in enumerate(pool.map(call, items), 1):
                target.write(encode(result) + b"\n")
                if n % 20 == 0:
                    print(n, "/", len(items), flush=True)



def evaluate(file):
    from evaluate import costs
    with gzip.open(file, "rt", encoding="utf-8") as stream:
        calls = [json.loads(line) for line in stream]
    mapping = {e.id: e for e in panel()}
    assert len(mapping) == len(calls) and set(mapping) == {c["id"] for c in calls}
    truth, rule, model = {}, {}, {}
    for r in read("extraction") + read("transfer"):
        if r["subjects"] != "-":
            truth[int(r["id"])] = (r["origin"], tuple(r["subjects"].split(",")))
    for c in calls:
        i = c["id"]
        e = mapping[i]
        assert c["prompt"] == ask(e)
        if f := extract(e):
            rule[i] = (f.origin, f.subjects)
        origin, refs = parse(c)
        if not (origin == "unknown" and refs == []):
            valid = (origin in KINDS and refs and all(type(k) is int and 1 <= k <= len(PEOPLE)
                                                     for k in refs))
            model[i] = (origin, tuple(PEOPLE[k-1] for k in refs)) if valid else ("invalid", ())

    def stats(system, keys):
        got = [i for i in keys if i in system]
        expected = [i for i in keys if i in truth]
        hits = [i for i in got if system[i] == truth.get(i)]
        return dict(n=len(keys), got=len(got), expected=len(expected), hits=len(hits),
                    invalid=sum(system[i][0] == "invalid" for i in got),
                    f1=2 * len(hits) / (len(got) + len(expected)),
                    wrong=[i for i in keys if truth.get(i) != system.get(i)])

    return dict(cost=costs([dict(c, search_us=0, chars=len(c["prompt"])) for c in calls]),
                scores={name: [stats(s, keys) for keys in [range(1, 82), range(101, 149)]]
                        for name, s in (("rule", rule), ("model", model))})



if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("server", "model", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    run(parser.parse_args())
