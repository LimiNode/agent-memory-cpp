"""Outside calibration: exact two-hop citations in the pinned guide tree."""

from collections import Counter, defaultdict
from hashlib import sha1, sha256
import json
from pathlib import Path
import re
import subprocess


ROOT = Path(__file__).resolve().parent
PIN = "5f868beba8dcfcced86146e4b04d7dcfc42e71b0"
TREE = "e3a8d85e3415bb1ff1fa793f989c7d1d763853a3"
ARMS = ("original_derived", "multi_query", "role", "reference_join", "adjacency", "ppr", "spread", "beam")
LIMITS = {"lookups": 48, "entries": 384, "opens": 4, "bytes": 512 * 1024, "steps": 768}
LINK = re.compile(rb"\[[^\]\n]+\]\((?:\./)?([a-zA-Z0-9._-]+\.md)(?:#[^ )\n]+)?\)")


def require(ok, text):
    if not ok:
        raise ValueError(text)


def git(*args):
    return subprocess.check_output(["git", "-C", str(ROOT.parents[1]), *args])


def load():
    require(git("rev-parse", PIN + ":guides").strip().decode() == TREE, "wrong tree")
    excluded = set(json.loads((ROOT / "adaptive-evidence-calibration.json").read_bytes())["sources"])
    blobs = {}
    for item in git("ls-tree", "-z", PIN + ":guides").split(b"\0"):
        if not item:
            continue
        meta, name = item.decode().split("\t")
        if meta.startswith("100644 blob ") and name.endswith(".md") and "guides/" + name not in excluded:
            blobs[name] = meta.split()[-1]
    require(0 < len(blobs) <= 256, "guide limit")
    batch = subprocess.check_output(["git", "-C", str(ROOT), "cat-file", "--batch"],
                                    input="".join(v + "\n" for v in blobs.values()).encode())
    require(len(batch) <= 16 << 20, "offline input budget")
    raw = {}
    for name, key in blobs.items():
        header, _, batch = batch.partition(b"\n")
        digest, kind, size = header.decode().split()
        raw[name], batch = batch[:int(size)], batch[int(size)+1:]
        require(kind == "blob" and key == digest == sha1(b"blob " + size.encode() + b"\0" + raw[name]).hexdigest(),
                "invalid source")
    require(not batch, "unexpected blob")
    return blobs, raw


def occurrences(blobs, name, body):
    seen = set()
    for match in LINK.finditer(body):
        to = match[1].decode()
        if to not in blobs or to == name or to in seen:
            continue
        seen.add(to)
        yield name, blobs[name], "markdown-link", match.start(), to, blobs[to]


def build(blobs, raw, *, materialize=True):
    # A reference occurrence names its exact parent revision and local span.
    # Grouping incidence by source or target changes access, not facts.
    incident, outgoing = defaultdict(list), defaultdict(list)
    for name, body in raw.items():
        for occurrence in occurrences(blobs, name, body):
            to = occurrence[4]
            incident[name].append(occurrence)
            incident[to].append(occurrence)
            outgoing[name].append(occurrence)
    for rows in (*incident.values(), *outgoing.values()):
        rows.sort()
    # Precompute the optional bridge from exactly the same directed facts.
    derived = defaultdict(list)
    if not materialize:
        return incident, outgoing, derived, 0
    pairs = 0
    for a, first in list(outgoing.items()):
        for one in first:
            for two in outgoing.get(one[4], ()):
                pairs += 1
                if two[4] != a:
                    derived[a, two[4]].append((one, two))
    return incident, outgoing, derived, pairs


def external_tasks(raw):
    # Gold is produced directly from blob spans, not the derived postings.
    # Freeze all pairs with precisely one nontrivial middle and no direct link.
    # Independent byte scan, deliberately not using LINK or the index.
    targets = {name: set() for name in raw}
    for name, body in raw.items():
        for line in body.split(b"\n"):
            for part in line.split(b"](")[1:]:
                url, close, _ = part.partition(b")")
                to = url.split(b"#", 1)[0].removeprefix(b"./").decode()
                if close and to in raw and name != to:
                    targets[name].add(to)
    tasks = []
    for a in sorted(raw):
        for c in sorted(raw.keys() - targets[a] - {a}):
            mids = [b for b in targets[a] if c in targets[b]]
            if len(mids) == 1:
                tasks.append((a, c, mids[0]))
    return sorted(tasks, key=lambda x: sha256((x[0] + ":" + x[1]).encode()).digest())[:64]


class Exhausted(Exception):
    pass


def search(arm, a, c, index, blobs, raw, denied=frozenset(), limits=LIMITS, *, proof=None):
    incident, outgoing, derived, _ = index
    work = Counter()

    def charge(kind, cost=1):
        if work[kind] + cost > limits[kind]:
            raise Exhausted(kind)
        work[kind] += cost

    def scan(name, role=None):
        charge("lookups")
        rows = (outgoing if role == "from" else incident).get(name, ())
        for row in rows:
            charge("entries")
            if role == "to" and row[4] != name:
                continue
            if row[0] in denied or row[4] in denied:
                continue
            if blobs.get(row[0]) != row[1] or blobs.get(row[4]) != row[5]:
                continue
            yield row

    def prove(first, second):
        evidence = {}
        for edge in (first, second):
            left, digest, schema, at, right, dest = edge
            for key, expected in ((left, digest), (right, dest)):
                if key in denied or blobs.get(key) != expected:
                    return None
                if key not in evidence:
                    charge("opens")
                    charge("bytes", len(raw[key]))
                    data = raw[key]
                    if sha1(f"blob {len(data)}\0".encode() + data).hexdigest() != expected:
                        return None
                    evidence[key] = data
            mark = LINK.match(evidence[left], at)
            if schema != "markdown-link" or not mark or mark[1].decode() != right:
                return None
        if first[0] == a and first[4] == second[0] and second[4] == c:
            return first[4]
        return None

    def conclude(first, second):
        root = prove(first, second)
        if root is not None and proof is not None:
            proof.append((first, second))
        return root, work, "complete" if root is not None else "unknown"

    try:
        if arm == "original_derived":
            charge("lookups")
            for one, two in derived.get((a, c), ()):
                charge("entries", 2)
                if one[4] in denied:
                    continue
                return conclude(one, two)
            return None, work, "unknown"
        if arm in ("role", "multi_query"):
            # Two independent entity lookups. Multi-query has no role
            # pushdown; the typed arm can skip inbound first-hop rows.
            first = {e[4]: e for e in scan(a, "from" if arm == "role" else None) if e[0] == a}
            for edge in scan(c, "to" if arm == "role" else None):
                charge("steps")
                if edge[4] == c and edge[0] in first:
                    return conclude(first[edge[0]], edge)
        else:
            first = {e[4]: e for e in scan(a, None if arm == "reference_join" else "from") if e[0] == a}
            order = sorted(first)
            if arm == "beam":
                words = set(c[:-3].split("-"))
                for _ in order:
                    charge("steps")
                order = sorted(order, key=lambda x: (-len(words & set(x[:-3].split("-"))), x))[:4]
            if arm in ("ppr", "spread"):
                # Personalized power iteration or unnormalized activation.
                # Charge every repeated edge; no free off-budget pretraversal.
                mass = {a: 1.0}
                for _ in range(3):
                    nxt = Counter({a: 0.15}) if arm == "ppr" else Counter()
                    for source, value in mass.items():
                        edges = list(scan(source, "from"))
                        if arm == "ppr" and not edges:
                            nxt[a] += 0.85 * value
                        for edge in edges:
                            charge("steps")
                            nxt[edge[4]] += value * (0.85 / len(edges) if arm == "ppr" else 0.5)
                    mass = nxt
                order.sort(key=lambda x: (-mass.get(x, 0), x))
            for middle in order:
                for edge in scan(middle, None if arm == "reference_join" else "from"):
                    charge("steps")
                    if edge[0] == middle and edge[4] == c:
                        return conclude(first[middle], edge)
        return None, work, "unknown"
    except Exhausted:
        return None, work, "refused"


def role_controls():
    # Project optional N-ary events onto exact references, not binary
    # claims. A local element ID is meaningful only inside its owner.
    records = [
        ("enrol@1", "school", 7, 0, 4, {"student": "Ada", "school": "A", "course": "logic"}),
        ("enrol@2", "school", 7, 4, 9, {"student": "Ada", "school": "B", "course": "logic"}),
        ("claim@1", "school", 7, 5, 6, {"student": "Ada", "school": "C", "course": "logic"}),
        ("other@1", "school", 7, 0, 9, {"student": "B", "school": "Ada", "course": "logic"}),
        ("club@1", "club", 7, 0, 9, {"student": "Ada", "building": "B", "course": "logic"}),
        ("math@1", "school", 7, 0, 9, {"student": "Ada", "school": "D", "course": "math"}),
    ]
    postings = defaultdict(list)
    by_id = {}
    for key, schema, element, start, end, roles in records:
        by_id[key, element] = start, end, roles
        for role, entity in roles.items():
            postings[entity].append((key, schema, element, role))

    def resolve(student, date, denied=()):
        support = {}
        for owner, schema, element, role in postings.get(student, ()):
            if owner in denied or schema != "school" or role != "student":
                continue
            start, end, args = by_id[owner, element]
            if start <= date < end and args["course"] == "logic":
                support[owner, element] = args["school"]
        return support

    require(resolve("Ada", 3) == {("enrol@1", 7): "A"}, "time or role reversal")
    require(resolve("Ada", 4) == {("enrol@2", 7): "B"}, "boundary version")
    require(set(resolve("Ada", 5).values()) == {"B", "C"}, "lost conflict")
    require(not resolve("Ada", 5, {"enrol@2", "claim@1"}), "denied role")
    require(not resolve("Eve", 4), "unknown entity")
    return "NARY_ROLE_SCHEMA_ELEMENT_TIME_CONFLICT_PASS"


def evaluate():
    blobs, raw = load()
    index = build(blobs, raw)
    tasks = external_tasks(raw)
    require(len(tasks) == 64 and sha256(json.dumps(tasks).encode()).hexdigest() ==
            "bf09c8fd857607feba011687b5702a55525c6e6a6d4a43f36d68ae24f40eea15", "holdout drift")
    results = {}
    for arm in ARMS:
        counts, work = Counter(), Counter()
        for a, c, expected in tasks:
            actual, used, state = search(arm, a, c, index, blobs, raw)
            require(actual is None or actual == expected, "false positive bridge")
            counts["verified" if actual else state] += 1
            work.update(used)
            require(search(arm, a, c, index, blobs, raw, {expected})[0] is None, "authority bypass")
            require(search(arm, a, c, index, {**blobs, expected: "bad"}, raw)[0] is None, "stale edge")
            corrupt = {**raw, expected: raw[expected] + b"!"}
            require(search(arm, a, c, index, blobs, corrupt)[2] in ("unknown", "refused"), "bad blob")
            require(search(arm, a, c, index, blobs, raw, limits={**LIMITS, "entries": 0})[0] is None,
                    "zero budget")
        for a, _, _ in tasks[:8]:
            require(search(arm, a, "absent.md", index, blobs, raw)[0] is None, "unknown chain")
        results[arm] = {"outcomes": counts, "work": work}
    return {"scope": "exact link discovery, not semantic answer quality", "commit": PIN, "tree": TREE,
            "synthetic": role_controls(), "limits": LIMITS, "guides": len(raw), "index_bytes_read": sum(map(len, raw.values())),
            "references": sum(map(len, index[1].values())), "offline_join_pairs": index[3],
            "derived_records": sum(map(len, index[2].values())),
            "task_sha256": sha256(json.dumps(tasks).encode()).hexdigest(), "queries": len(tasks),
            "arms": results, "llm_answers": "NOT_RUN"}


if __name__ == "__main__":
    print(json.dumps(evaluate(), sort_keys=True))
