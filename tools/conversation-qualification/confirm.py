#!/usr/bin/env python3
"""Independent confirmation. Fixed 100 new processes per lane and fixture, no exclusions."""
from parallel import DBS, require, invoke, read, digest
import json


def main():
    before = {r["db"]: r["after"] for r in read("parallel.jsonl") if "after" in r}
    lanes = (0, 4, 8)
    with open("confirmation.jsonl", "x", encoding="utf-8") as log:
        def record(**r):
            print(json.dumps(r, separators=(",", ":"), allow_nan=False), file=log, flush=True)

        def verify(stage):
            for db in DBS:
                require(digest(db) == before[db])
                record(db=db, **{stage: before[db]})

        verify("before")
        for i in range(100):
            for j in range(len(DBS)):
                db = DBS[(i + j) % 2]
                for k in range(len(lanes)):
                    n = lanes[(i + j + k) % len(lanes)]
                    g = 18433 if db == DBS[0] else 32769
                    if n:
                        r = invoke("./parallel-audit", db, n, 0, 0)
                        require(r["frontier"] == g and r["threads"] == n and
                                r["rows"] == (36995 if db == DBS[0] else 65603))
                    else:
                        r = invoke("./phases", db, 64, 0, 32)
                        require(r["generation"] == g and r["messages"] == 32 and
                                not r["profile_enabled"] and not r["phase_clock_reads"])
                    record(db=db, lanes=n, trial=i, result=r)
            print(i + 1, "/ 100", flush=True)
        verify("after")


if __name__ == "__main__":
    main()
