"""PM1 negative control; run from the unmodified PM1 lab directory."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path.cwd()))
from corpus import EVENTS, BOUND
from view import View

pair = [e for e in EVENTS if e.account == "pe3"]

def inspect(v):
    return [(e.id, e.author, v.by_source[e.id].subjects) for e in pair]

def roots(v, person):
    return sorted(f.source.id for fs in v.card(person).values() for f in fs)

def require(condition):
    if not condition:
        raise RuntimeError("Unexpected PM1 fixture outcome")

v = View(pair)
require(roots(v, "p") == [46, 47] and roots(v, "p2") == [])
print("before", inspect(v))
old = BOUND["pe3"]
try:
    BOUND["pe3"] = "p2"
    print("map only", inspect(v))
    require(all(e.author == "p2" for e in pair))
    require(roots(v, "p") == [46, 47] and roots(v, "p2") == [])
    rebuilt = View(pair)
    print("rebuilt", inspect(rebuilt))
    require(roots(rebuilt, "p2") == [46, 47] and roots(rebuilt, "p") == [])
finally:
    BOUND["pe3"] = old

require(BOUND["pe3"] == old)
print("required: #46=p #47=p2; neither mapping achieves it")
