"""Count logical bytes, access and invalidation on the pinned navigation tasks."""
from collections import Counter, defaultdict
from hashlib import sha1, sha256
import json

from adaptive_reference_holdout import LIMITS, build, external_tasks, load, occurrences, require, search


def size(row):
    # A logical stream of length-prefixed UTF-8 records. Not DB page sizes.
    return 4 + len(json.dumps(row, separators=(",", ":"), ensure_ascii=False).encode())


def layer_size(outgoing):
    edges = [edge for rows in outgoing.values() for edge in rows]
    return {
        "edges": len(edges),
        "bytes": sum(size(edge) for edge in edges),
        "outgoing_bytes": sum(size((e[0], e[1], e[3])) for e in edges),
        "incoming_bytes": sum(size((e[4], e[1], e[3])) for e in edges),
    }


def replace(blobs, raw, changed, index):
    # Copy only affected posting buckets. Refresh inbound bindings too.
    refs, outgoing = (defaultdict(list, rows) for rows in index[:2])
    old = index[0].get(changed, [])
    added = list(occurrences(blobs, changed, raw[changed]))
    added.extend((*edge[:5], blobs[changed]) for edge in old if edge[4] == changed)
    for position, table in [(0, outgoing), (0, refs), (4, refs)]:
        for key in {row[position] for row in old + added}:
            table[key] = list(table[key])
    for edge in old:
        outgoing[edge[0]].remove(edge)
        refs[edge[0]].remove(edge)
        refs[edge[4]].remove(edge)
    for edge in added:
        outgoing[edge[0]].append(edge)
        refs[edge[0]].append(edge)
        refs[edge[4]].append(edge)
    for position, table in [(0, outgoing), (0, refs), (4, refs)]:
        for key in {row[position] for row in old + added}:
            if table.get(key):
                table[key].sort()
            else:
                table.pop(key, None)
    return refs, outgoing, {}, 0


def joins(first, second, work):
    for edges in first.values():
        for one in edges:
            for two in second.get(one[4], ()):
                work["pairs"] += 1
                if one[0] != two[4]:
                    yield one, two


class Bridges:
    """A positive cache with a reverse index, never a new evidence root."""
    def __init__(self):
        self.by_key = defaultdict(dict)
        self.reverse = defaultdict(set)
        self.bytes = 0

    def add(self, one, two, work):
        require((one[4], one[5]) == two[:2], "broken chain")
        a, b, c = one[0], one[4], two[4]
        if b in self.by_key[a, c]:
            require(self.by_key[a, c][b] == (one, two), "mixed versions")
            return
        self.by_key[a, c][b] = (one, two)
        charge = size(((a, c), one, two))
        for name in (a, b, c):
            self.reverse[name].add((a, b, c))
            charge += size((name, (a, b, c)))
        self.bytes += charge
        work.update(adds=1, written=charge)

    def invalidate(self, changed, work):
        for a, b, c in tuple(self.reverse.get(changed, ())):
            row = self.by_key[a, c].pop(b)
            if not self.by_key[a, c]:
                del self.by_key[a, c]
            charge = size(((a, c), *row))
            for name in (a, b, c):
                self.reverse[name].remove((a, b, c))
                charge += size((name, (a, b, c)))
            self.bytes -= charge
            work.update(invalidations=1, removed=charge)

    def index(self, key):
        return {key: tuple(self.by_key.get(key, {}).values())}


def cost(arm, trace, start, replacement, changed):
    blobs, raw, index = start
    cache, work = Bridges(), Counter()
    seen = set()
    if arm == "eager":
        for path in joins(index[1], index[1], work):
            cache.add(*path, work)
    initial = {**work, "bytes": cache.bytes}
    runs, refresh = [], Counter()
    work.clear()
    for iteration in range(4):
        if iteration == 2:
            blobs, raw, index = replacement
            cache.invalidate(changed, refresh)
            require(not cache.reverse.get(changed), "stale dependency")
            if arm == "eager":
                delta = defaultdict(list)
                for edge in index[0][changed]:
                    delta[edge[0]].append(edge)
                inbound = defaultdict(list)
                for name in delta:
                    for edge in index[0].get(name, ()):
                        refresh["incident_scans"] += 1
                        if edge[4] == name:
                            inbound[edge[0]].append(edge)
                for first, second in [(delta, index[1]), (inbound, delta)]:
                    for path in joins(first, second, refresh):
                        cache.add(*path, refresh)
            refresh["bytes_after"] = cache.bytes
        work.clear()
        for a, c, gold in trace:
            key = a, c
            proof = []
            mechanism = "multi_query" if arm == "online" else "role"
            target = index
            limits = dict(LIMITS)
            if arm in ("lazy", "eager", "second"):
                if key in cache.by_key:
                    mechanism = "original_derived"
                    target = (None, None, cache.index(key), 0)
                    work["hits"] += 1
                else:
                    require(arm != "eager", "lost eager path")
                    limits["lookups"] -= 1
                    work["lookups"] += 1
                    work["misses"] += 1
            result, usage, status = search(mechanism, a, c, target, blobs, raw, limits=limits, proof=proof)
            require(status == "complete" and result == gold and len(proof) == 1, "wrong middle")
            work.update(usage)
            if arm == "lazy" or (arm == "second" and key in seen):
                cache.add(*proof[0], work)
            if arm == "second" and key not in seen:
                seen.add(key)
                work["popularity_written"] += size(key)
            if iteration == 1:
                for name in (a, gold, c):
                    require(search(mechanism, a, c, target, blobs, raw, {name})[0] is None,
                            "denied hit after warm admission")
                    invalid = {**blobs, name: "bad"}
                    require(search(mechanism, a, c, target, invalid, raw)[0] is None, "cached stale hit")
                    altered = {**raw, name: raw[name] + b"!"}
                    require(search(mechanism, a, c, target, blobs, altered)[0] is None,
                            "cached unverified content")
        runs.append({**work, "bridge_bytes": cache.bytes, "popularity_bytes": sum(map(size, seen))})
    # The independent rebuild is verification only, never charged as
    # incremental maintenance and never consulted to answer a query.
    fresh = build(blobs, raw)[2]
    if arm == "eager":
        require(cache.by_key.keys() == fresh.keys(), "missing key after replacement")
    for key, rows in cache.by_key.items():
        require(set(rows.values()) == set(fresh[key]), "stale or absent proof")
    return dict(bootstrap=initial, rounds=runs, revision=refresh)


def trial():
    blobs, raw = load()
    tasks = external_tasks(raw)
    require(len(tasks) == 64 and sha256(json.dumps(tasks).encode()).hexdigest() ==
            "bf09c8fd857607feba011687b5702a55525c6e6a6d4a43f36d68ae24f40eea15", "task drift")
    index = build(blobs, raw, materialize=False)
    changed = min(blobs, key=lambda x: (-len(index[0].get(x, ())), x))
    rev = raw[changed] + b"\n<!-- revision 2 -->\n"
    new = {**blobs, changed: sha1(f"blob {len(rev)}\0".encode()+rev).hexdigest()}
    updated = {**raw, changed: rev}
    latest = replace(new, updated, changed, index)
    require(latest[:2] == build(new, updated, materialize=False)[:2], 'incorrect incremental refresh')
    # Verify a replacement against both the old bindings and the new
    # text; a same-link replacement must not imply a same-revision proof.
    old = index[0][changed]
    added = latest[0][changed]
    require(len(old) == len(added) == len(index[0][changed]) > 0, "missing incident change")
    result = {}
    for arm in ("online", "typed", "lazy", "eager", "second"):
        result[arm] = cost(arm, tasks, (blobs, raw, index), (new, updated, latest), changed)
        require(sum(x["opens"] for x in result[arm]["rounds"]) == 4*3*len(tasks), "free evidence")
    def delta(rows):
        return dict(edges=len(rows), bytes=sum(size(edge)+size((edge[0], edge[1], edge[3]))+
                                                size((edge[4], edge[1], edge[3])) for edge in rows))
    return dict(common=layer_size(index[1]), affected=changed, remove=delta(old), add=delta(added),
                replacement_source_bytes=len(rev), queries=4*len(tasks), arms=result)


if __name__ == "__main__":
    print(json.dumps(trial(), sort_keys=True))
