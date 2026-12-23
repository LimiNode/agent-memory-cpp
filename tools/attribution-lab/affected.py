"""A conservative reverse dependency screen for the fanout experiment."""
from collections import defaultdict
import json
from time import perf_counter_ns

from bench import fixture, summary
from ledger import Decision, Index, Ledger, LINKS, Policy, decode
from matrix import require, run


class Affected(Ledger):
    def __init__(self):
        super().__init__()
        self.targets = defaultdict(set)

    def append(self, row):
        if not super().append(row):
            return False
        if isinstance(row, Decision) and row.role not in LINKS:
            # Include retired assertions too. This is only an over-approximation.
            self.targets[row.person].add(row.target)
        return True

    def impacted(self, row):
        if not isinstance(row, Decision) or row.role not in LINKS:
            return super().impacted(row)
        if row.role == "alias":
            return set()  # Alias enumeration is a separate direct query.
        nodes = {row.target, row.person}
        # Use all historical same-person edges to cover both sides of splits.
        # Neither access nor resolution ever relies on this over-approximation.
        previous_size = 0
        while len(nodes) > previous_size:
            previous_size = len(nodes)
            for d in self.links:
                if d.role == "same" and (d.target in nodes or d.person in nodes):
                    nodes.update((d.target, d.person))
        items = set()
        for person in nodes:
            for t in self.targets.get(person, ()):
                if t in self.sources:
                    items.add(t)
                else:
                    items.update(self.subjects[t])
        return {i for i in items if row.start <= self.sources[i].day < row.end}


def crosscheck():
    checked = 0
    for name, rows in run().logs.items():
        for policy in (Policy(), Policy("private")):
            full, narrowed = Ledger(), Affected()
            left, right = Index(full, policy), Index(narrowed, policy)
            for line in rows:
                row = decode(line)
                full.append(row)
                narrowed.append(row)
                require(left.refresh() == right.refresh(), (name, row.id))
                require(left.postings == right.postings, (name, row.id, "all versions"))
                checked += 1
    return checked


def paired(n=2048, cycles=30):
    full, small = fixture(n), Affected()
    for r in full.order:
        small.append(r)
    views = {"full": Index(full, Policy()), "narrow": Index(small, Policy())}
    measurements = []
    for i in range(cycles):
        name = f"edge-{i}"
        for phase in ("join", "split"):
            known = 100 + len(measurements)
            row = Decision(name if phase == "join" else f"takeback-{i}", known,
                           "p0", "p1", ("first",), role="same",
                           status="accepted" if phase == "join" else "revoked",
                           previous=() if phase == "join" else (name,), reason=phase)
            timing = dict(phase=phase)
            for label in (("full", "narrow") if i % 2 else ("narrow", "full")):
                idx = views[label]
                start = perf_counter_ns()
                idx.log.append(row)
                idx.refresh()
                timing[label] = perf_counter_ns() - start
                timing[label + "_examined"] = len(idx.log.impacted(row))
            require(views["full"].postings == views["narrow"].postings, (i, phase))
            measurements.append(timing)
    return dict(n=n, candidate_targets=sum(map(len, small.targets.values())), rows=measurements,
                stats_us={p + "_" + label: summary([r[label] for r in measurements if r["phase"] == p])
                          for p in ("join", "split") for label in views})


if __name__ == "__main__":
    print(json.dumps(dict(prefix_checks=crosscheck(), paired=paired())))
