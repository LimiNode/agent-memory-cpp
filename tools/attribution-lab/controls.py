"""Additional independent controls: signatures, intervals and shared bylines."""
import json
from unicodedata import normalize

from ledger import Basis, Decision, Ledger, Policy, Source
from matrix import add, require
from views import Query, Views


def printed(log, needle, cut, policy):
    def fold(s):
        return normalize("NFC", s.casefold())

    return [(s.id, "printed-signature", s.signature) for s in log.sources.values()
            if log.visible(s, cut, policy) and fold(needle) in fold(s.signature)]


def run():
    log = Ledger()
    add(log, Source("work", 2020, 2010, "A. Иванов / A. Иванов", kind="work"),
        Source("ed", 2020, 2011, "cover", signature="А. Иванов", kind="edition", parent="work"),
        Source("hidden", 2020, 2011, "diary", signature="А. Иванов", scope="private"),
        Basis("e", 2020, "catalog"), Decision("issued", 2020, "work", "Ivanov", ("e",)))
    v = Views(log)
    old = len(log)
    same_day = Query("Ivanov", cut=old)
    add(log, Basis("e2", 2020, "handwriting"),
        Decision("correction", 2020, "work", "Petrov", ("e2",), previous=("issued",),
                 reason="manuscript"))
    v.publish()
    result = printed(log, "ивАН", len(log), Policy())
    require(result == [("ed", "printed-signature", "А. Иванов")], "printed-only match")
    require(v.query(same_day)[0] and not v.query(Query("Ivanov"))[0], "same-day cuts")
    log2 = Ledger()
    add(log2, Source("msg", 1, 1, "self report", "shared"),
        Basis("e", 1, "a"), Decision("account", 1, "telegram/shared", "A", ("e",)),
        Decision("event", 2, "msg", "B", ("e",)),
        Decision("takeback", 3, "msg", "B", ("e",), status="revoked", previous=("event",),
                 reason="uncertain"))
    v2 = Views(log2)
    require(not v2.query(Query("A"))[0] and not v2.query(Query("B"))[0], "no fallback")
    require(v2.query(Query("A", cut=3))[0] and v2.query(Query("B", cut=4))[0], "older cuts")
    # Same surface string stands for two writers. Never propagate their other works.
    add(log2, Decision("alias-a", 4, "name", "A", ("e",), role="alias"),
        Decision("alias-b", 4, "name", "B", ("e",), role="alias"),
        Source("new", 5, 5, "new work", signature="name"),
        Decision("author", 5, "new", "A", ("e",)))
    v2.publish()
    require(len(log2.alias("name", 5, len(log2), Policy())) == 2, "shared alias")
    require([h.item for h in v2.query(Query("A"))[0]] == ["new"] and
            not v2.query(Query("B"))[0], "alias not equivalence")
    return dict(result="PASS", signature=result, same_day=[old, len(log)],
                rejected_default=True, alias_separate=True)


if __name__ == "__main__":
    print(json.dumps(run(), ensure_ascii=True, sort_keys=True))
