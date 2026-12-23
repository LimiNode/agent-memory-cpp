"""Laboratory projections; no transport, real user data, or model authority."""
from dataclasses import dataclass, replace
from hashlib import sha256

from ledger import Index, Policy


@dataclass(frozen=True)
class Query:
    who: str
    role: str = "wrote"
    kind: str = ""
    cut: int | None = None
    top: int | None = None
    build: str = "role-first-v1"


@dataclass(frozen=True)
class Cursor:
    """Private host-side state, not an externally visible token format."""
    query: Query
    pinned: int
    policy: Policy
    offset: int


@dataclass(frozen=True)
class Delivery:
    query: Query
    policy: Policy
    bundle: tuple


class Views:
    def __init__(self, ledger, policy=Policy()):
        self.log = ledger
        self.policy = policy
        self.idx = Index(ledger, policy)
        self.cache = {}
        self.invalidated = []

    def move_policy(self, policy):
        self.cache.clear()
        self.policy = policy
        self.idx = Index(self.log, policy)

    def publish(self):
        changed = self.idx.refresh()
        for key in list(self.cache):
            q, _ = key
            if (q.who, q.role) in changed and q.cut is None:
                self.invalidated.append(key)
                del self.cache[key]
        return changed

    def query(self, q):
        if q.build != "role-first-v1" or (q.top is not None and q.top < 1):
            raise ValueError("invalid query recipe")
        cut = len(self.log) if q.cut is None else q.cut
        hits, route = self.idx.lookup(q.who, q.role, cut, self.policy)
        scoped = [h for h in hits if not q.kind or self.log.sources[h.item].kind == q.kind]
        if q.top is not None:
            scoped.sort(key=lambda h: (-self.log.sources[h.item].score, h.item))
            scoped = scoped[:q.top]
        return tuple(scoped), route

    def page(self, q, size, cursor=None):
        if size < 1:
            raise ValueError("page size must be positive")
        if cursor is None:
            cursor = Cursor(q, len(self.log) if q.cut is None else q.cut, self.policy, 0)
        if cursor.query != q or cursor.policy != self.policy:
            raise ValueError("start a new authorized enumeration")
        hits, _ = self.query(replace(q, cut=cursor.pinned))
        end = cursor.offset + size
        more = replace(cursor, offset=end) if end < len(hits) else None
        return hits[cursor.offset:end], more

    def project(self, q, kind):
        # Do not reuse stale positive OR negative answers, even during lag.
        key = q, kind
        fresh = self.idx.watermark == len(self.log)
        if fresh and key in self.cache:
            return self.cache[key]
        hits, _ = self.query(q)
        if kind == "answer":
            result = hits
        elif kind == "card":
            result = tuple((h.item, self.log.sources[h.item].text, h.grounds) for h in hits)
        elif kind == "summary":
            result = len(hits), tuple(h.grounds for h in hits)
        elif kind == "plan":
            result = tuple(h.item for h in hits)
        elif kind == "context":
            result = tuple((h.person, self.log.sources[h.item].text, h.grounds) for h in hits)
        elif kind == "citations":
            result = tuple((h.item, h.grounds) for h in hits)
        else:
            raise ValueError("unknown projection")
        if fresh:
            self.cache[key] = result
        return result

    def prepare(self, q):
        return Delivery(q, self.policy, tuple(self.project(q, k) for k in KINDS))

    def release(self, message):
        # Host serializes recheck + dispatch. Even uncited planning inputs count.
        if self.policy != message.policy:
            return None
        fresh = self.prepare(message.query)
        return fresh.bundle if message == fresh else None


KINDS = ("answer", "card", "summary", "plan", "context", "citations")


def consequences(log, item, cut, policy):
    """Fixed annotations on the synthetic 'cat' item, not NLP."""
    result = {}
    for h in log.resolve(item, "wrote", cut, policy).hits:
        for predicate, value in (("cat", "Barsik"), ("sibling", "Olga"),
                                 ("hypothesis:interest", "pets")):
            result[h.person, predicate, value] = h.grounds
        # The speaker changes, not necessarily the referent or her city.
        result.setdefault(("Olga", "reported-city", "Omsk"), []).append((h.person, h.grounds))
    return result


class Inputs:
    """Count changed encoder inputs, not executed neural encodings."""
    def __init__(self):
        self.keys = {}
        self.changed = []

    def update(self, log, item, cut, policy):
        s = log.sources[item]
        if not log.visible(s, cut, policy):
            raise ValueError("unavailable source")
        names = [h.person for h in log.resolve(item, "wrote", cut, policy).hits]
        for kind, vals in (("text", [s.text]), ("text+author", [s.text, *names])):
            import json
            fingerprint = sha256(json.dumps([kind, s.revision, *vals]).encode()).hexdigest()
            if self.keys.get((kind, item)) != fingerprint:
                self.changed.append((kind, item))
                self.keys[kind, item] = fingerprint
