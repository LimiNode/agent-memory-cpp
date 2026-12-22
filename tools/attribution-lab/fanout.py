"""Exercise hot accounts and entity edits separately from one-event changes."""
import json
from time import perf_counter_ns

from bench import fixture, summary
from ledger import Decision, Index, Policy
from matrix import require


def run(n, cycles):
    log = fixture(n)
    policy = Policy()
    index = Index(log, policy)
    rows = []
    for attempt in range(cycles):
        name = f"edge-{attempt}"
        for phase in ("join", "split"):
            known = 100 + len(rows)
            before = len(index.changes)
            d = Decision(name if phase == "join" else f"takeback-{attempt}", known,
                         "p0", "p1", ("first",), role="same",
                         status="accepted" if phase == "join" else "revoked",
                         previous=() if phase == "join" else (name,), reason=phase)
            examined = len(log.impacted(d))
            start = perf_counter_ns()
            log.append(d)
            mid = perf_counter_ns()
            changed = index.refresh()
            end = perf_counter_ns()
            writes = index.changes[before:]
            unique = len({item for _, item, _, _ in writes})
            require(changed == {("p0", "wrote"), ("p1", "wrote")}, "endpoint set")
            require(unique == n // 32 and len(writes) == 2 * unique, "proof-only and membership")
            for who in ("p0", "p1", "p2"):
                actual, _ = index.lookup(who, "wrote", len(log), policy)
                expected = log.scan(who, "wrote", len(log), policy)
                require(actual == expected, "scan vs index")
                count = n // (32 if who != "p2" and phase == "join" else 64)
                require(len(actual) == count, "analytical group size")
            rows.append(dict(phase=phase, examined=examined, unique=unique, deltas=len(writes),
                             append_ns=mid-start, total_ns=end-start))
    return dict(n=n, rows=rows, stats_us={p: summary([r["total_ns"] for r in rows if r["phase"] == p])
                                         for p in ("join", "split")})


if __name__ == "__main__":
    print(json.dumps([run(n, 30) for n in (128, 2048)]))
