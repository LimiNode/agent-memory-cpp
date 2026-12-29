#!/usr/bin/env python3
"""Frozen fresh-process comparison: existing reader vs verified journal, 1/2/4/8 CPU lanes."""
import json
from measure_current import digest, invoke
from analyze_interval import read, require

DBS = ("edit82048.mdbx", "plain32768.mdbx")
LANES = (0, 1, 2, 4, 8)


def main():
    source = read("interval.jsonl")
    wanted = {r["db"]: r["after"] for r in source if "after" in r}
    changed = {r["db"]: r for r in source if "maintenance" in r}
    pins = {}
    for r in read("baseline.jsonl"):
        if "oracle" in r:
            pins[r["db"]] = r["oracle"]["frontiers"]
    for name in DBS:
        r = changed[name]
        extra = "interval-scratch/" + name
        wanted[extra] = r["modified_fixture"]
        pins[extra] = [pins[name][-1] + x for x in (0, 32, 64)]

    with open("parallel.jsonl", "x", encoding="utf-8") as log:
        def record(**r):
            print(json.dumps(r, separators=(",", ":"), allow_nan=False), file=log, flush=True)

        def verify(stage):
            for name, sha in wanted.items():
                require(digest(name) == sha)
                record(db=name, **{stage: sha})
        verify("before")
        for db, frontiers in pins.items():
            for i, frontier in enumerate(frontiers):
                # Full-journal validation also checks revisions later than the pin.
                controls = int(i == len(frontiers)-1)
                r = invoke("./parallel-audit", db, 4, frontier, controls)
                require(r["frontier"] == frontier and r["controls"] == 6 * controls)
                record(db=db, pin=frontier, check=r)
        for i in range(30):
            print(i + 1, "/ 30", flush=True)
            for k in range(len(DBS)):
                db = DBS[(i + k) % len(DBS)]
                for j in range(len(LANES)):
                    n = LANES[(i + j + k) % len(LANES)]
                    if n:
                        r = invoke("./parallel-audit", db, n, 0, 0)
                        require(r["frontier"] == pins[db][-1] and r["threads"] == n and
                                r["rows"] == (36995 if db == DBS[0] else 65603))
                    else:
                        r = invoke("./phases", db, 64, 0, 32)
                        require(r["generation"] == pins[db][-1] and r["messages"] == 32 and
                                not r["profile_enabled"] and not r["phase_clock_reads"])
                    record(db=db, trial=i, lanes=n, result=r)
        verify("after")


if __name__ == "__main__":
    main()
