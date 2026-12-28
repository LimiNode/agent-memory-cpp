"""Emit host-normalized tokens and a reference BM25 ordering, no model needed."""

import sys
from pathlib import Path

from ablate import authorized
from corpus import EVENTS, TASKS
from search import K, lexical, words


def lines():
    for q in TASKS:
        visible = [e for e in EVENTS if authorized(q, e)]
        tokens = " ".join(sorted(set(words(q.question))))
        scores = lexical(tokens, [e.text for e in visible])
        ids = sorted(range(len(scores)), key=lambda i: (-scores[i], visible[i].id))
        known = [str(visible[i].id) for i in ids[:K] if scores[i] > 0]
        yield f"{q.id}\t{tokens}\t{' '.join(known)}\t{len(visible)}"
        for e in visible:
            yield f"{e.id}\t{' '.join(words(e.text))}"


if __name__ == "__main__":
    with Path(sys.argv[1]).open("x", encoding="utf-8", newline="\n") as out:
        for line in lines():
            print(line, file=out)
