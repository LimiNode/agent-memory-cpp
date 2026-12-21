"""Separate phrasing challenges written after the main extraction panel."""

from corpus import Event, read
from projection import derive, extract
from proof import licensed


def score(extractor=extract):
    expected, got, facts = {}, {}, {}
    for r, label in zip(read("wording"), read("transfer"), strict=True):
        assert r["id"] == label["id"]
        r.update(label)
        i = int(r["id"])
        e = Event(i, 1, 1, r["chat"], r["account"], r["text"])
        if r["subjects"] != "-":
            expected[i] = tuple(r["subjects"].split(",")), r["origin"], r["topic"], r["state"]
        f = extractor(e)
        if f:
            facts[i] = f
            got[i] = (f.subjects, f.origin, f.topic, f.state)
    accuracy = sum(expected.get(i) == value for i, value in got.items())
    errors = sorted(i for i in expected.keys() | got.keys() if expected.get(i) != got.get(i))
    proofs = [tuple(e.id for e in p.roots) for p in derive(list(facts.values()))]
    guarded = [tuple(e.id for e in p.roots)
               for p in licensed(list(facts.values()), [f.source for f in facts.values()])]
    return dict(correct=accuracy, predicted=len(got), expected=len(expected), errors=errors,
                guarded=guarded,
                f1=2 * accuracy / (len(got) + len(expected)), pairs=proofs)


if __name__ == "__main__":
    print(score())
