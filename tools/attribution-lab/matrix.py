"""Executable deterministic matrix. Synthetic inputs only, no LLM dependency."""
from __future__ import annotations

import json
from collections import Counter
from dataclasses import asdict, replace
from itertools import product

from ledger import Basis, Decision, Index, Ledger, Policy, Source, decode, encode
from views import Inputs, KINDS, Query, Views, consequences

GROUP = Policy()
PRIVATE = Policy("private")


def require(ok, label):
    if not ok:
        raise AssertionError(label)


def rejects(action, label):
    try:
        action()
    except ValueError:
        return
    raise AssertionError(label)


def add(log, *rows):
    for row in rows:
        require(log.append(row), row.id)


def who(log, item, cut=None, policy=GROUP, role="wrote"):
    ans = log.resolve(item, role, len(log) if cut is None else cut, policy)
    return tuple(h.person for h in ans.hits)


def ids(hits):
    return [h.item for h in hits]


class Report:
    def __init__(self):
        self.rows = []
        self.counters = Counter()
        self.cases = {}
        self.logs = {}

    def check(self, case, log, item, expected, cut=None, policy=GROUP, role="wrote"):
        pinned = len(log) if cut is None else cut
        actual = who(log, item, pinned, policy, role)
        assign = sorted(set(actual) - set(expected))
        missing = sorted(set(expected) - set(actual))
        self.counters["false_transfers"] += len(assign)
        self.counters["misses"] += len(missing)
        self.counters["historical" if pinned < len(log) else "current"] += 1
        self.rows.append(dict(case=case, item=item, cut=pinned, audience=policy.audience,
                              role=role, expected=expected, actual=actual))
        require(not assign and not missing, self.rows[-1])

    def disclosure(self, actual, expected, label):
        self.counters["disclosure_probes"] += 1
        self.counters["disclosures"] += int(actual != expected)
        require(actual == expected, label)

    def verify(self, name, log, people, roles=("wrote",), policies=(GROUP,)):
        # At *every* commit including dates with multiple changes, not just end state.
        self.logs[name] = [encode(r) for r in log.order]
        for policy in policies:
            index = Index(log, policy)
            for person, role, cut in product(people, roles, range(len(log) + 1)):
                expected = log.scan(person, role, cut, policy)
                actual, route = index.lookup(person, role, cut, policy)
                require(route == "index", "unintentional fallback")
                self.counters["paired"] += 1
                self.counters["paired_positive"] += int(bool(expected))
                self.counters["id_mismatch"] += int(ids(actual) != ids(expected))
                self.counters["justification_mismatch"] += int(actual != expected)
                require(actual == expected, (name, policy, person, role, cut, actual, expected))


def book(report):
    log = Ledger()
    add(log, Source("work", 2020, 2010, "A: A on every page", kind="work", provider="library"),
        Source("edition", 2020, 2011, "printed A", signature="A", kind="edition",
               provider="library", parent="work"),
        Source("chapter", 2020, 2011, "excerpt", kind="chapter", parent="edition"),
        Basis("catalog", 2020, "import:1"),
        Decision("old", 2020, "work", "A", ("catalog",), start=2010, end=2011),
        Basis("rumor", 2024, "unverified:2"),
        Decision("maybe", 2024, "work", "B", ("rumor",), status="proposed"))
    old = log.at(2025)
    views = Views(log)
    q1, q2 = Query("A", kind="work"), Query("B", kind="work")
    warm = [views.prepare(q) for q in (q1, q2)]
    fixed = views.prepare(replace(q1, cut=old))
    require(ids(warm[0].bundle[0]) == ["work"] and not warm[1].bundle[0], "warm +/-")
    require(log.resolve("work", "wrote", old, GROUP).candidates == ("B",), "hypothesis")
    vec = Inputs()
    vec.update(log, "work", old, GROUP)
    before = len(vec.changed)
    add(log, Basis("manuscript", 2026, "archive:195", revision=3),
        Decision("new", 2026, "work", "B", ("manuscript",), start=2010, end=2011,
                 previous=("old", "maybe"), reason="dated manuscript"))
    require(views.query(q1) == ((), "scan") and ids(views.query(q2)[0]) == ["work"], "lag")
    for d in warm:
        require(views.release(d) is None, "release after a change")
    require(views.release(fixed) == fixed.bundle, "historical delivery")
    changed = views.publish()
    require(changed == {("A", "wrote"), ("B", "wrote")}, "both endpoints")
    require(len(views.invalidated) == 2 * len(KINDS), "all dependent views")
    require(not views.prepare(q1).bundle[0] and ids(views.prepare(q2).bundle[0]) == ["work"],
            "fresh answer")
    vec.update(log, "work", len(log), GROUP)
    require(vec.changed[before:] == [("text+author", "work")], "encoder input invalidation")
    report.check("not ingested", log, "work", (), log.at(2019))
    report.check("as of 2025", log, "work", ("A",), old)
    report.check("2010 as known now", log, "work", ("B",))
    report.check("signature retained", log, "edition", ("A",), role="signature")
    report.check("not inherited", log, "chapter", ())
    why = log.history("work", "wrote", len(log), GROUP)
    require(why[-1]["previous"] == ["old", "maybe"] and why[-1]["evidence"][0]["revision"] == 3
            and why[-1]["reason"] == "dated manuscript", "basis history")
    report.cases["book"] = dict(history=why, invalidations=len(views.invalidated),
                                changed_inputs=vec.changed[before:], lag="scan")
    report.verify("book", log, ("A", "B"), ("wrote", "signature"))
    return log


def conflicts(report):
    log = Ledger()
    add(log, Source("one", 1, 1, "A and B"), Basis("x", 1, "first"), Basis("y", 1, "second"),
        Decision("a", 1, "one", "A", ("x",)), Decision("b", 1, "one", "B", ("y",)))
    state = log.resolve("one", "wrote", len(log), GROUP)
    require(state.state == "disputed" and state.candidates == ("A", "B"), "not last wins")
    report.check("conflict", log, "one", ())
    add(log, Source("two", 2, 1, "joint work"),
        Decision("ja", 2, "two", "A", ("x",), joint="joint:1"),
        Decision("jb", 2, "two", "B", ("y",), joint="joint:1"),
        Decision("single", 2, "two", "C", ("x",), role="quoted"),
        Decision("topic", 2, "two", "D", ("y",), role="subject"))
    report.check("coauthors", log, "two", ("A", "B"))
    report.check("quoted", log, "two", ("C",), role="quoted")
    report.check("subject", log, "two", ("D",), role="subject")
    report.verify("conflicts", log, ("A", "B", "C", "D"), ("wrote", "quoted", "subject"))


def pair(report):
    log = Ledger()
    add(log, Source("46", 5, 5, "Сменил ник на Ветер. По-прежнему играю в оркестре.",
                    "pe3", "Ветер"),
        Source("47", 6, 6, "Мне нравится зелёный цвет.", "pe3", "Ветер"),
        Basis("e", 6, "club:prior"), Decision("46p", 6, "46", "p", ("e",)),
        Decision("47p", 6, "47", "p", ("e",)))
    first = len(log)
    add(log, Basis("not-p", 8, "club:correction"),
        Decision("withdraw", 8, "47", "p", ("not-p",), status="revoked",
                 previous=("47p",), reason="not the writer"))
    withdrawn = len(log)
    add(log, Basis("late", 12, "club:new", revision=2))
    late = Decision("47p2", 12, "47", "p2", ("late",), previous=("withdraw",),
                    start=6, end=7, reason="signed confirmation")
    add(log, late)
    require(not log.append(late), "duplicate must not advance")
    rejects(lambda: log.append(replace(late, person="p")), "conflicting duplicate")
    rejects(lambda: log.append(replace(late, id="stale", previous=("47p",))), "stale")
    rejects(lambda: log.append(replace(late, id="bad-clock", known=10)), "backdated")
    rejects(lambda: log.append(replace(late, id="bad", proof=("unknown",))), "evidence")
    for item in ("46", "47"):
        report.check("before", log, item, ("p",), first)
        report.check("negative only", log, item, ("p",) if item == "46" else (), withdrawn)
        report.check("late", log, item, ("p",) if item == "46" else ("p2",))
        report.check("observed", log, item, ("telegram/pe3",), role="sent")
    report.cases["pair"] = {"cuts": [first, withdrawn, len(log)], "duplicate": "no-op"}
    report.verify("pair", log, ("p", "p2", "telegram/pe3", "Ветер"),
                  ("wrote", "sent", "signature"))
    return log


def timeline(report):
    log = Ledger()
    days = (1, 4, 5, 6, 9, 10, 11, 12)
    for d in days:
        add(log, Source(f"m{d}", d, d, "hello", account="12345"))
    add(log, Source("owner-only", 12, 12, "hello", "other"),
        Basis("base", 12, "account record"),
        Decision("owner", 12, "telegram/other", "p", ("base",), role="controls"),
        Decision("prior", 12, "telegram/12345", "p", ("base",)))
    early = len(log)
    add(log, Basis("range", 15, "attestation"),
        Decision("loan", 15, "telegram/12345", "v", ("range",), start=5, end=11,
                 previous=("prior",), reason="explicit authorship for days 5-10"))
    mid = len(log)
    add(log, Basis("override", 16, "per-message"),
        Decision("individual", 16, "m9", "third", ("override",)))
    for d in days:
        expected = "v" if 5 <= d <= 10 else "p"
        report.check("as of 12", log, f"m{d}", ("p",), early)
        report.check("as of 15", log, f"m{d}", (expected,), mid)
        report.check("co-use", log, f"m{d}", ("third" if d == 9 else expected,))
    report.check("control", log, "owner-only", ("p",), role="controls")
    report.check("no implicit writer", log, "owner-only", ())
    report.verify("timeline", log, ("p", "v", "third"), ("wrote", "controls"))
    return log


def chains(report):
    log = Ledger()
    for i, method in enumerate(("telegram", "email")):
        add(log, Source(f"m{i}", 1, 1, "same address string", "123", provider=method))
    add(log, Basis("org", 1, "org"), Basis("id", 1, "id"), Basis("rec", 1, "rec"),
        Decision("ta", 1, "telegram/123", "A", ("org",)),
        Decision("eb", 1, "email/123", "B", ("org",)),
        Decision("ab1", 1, "A", "B", ("id",), role="same"),
        Decision("ab2", 1, "A", "B", ("rec",), role="same"))
    report.check("two grounds", log, "m1", ("A", "B"))
    add(log, Decision("drop1", 2, "A", "B", ("org",), role="same", status="revoked",
                      previous=("ab1",), reason="incorrect record"))
    report.check("one survives", log, "m1", ("A", "B"))
    support = log.resolve("m1", "wrote", len(log), GROUP).hits[0].grounds
    require("ab2" in support and "ab1" not in support, "remove only one basis")
    add(log, Decision("bc", 3, "B", "C", ("id",), role="same"),
        Source("m2", 4, 4, "after merge", "local"),
        Decision("c", 4, "m2", "C", ("rec",)))
    report.check("transitive", log, "m2", ("A", "B", "C"))
    add(log, Decision("ac", 5, "A", "C", ("rec",), role="same"),
        Decision("split", 6, "B", "C", ("org",), role="same", status="revoked",
                 previous=("bc",), reason="bad match"))
    report.check("independent A-C", log, "m2", ("A", "B", "C"))
    add(log, Decision("conflict", 7, "B", "C", ("org",), role="different"))
    require(log.resolve("m2", "wrote", len(log), GROUP).state == "disputed", "transitive dispute")
    report.check("identity dispute", log, "m2", ())
    add(log, Decision("drop2", 8, "A", "B", ("org",), role="same", status="revoked",
                      previous=("ab2",), reason="unconfirmed"))
    report.check("split B", log, "m1", ("B",))
    report.check("retained AC", log, "m2", ("A", "C"))
    add(log, Decision("drop3", 9, "A", "C", ("org",), role="same", status="revoked",
                      previous=("ac",), reason="not enough evidence"))
    report.check("original binding", log, "m2", ("C",))
    report.check("original telegram", log, "m0", ("telegram/123",), role="sent")
    report.check("original email", log, "m1", ("email/123",), role="sent")
    require(not log.component("A", 1, len(log), GROUP)[2], "no proof of difference from absence")
    report.verify("chains", log, ("A", "B", "C", "telegram/123", "email/123"), ("wrote", "sent"))
    return log


def access(report):
    log = Ledger()
    add(log, Source("group", 1, 1, "public", "forum"),
        Basis("base", 1, "group:2"),
        Decision("post", 1, "group", "A", ("base",)))
    public = Views(log)
    queries = [Query(p) for p in ("pen", "A", "B", "secret")]
    expected = [public.prepare(q) for q in queries]
    add(log, Source("dm", 2, 1, "private marker", "inbox", scope="private"),
        Basis("secret-basis", 2, "private marker", scope="private"),
        Decision("hidden", 2, "dm", "secret", ("secret-basis",), scope="private"),
        Decision("hidden2", 2, "A", "secret", ("secret-basis",), role="same"),
        Decision("alias", 2, "pen", "A", ("base",), role="alias", scope="private"),
        Decision("joint", 2, "pen", "B", ("secret-basis",), role="alias"),
        Decision("hidden3", 2, "group", "secret", ("secret-basis",), status="proposed"))
    public.publish()
    private = Views(log, PRIVATE)
    for check in (public, Views(log)):
        for q, before in zip(queries, expected):
            for actual, control, label in zip(check.prepare(q).bundle, before.bundle, KINDS):
                report.disclosure(actual, control, (q, label))
    report.disclosure(log.alias("pen", 1, len(log), GROUP), (), "alias")
    report.disclosure(log.history("dm", "wrote", len(log), GROUP), [], "reason")
    report.disclosure(log.resolve("group", "wrote", len(log), GROUP).candidates, (), "proposal")
    require({h.person for h in log.alias("pen", 1, len(log), PRIVATE)} == {"A", "B"},
            "private alias control")
    require("B" not in who(log, "group", policy=PRIVATE), "shared alias is not sameness")
    fixed = Query("A", cut=len(log))
    before = private.prepare(fixed)
    require(ids(before.bundle[0]) == ["dm", "group"], "private positive control")
    page, token = private.page(fixed, 1)
    require(ids(page) == ["dm"] and token, "private page")
    for field in ("dm", "hidden", "secret-basis", "hidden2"):
        denied = Policy("private", frozenset({field}), 2)
        restricted = Views(log, denied)
        report.disclosure(restricted.release(before), None, "release after revocation")
        report.disclosure(ids(restricted.query(fixed)[0]), ["group"], "historical rights")
        rejects(lambda: restricted.page(fixed, 1, token), "no inherited page rights")
        require(private.idx.lookup("A", "wrote", len(log), denied)[1] == "scan", "policy lag")
    private.move_policy(GROUP)
    report.disclosure(private.release(before), None, "changed audience")
    report.disclosure(private.prepare(fixed).bundle, public.prepare(fixed).bundle, "warm group")
    report.verify("access", log, ("A", "B", "secret"), policies=(GROUP, PRIVATE))
    return log


def pages(report):
    log = Ledger()
    add(log, Basis("e", 1, "library"))
    for i, person in enumerate("AAABBBB"):
        item = f"w{i}"
        add(log, Source(item, 1, 1, "printed A", signature="A", score=100 - i, kind="work"),
            Decision(f"d{i}", 1, item, person, ("e",)))
    v = Views(log)
    q = Query("B", kind="work")
    require(ids(v.query(replace(q, top=2))[0]) == ["w3", "w4"], "filter before top K")
    require(not [x for x in ("w0", "w1") if "B" in who(log, x)], "post-filter loses both")
    initial = len(log)
    p1, token = v.page(q, 2)
    require(ids(p1) == ["w3", "w4"] and token is not None, "page one")
    add(log, Decision("new", 2, "w6", "A", ("e",), previous=("d6",)),
        Decision("in", 2, "w1", "B", ("e",), previous=("d1",)))
    v.publish()
    p2, done = v.page(q, 2, token)
    require(ids(p2) == ["w5", "w6"] and done is None, "pinned second page")
    require(p1 + p2 == log.scan("B", "wrote", initial, GROUP), "no repeats or holes")
    require(ids(v.query(q)[0]) == ["w1", "w3", "w4", "w5"], "fresh enumeration")
    require(v.page(q, 2, token) == (p2, done), "idempotent page retry")
    rejects(lambda: v.page(Query("A"), 2, token), "different subject")
    rejects(lambda: v.page(q, 0), "zero-size page")
    rejects(lambda: v.query(replace(q, cut=len(log) + 1)), "future cut")
    rejects(lambda: v.query(replace(q, build="unknown-v2")), "unknown recipe")
    report.cases["pages"] = dict(pinned=ids(p1 + p2), latest=ids(v.query(q)[0]),
                                 role_first=ids(v.query(replace(q, top=2))[0]))
    report.verify("pages", log, ("A", "B"), ("wrote", "signature"))
    return log


def dependent(report):
    log = Ledger()
    add(log, Source("cat", 1, 1, "У меня кот Барсик, а моя сестра Ольга живёт в Омске."),
        Source("other", 1, 1, "Мой кот Барсик"), Basis("e", 1, "club"),
        Basis("e2", 1, "family"), Decision("p", 1, "cat", "p", ("e",)),
        Decision("p2", 1, "other", "p", ("e2",)),
        Decision("s", 1, "cat", "Olga", ("e",), role="subject"))
    early = len(log)
    old = consequences(log, "cat", early, GROUP)
    before = Views(log)
    warm = before.prepare(Query("p"))
    add(log, Basis("revised", 2, "correction"), Decision("r", 2, "cat", "v", ("revised",),
                                                         previous=("p",), reason="correction"))
    before.publish()
    require(before.release(warm) is None, "old dependent response")
    now = consequences(log, "cat", len(log), GROUP)
    report.check("still about Olga", log, "cat", ("Olga",), role="subject")
    report.check("cat speaker", log, "cat", ("v",))
    report.check("independent cat", log, "other", ("p",))
    for role, value in (("cat", "Barsik"), ("sibling", "Olga"), ("hypothesis:interest", "pets")):
        require(("p", role, value) in old and ("p", role, value) not in now
                and ("v", role, value) in now, "first-person dependency")
    city = "Olga", "reported-city", "Omsk"
    require([p for p, _ in old[city]] == ["p"] and [p for p, _ in now[city]] == ["v"],
            "reported, not established")
    independent = before.query(Query("p"))[0]
    require(ids(independent) == ["other"] and "e2@1" in independent[0].grounds, "independent")
    # Same author, new grounds: even a positive hit with unchanged ID must refresh.
    held = before.prepare(Query("v"))
    add(log, Basis("r2", 3, "revised", 2),
        Decision("replace-proof", 3, "cat", "v", ("r2",), previous=("r",)))
    before.publish()
    require(before.release(held) is None, "stale proof")
    report.cases["dependent"] = dict(old=list(old.items()), new=list(now.items()),
                                     independent=[asdict(x) for x in independent])
    report.verify("dependent", log, ("p", "v", "Olga"), ("subject", "wrote"))
    return log


def run():
    report = Report()
    for test in (book, conflicts, pair, timeline, chains, access, pages, dependent):
        test(report)
    return report


if __name__ == "__main__":
    print(json.dumps(vars(run()), ensure_ascii=True, sort_keys=True))
