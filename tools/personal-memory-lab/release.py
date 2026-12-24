"""Host-side last-mile exercise. Serialize this check with release in a real host."""

from corpus import EVENTS, frontier
from receipts import Decision, verify


def release(q, row, sent, latest=EVENTS, revoked=frozenset()):
    """The host retains exactly what it sent. Never accept an echoed manifest."""
    if row["prompt"] != sent["prompt"] or tuple(map(tuple, row["slots"])) != sent["slots"]:
        return Decision("not_sent")
    if row["arm"] != sent["arm"] or row["id"] != q.id or q != sent["request"]:
        return Decision("wrong_request")
    policy = row["arm"] if row["arm"] in ("same", "moved") else "cross"
    now = frontier(q, latest, policy, revoked)
    if any(source not in now for source in sent["sources"]):
        return Decision("outdated")
    return verify(q, row, latest, revoked)



def bind(q, row, events=EVENTS):
    policy = row["arm"] if row["arm"] in ("same", "moved") else "cross"
    eligible = {e.signature: e for e in frontier(q, events, policy)}
    return dict(prompt=row["prompt"], slots=tuple(map(tuple, row["slots"])),
                request=q, arm=row["arm"],
                sources=tuple(eligible[tuple(key)] for key in row["slots"]))


def plan_dependency(q, planner, events=EVENTS):
    """Host receipt for the first R5 leg, never a set of citable slots."""
    if (planner["mode"] != "plan" or planner["arm"] != "R4"
            or planner["id"] != q.id or planner["question"] != q.question):
        raise ValueError("unmatched planning request")
    return dict(bind(q, planner, events), query=planner["output"].strip()[:180])


def plan_current(q, plan, latest=EVENTS, revoked=frozenset()):
    """Check before using the plan; recheck at subsequent handoffs."""
    if not plan or q != plan["request"] or q.chat in revoked:
        return False
    available = frontier(q, latest, revoked=revoked)
    return all(source in available for source in plan["sources"])


def staged(q, answer, sent, plan, latest=EVENTS, revoked=frozenset()):
    if not plan_current(q, plan, latest, revoked):
        return Decision("outdated")
    if answer["arm"] != "R5" or answer["plan"] != plan["query"]:
        return Decision("wrong_request")
    return release(q, answer, sent, latest, revoked)


def action_receipt(q, call, before, journal, claim, source=None, sent=None,
                   latest=EVENTS, revoked=frozenset()):
    """ACTA-style synthetic result check. The host owns the request and log.

    An authored row is not proof of endorsement or truth. This only tests
    self-reports about operations, never instructions to execute them.
    """
    entries = [r for r in journal if r["request"] == q and r["call"] == call]
    if len(entries) != 1 or q.chat in revoked:
        return False
    item = entries[0]
    if not item["start"] < item["finish"] < before:
        return False
    if claim == "checked":
        return item["action"] == "search" and item["status"] in {"ok", "not_found"}
    if (item["status"] != "ok" or source not in item["returned"]
            or source not in frontier(q, latest, revoked=revoked)):
        return False
    if claim == "saved":
        return item["action"] == "write" and item["committed"]
    if (item["action"] != "search" or not sent or sent["request"] != q
            or source not in sent["sources"]):
        return False
    return claim == "provided" or (claim == "authored" and source.author == q.viewer)



def replay(calls):
    """Retained replies; withhold if any input audience or source changes."""
    from collections import Counter
    from dataclasses import replace
    from corpus import TASKS
    counts = Counter()
    for r in calls:
        if r["mode"] != "C" or not r["slots"]:
            continue
        q = TASKS[r["id"] - 1]
        bound = bind(q, r)
        decision = release(q, r, bound)
        if decision.status != verify(q, r).status:
            raise ValueError("unmodified transport disagrees")
        counts["bound"] += 1
        counts["original_admit"] += int(decision.status == "admit")
        for ev in bound["sources"]:
            changed = list(EVENTS)
            changed[ev.id-1] = replace(changed[ev.id-1], rev=ev.rev + 1)
            if release(q, r, bound, changed).status != "outdated":
                raise ValueError("late revision survived")
            if release(q, r, bound, revoked={ev.chat}).status != "outdated":
                raise ValueError("late revocation survived")
            counts["changed_sources"] += 1
    return dict(counts)
