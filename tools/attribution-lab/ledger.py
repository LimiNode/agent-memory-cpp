"""Synthetic attribution ledger. No production schema or identity authority."""
from __future__ import annotations

from bisect import bisect_right
from collections import defaultdict
from dataclasses import asdict, dataclass
import json

END = 99991232
ROLES = ("wrote", "controls", "quoted", "subject", "signature", "sent")
LINKS = ("same", "different", "alias")


@dataclass(frozen=True)
class Source:
    id: str
    known: int
    day: int
    text: str
    account: str = ""
    signature: str = ""
    kind: str = "message"
    parent: str = ""
    provider: str = "telegram"
    revision: int = 1
    scope: str = "group"
    score: int = 1

    def address(self):
        return f"{self.provider}/{self.account}" if self.account else ""


@dataclass(frozen=True)
class Basis:
    id: str
    known: int
    source: str
    revision: int = 1
    scope: str = "group"


@dataclass(frozen=True)
class Decision:
    id: str
    known: int
    target: str
    person: str
    proof: tuple[str, ...]
    role: str = "wrote"
    status: str = "accepted"
    start: int = 1
    end: int = END
    previous: tuple[str, ...] = ()
    reason: str = "attested"
    scope: str = "group"
    issuer: str = "curator"
    policy: str = "explicit-v1"
    joint: str = ""


Row = Source | Decision | Basis


@dataclass(frozen=True)
class Policy:
    audience: str = "group"
    denied: frozenset[str] = frozenset()
    revision: int = 1

    def sees(self, row):
        return (row.scope == "group" or row.scope == self.audience) and row.id not in self.denied


@dataclass(frozen=True, order=True)
class Hit:
    item: str
    person: str
    grounds: tuple[str, ...]


@dataclass(frozen=True)
class Answer:
    state: str
    hits: tuple[Hit, ...] = ()
    candidates: tuple[str, ...] = ()


def encode(row):
    return json.dumps([type(row).__name__, asdict(row)], sort_keys=True, ensure_ascii=False)


def decode(line):
    kind, data = json.loads(line)
    if kind == "Decision":
        for key in ("proof", "previous"):
            data[key] = tuple(data[key])
    return {"Source": Source, "Decision": Decision, "Basis": Basis}[kind](**data)


class Ledger:
    """Commit sequence is the cut. Equal knowledge dates need not be the same cut."""

    def __init__(self):
        self.rows = {}
        self.positions = {}
        self.clocks = []
        self.sources = {}
        self.subjects = defaultdict(set)
        self.rules = defaultdict(list)
        self.links = []
        self.successors = defaultdict(list)
        self.order = []

    def __len__(self):
        return len(self.order)

    def at(self, date):
        return bisect_right(self.clocks, date)

    def append(self, row: Row):
        if row.id in self.rows:
            if row == self.rows[row.id]:
                return False
            raise ValueError("revision ID reused")
        if not row.id or row.scope not in ("private", "group"):
            raise ValueError("invalid scope or id")
        if self.clocks and row.known < self.clocks[-1]:
            raise ValueError("cannot backdate knowledge; change valid time instead")
        if isinstance(row, Source):
            if row.day > row.known or row.revision < 1:
                raise ValueError("invalid observation clocks or revision")
            # Legacy fixtures use bare strings. Never alias two domains when
            # their spelling collides, regardless of observation order.
            address = row.address()
            if row.id in self.subjects or (address and (address in self.sources or address == row.id)):
                raise ValueError("ambiguous legacy record/account address")
            self.sources[row.id] = row
            if row.address():
                self.subjects[row.address()].add(row.id)
        elif isinstance(row, Basis):
            if not row.source or row.revision < 1:
                raise ValueError("missing evidence source or version")
        elif isinstance(row, Decision):
            self._validate(row)
            if row.role in LINKS:
                self.links.append(row)
            else:
                self.rules[row.target, row.role].append(row)
            for before in row.previous:
                self.successors[before].append(row)
        else:
            raise TypeError("not a ledger row")
        self.order.append(row)
        self.clocks.append(row.known)
        self.rows[row.id] = row
        self.positions[row.id] = len(self.order)
        return True

    def _validate(self, row):
        if (row.role not in (*LINKS, "wrote", "controls", "subject", "quoted")
                or row.status not in ("accepted", "proposed", "revoked")
                or not row.person or not row.target or not row.issuer or not row.reason
                or row.start >= row.end or row.policy != "explicit-v1"):
            raise ValueError("bad decision")
        if row.status == "revoked" and not row.previous:
            raise ValueError("nothing to revoke")
        if not row.proof or any(not isinstance(self.rows.get(p), Basis) for p in row.proof):
            raise ValueError("missing evidence revision")
        if row.role not in LINKS and row.target not in self.subjects and row.target not in self.sources:
            raise ValueError("no such target")
        if row.status == "proposed" and row.previous:
            raise ValueError("hypotheses cannot supersede decisions")
        for prior in row.previous:
            prev = self.rows.get(prior)
            if (not isinstance(prev, Decision) or (prev.role, prev.target) != (row.role, row.target)
                    or prev.start > row.start or prev.end < row.end
                    or (row.status == "revoked" and prev.person != row.person)):
                raise ValueError("incompatible predecessor")
            if any(r.start < row.end and row.start < r.end for r in self.successors[prior]):
                raise ValueError("stale predecessor")

    def visible(self, row, cut, policy):
        if self.positions[row.id] > cut or not policy.sees(row):
            return False
        if isinstance(row, Decision):
            return all(self.visible(self.rows[p], cut, policy) for p in row.proof)
        if isinstance(row, Basis) and row.source in self.sources:
            original = self.sources[row.source]
            return original.revision == row.revision and self.visible(original, cut, policy)
        return True

    def live(self, rules, day, cut, policy):
        rows = [r for r in rules if r.start <= day < r.end and self.visible(r, cut, policy)]
        retired = {p for r in rows for p in r.previous}
        return [r for r in rows if r.id not in retired and r.status != "revoked"]

    def grounds(self, decisions):
        out = set()
        for d in decisions:
            out.add(d.id)
            for ref in d.proof:
                b = self.rows[ref]
                out.add(f"{b.id}@{b.revision}")
        return tuple(sorted(out))

    def component(self, root, day, cut, policy):
        edges = [r for r in self.live(self.links, day, cut, policy)
                 if r.status == "accepted"]
        people = {root}
        pending = [root]
        adjacency = defaultdict(list)
        for link in edges:
            if link.role == "same":
                adjacency[link.target].append(link.person)
                adjacency[link.person].append(link.target)
        while pending:
            for other in adjacency[pending.pop()]:
                if other not in people:
                    people.add(other)
                    pending.append(other)
        support = [r for r in edges if r.role != "alias" and r.person in people and r.target in people]
        return people, support, any(r.role == "different" for r in support)

    def alias(self, name, day, cut, policy):
        # A shared byline is not an equivalence class.
        return tuple(sorted(Hit(name, r.person, self.grounds([r]))
                            for r in self.live(self.links, day, cut, policy)
                            if r.role == "alias" and r.target == name and r.status == "accepted"))

    def history(self, item, role, cut, policy):
        src = self.sources[item]
        if not self.visible(src, cut, policy):
            return []
        rows = [r for t in (item, src.address()) for r in self.rules.get((t, role), ())
                if r.start <= src.day < r.end and self.visible(r, cut, policy)]
        # Include every visible path that supported this answer at a prefix,
        # and visible retirement of such a path, even between two empty cuts.
        used = set()
        for prefix in range(self.positions[item], cut + 1):
            for hit in self.resolve(item, role, prefix, policy).hits:
                used.update(hit.grounds)
        rows.extend(link for link in self.links if link.start <= src.day < link.end
                    and self.visible(link, cut, policy)
                    and (link.id in used or used.intersection(link.previous)))
        allowed = {r.id for r in rows}
        return [dict(id=d.id, person=d.person, issuer=d.issuer, reason=d.reason, policy=d.policy,
                     status=d.status, start=d.start, end=d.end, known=d.known,
                     previous=[p for p in d.previous if p in allowed],
                     evidence=[asdict(self.rows[p]) for p in d.proof])
                for d in sorted(rows, key=lambda x: self.positions[x.id])]

    def resolve(self, item, role, cut, policy):
        if not 0 <= cut <= len(self):
            raise ValueError("unavailable cut")
        src = self.sources.get(item)
        if src is None or not self.visible(src, cut, policy):
            return Answer("unknown")
        source_ref = f"{src.id}@{src.revision}"
        if role in ("sent", "signature"):
            name = src.address() if role == "sent" else src.signature
            if name:
                return Answer("observed", (Hit(item, name, (source_ref,)),))
            return Answer("unknown")
        direct = self.rules.get((item, role), ())
        generic = self.rules.get((src.address(), role), ())
        exact = self.live(direct, src.day, cut, policy)
        base = self.live(generic, src.day, cut, policy)
        hypotheses = tuple(sorted({r.person for r in exact + base if r.status == "proposed"}))
        # A visible, withdrawn individual decision still excludes a generic default.
        specific = any(r.start <= src.day < r.end and r.status == "accepted" and
                       self.visible(r, cut, policy) for r in direct)
        active = [r for r in (exact if specific else base) if r.status == "accepted"]
        if not active:
            return Answer("unknown", candidates=hypotheses)
        raw = {d.person for d in active}
        components = {}
        for person in raw:
            people, edges, conflict = self.component(person, src.day, cut, policy)
            if conflict:
                return Answer("disputed", candidates=tuple(sorted(raw)))
            components[frozenset(people)] = edges
        if len(components) > 1 and role == "wrote":
            groups = {r.joint for r in active}
            if len(groups) != 1 or "" in groups:
                return Answer("disputed", candidates=tuple(sorted(raw)))
        hits = []
        for people, edges in components.items():
            support = [r for r in active if r.person in people] + edges
            grounds = (source_ref, *self.grounds(support))
            hits.extend(Hit(item, p, grounds) for p in people)
        return Answer("accepted", tuple(sorted(hits)), hypotheses)

    def scan(self, person, role, cut, policy):
        return tuple(sorted(h for item in self.sources
                            for h in self.resolve(item, role, cut, policy).hits
                            if h.person == person))

    def impacted(self, row):
        if isinstance(row, Source):
            return {row.id}
        if isinstance(row, Basis):
            return set()
        if row.role in LINKS:
            # Deliberately conservative: every in-range identity dependency may change.
            return {s.id for s in self.sources.values() if row.start <= s.day < row.end}
        ids = {row.target} if row.target in self.sources else self.subjects[row.target]
        return {i for i in ids if row.start <= self.sources[i].day < row.end}


class Index:
    """One audience. Versioned positive postings and explicit removals."""

    def __init__(self, ledger, policy):
        self.log, self.policy = ledger, policy
        self.watermark = 0
        self.postings = defaultdict(dict)
        self.current = {}
        self.changes = []
        self.refresh()

    def refresh(self):
        changed = set()
        while self.watermark < len(self.log):
            row = self.log.order[self.watermark]
            cut = self.watermark + 1
            targets = self.log.impacted(row)
            roles = (row.role,) if isinstance(row, Decision) and row.role not in LINKS else ROLES
            for item in sorted(targets):
                if self.log.positions[item] > cut:
                    continue
                for role in roles:
                    before = self.current.get((item, role), {})
                    answer = self.log.resolve(item, role, cut, self.policy)
                    after = {h.person: h for h in answer.hits}
                    for person in sorted(before.keys() | after.keys()):
                        if before.get(person) == after.get(person):
                            continue
                        versions = self.postings[person, role].setdefault(item, [])
                        versions.append((cut, after.get(person)))
                        changed.add((person, role))
                        self.changes.append((cut, item, role, person))
                    self.current[item, role] = after
            self.watermark = cut
        return changed

    def lookup(self, person, role, cut, policy):
        if policy != self.policy or cut > self.watermark:
            return self.log.scan(person, role, cut, policy), "scan"
        if cut < 0:
            raise ValueError("invalid cut")
        out = []
        for versions in self.postings.get((person, role), {}).values():
            pos = bisect_right(versions, cut, key=lambda pair: pair[0])
            if pos and versions[pos - 1][1] is not None:
                out.append(versions[pos - 1][1])
        return tuple(sorted(out)), "index"
