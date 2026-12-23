"""Cross-process test of the synthetic journal, not Agent Memory's DB format."""
from itertools import product
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import sys

from ledger import Hit, Index, Ledger, Policy, ROLES, decode, encode
import matrix


def materialize(log, policy):
    index = Index(log, policy)
    rows = []
    for (person, role), items in index.postings.items():
        for item, versions in items.items():
            for seq, hit in versions:
                rows.append([seq, item, role, person, list(hit.grounds) if hit else None])
    return sorted(rows)


def lines(log, policy):
    return (["L\t" + encode(r) for r in log.order],
            ["P\t" + json.dumps(r, ensure_ascii=False) for r in materialize(log, policy)])


def replay(data, control, policy):
    restored = Ledger()
    postings = {}
    for line in data:
        kind, payload = line.split("\t", 1)
        if kind == "L":
            matrix.require(restored.append(decode(payload)), "duplicate on reopen")
        elif kind == "P":
            seq, item, role, person, grounds = json.loads(payload)
            versions = postings.setdefault((person, role, item), [])
            hit = Hit(item, person, tuple(grounds)) if grounds else None
            versions.append((seq, hit))
        else:
            raise ValueError("unexpected record")
    matrix.require(restored.order == control.order, "journal changed")
    old, new = lines(control, policy)
    matrix.require(data == old + new, "persisted deltas changed")
    people = {person for person, _, _ in postings} | {"nobody"}
    count = 0
    for person, role in product(sorted(people), ROLES):
        for cut in range(0, len(restored) + 1):
            # A second reader scans stored changes. No call to Index.lookup or refresh.
            result = []
            for (p, r, _), versions in postings.items():
                if p != person or r != role:
                    continue
                live = [hit for n, hit in versions if n <= cut]
                if live and live[-1] is not None:
                    result.append(live[-1])
            matrix.require(tuple(sorted(result)) == restored.scan(person, role, cut, policy),
                           (person, role, cut))
            count += 1
    return count


def run(executable):
    report = matrix.run()
    process_count = pairs = 0
    cases = []
    for name, items in report.logs.items():
        for policy in (Policy(), Policy("private")):
            log = Ledger()
            cut = len(items) - 1
            for line in items[:cut]:
                log.append(decode(line))
            rows, deltas = lines(log, policy)
            with TemporaryDirectory(prefix="attribution-") as tmp:
                def invoke(mode, sizes, data=(), stale=False):
                    nonlocal process_count
                    process_count += 1
                    result = subprocess.run(
                        [str(executable), mode, str(Path(tmp) / "db"), *map(str, sizes)],
                        input="".join(s + "\n" for s in data), capture_output=True,
                        encoding="utf-8", timeout=30)
                    if stale:
                        matrix.require(result.returncode == 1 and
                                       "stale expected counts" in result.stderr, result.stderr)
                    else:
                        matrix.require(result.returncode == 0, (name, mode, result.stderr))
                    return result.stdout.splitlines()

                invoke("append", (0, 0), rows + deltas)
                before = len(rows), len(deltas)
                pairs += replay(invoke("read", before), log, policy)
                log2 = Ledger()
                for line in items:
                    log2.append(decode(line))
                rows2, deltas2 = lines(log2, policy)
                matrix.require(rows == rows2[:len(rows)] and deltas == deltas2[:len(deltas)],
                               "old versions are immutable")
                extra = rows2[len(rows):] + deltas2[len(deltas):]
                invoke("abort", before, extra)
                pairs += replay(invoke("read", before), log, policy)
                invoke("append", before, extra)
                invoke("append", before, extra, stale=True)
                final = len(rows2), len(deltas2)
                pairs += replay(invoke("read", final), log2, policy)
                cases.append(dict(case=name, policy=policy.audience, before=before, final=final,
                                  outcome="PASS"))
    return dict(processes=process_count, queries=pairs, cases=cases, result="PASS")


if __name__ == "__main__":
    print(json.dumps(run(Path(sys.argv[1]).resolve()), sort_keys=True))
