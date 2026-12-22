"""Directional microbenchmark, not a production or end-to-end search SLA."""
import json
import math
import platform
import random
from time import perf_counter_ns

from ledger import Basis, Decision, Hit, Index, Ledger, Policy, Source
from matrix import require


def measure(fn, *args):
    start = perf_counter_ns()
    result = fn(*args)
    return result, perf_counter_ns() - start


def summary(samples):
    ordered = sorted(samples)
    return dict(n=len(samples), p50_us=ordered[math.ceil(0.5 * len(samples)) - 1] / 1000,
                p95_us=ordered[math.ceil(0.95 * len(samples)) - 1] / 1000)


def fixture(n):
    log = Ledger()
    log.append(Basis("first", 1, "origin"))
    for i in range(n):
        item = f"m{i:05}"
        log.append(Source(item, 1, 1, "synthetic text", f"a{i % 64}"))
        log.append(Decision(f"d{i}", 1, item, f"p{i % 64}", ("first",)))
    return log


def one(n, repetitions, seed):
    rng = random.Random(seed)
    log, build_ns = measure(fixture, n)
    policy = Policy()
    index, index_ns = measure(Index, log, policy)
    initial = len(log)
    order = rng.sample(range(n), repetitions)
    updates = []
    queries = []
    transfers = {}
    for i in order:
        num = len(updates) + 2
        item = f"m{i:05}"
        before, after = f"p{i % 64}", f"p{(i + 1) % 64}"
        add = Basis(f"b{i}", num, "late")
        correction = Decision(f"r{i}", num, item, after, (add.id,), previous=(f"d{i}",))
        start = perf_counter_ns()
        log.append(add)
        log.append(correction)
        middle = perf_counter_ns()
        changed = index.refresh()
        end = perf_counter_ns()
        require(changed == {(before, "wrote"), (after, "wrote")}, "wrong invalidation")
        transfers[i] = len(log)
        updates.append(dict(item=i, previous=before, new=after, append_ns=middle-start,
                            maintain_ns=end-middle, total_ns=end-start, cut=len(log)))
    for i in range(3):
        log.scan(f"p{i}", "wrote", len(log), policy)
        index.lookup(f"p{i}", "wrote", len(log), policy)
    tasks = [(f"p{i % 64}", cut) for i in order for cut in
             (len(log), initial + 2 * rng.randrange(repetitions))]
    rng.shuffle(tasks)
    for k, (who, cut) in enumerate(tasks):
        args = who, "wrote", cut, policy
        if k % 2:
            slow, read_ns = measure(log.scan, *args)
            (fast, route), lookup_ns = measure(index.lookup, *args)
        else:
            (fast, route), lookup_ns = measure(index.lookup, *args)
            slow, read_ns = measure(log.scan, *args)
        # Closed-form fixture truth, independent of resolution and of the index.
        truth = []
        target = int(who[1:])
        for j in range(n):
            moved = j in transfers and transfers[j] <= cut
            if (j + int(moved)) % 64 == target:
                ref = f"m{j:05}"
                grounds = (f"b{j}@1", f"r{j}") if moved else (f"d{j}", "first@1")
                truth.append(Hit(ref, who, (ref + "@1", *grounds)))
        require(route == "index" and fast == slow == tuple(truth), (n, who, cut))
        queries.append(dict(who=who, cut=cut, kind="current" if cut == len(log) else "history",
                            scan_ns=read_ns, index_ns=lookup_ns, matches=len(fast),
                            index_first=k % 2 == 0))
    stats = {label: summary([x[label] for x in updates])
             for label in ("append_ns", "maintain_ns", "total_ns")}
    for label in ("scan_ns", "index_ns"):
        for kind in ("history", "current"):
            stats[kind + "_" + label] = summary(
                [x[label] for x in queries if x["kind"] == kind])
    return dict(n=n, seed=seed, build_ns=build_ns, index_ns=index_ns, updates=updates,
                queries=queries, stats_us=stats, deltas=len(index.changes) - 2 * n)


if __name__ == "__main__":
    print(json.dumps(dict(system=platform.platform(), python=platform.python_version(),
                          results=[one(n, 100, 20261222) for n in (128, 2048, 8192)])))
