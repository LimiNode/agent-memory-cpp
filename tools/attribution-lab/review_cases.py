"""Independent expectations for review counterexamples, not a second solver."""
from ledger import Basis, Decision, Ledger, Policy, Source
from views import Views, Query, consequences


def check(ok, label):
    if not ok:
        raise AssertionError(label)


def run():
    for reverse in [False, True]:
        log = Ledger()
        rows = [Source("msg", 1, 1, "x", "123"), Source("telegram/123", 1, 1, "y", "456")]
        log.append(rows[reverse])
        try:
            log.append(rows[not reverse])
        except ValueError as ex:
            check("ambiguous" in str(ex) and len(log) == 1, "no partial insertion")
        else:
            raise AssertionError("ambiguous legacy spelling accepted")
    log = Ledger()
    add = log.append
    add(Source("msg", 1, 1, "a message", "123"))
    add(Source("original", 1, 1, "a source"))
    add(Basis("proof", 1, "original"))
    add(Decision("default", 1, "telegram/123", "A", ("proof",)))
    add(Decision("proposal", 2, "msg", "B", ("proof",), status="proposed"))
    add(Decision("dismiss", 3, "msg", "B", ("proof",), status="revoked", previous=("proposal",)))
    group = Policy()
    denied = Policy(denied=frozenset({"original"}), revision=2)
    views = Views(log)
    check([h.person for h in log.resolve("msg", "wrote", len(log), group).hits] == ["A"], "withdraw proposal")
    prepared = views.prepare(Query("A"))
    views.move_policy(denied)
    check(not log.resolve("msg", "wrote", len(log), denied).hits, "source closed")
    check(not log.history("msg", "wrote", len(log), denied), "history closed")
    check(views.release(prepared) is None, "prepared context")
    add(Decision("same", 4, "A", "B", ("proof",), role="same"))
    city = "Olga", "reported-city", "Omsk"
    check([x for x, _ in consequences(log, "msg", len(log), group)[city]] == ["A", "B"], "aliases")
    add(Decision("split", 5, "A", "B", ("proof",), role="same", status="revoked", previous=("same",)))
    events = [d["id"] for d in log.history("msg", "wrote", len(log), group)]
    check("same" in events and "split" in events, "both indirect causes")
    add(Decision("jointA", 6, "msg", "A", ("proof",), joint="authors"))
    add(Decision("jointB", 6, "msg", "B", ("proof",), joint="authors"))
    check([x for x, _ in consequences(log, "msg", len(log), group)[city]] == ["A", "B"], "coauthors")
    print("PASS both collision orders, proposal, closed origin, two links, Olga aliases and coauthors")


if __name__ == "__main__":
    run()
