"""Falsification tests over completed positive cells; never mutate source files."""
import argparse
from copy import deepcopy
from pathlib import Path
from unittest.mock import patch

from judge import rows, compare, read
from prepare_nf import require
import run


def expect(message, call):
    try:
        call()
    except ValueError as exc:
        require(message in str(exc), f"unexpected rejection: {exc}")
        return
    raise AssertionError(f"mutation accepted: {message}")


def check(source):
    raw = read(source)
    accepted = rows(raw)
    root = Path(raw["parameters"]["input"])
    run.verify(root)
    manifest = read(root/"manifest.json")
    require("exact" in accepted and any("-" in k for k in accepted), "need full primary cell")

    def bad_layout(reason, mutate):
        other = deepcopy(manifest)
        mutate(other)
        with patch.object(run, "read", return_value=other):
            expect(reason, lambda: run.verify(root))

    bad_layout("misbound", lambda m: m["seeds"].reverse())
    bad_layout("changed input", lambda m: m["hashes"].update({"ivf.mean": "0"*64}))
    bad_layout("missing or extra", lambda m: m["hashes"].pop("ivf.mean"))
    bad_layout("wrong screen", lambda m: m.update(query_sha="0"*64))
    bad_layout("wrong corpus bytes", lambda m: m.update(docs=m["queries"]))
    if manifest["nf"]:
        bad_layout("wrong lexical inputs", lambda m: m["lexical"].update(total=1))
    else:
        bad_layout("wrong held ordinals", lambda m: m["ordinals"].reverse())

    def corrupt(reason, change, routed=False):
        data = deepcopy(raw)
        batch = next(b for b in data["batches"] if
                     ("-" in b["arm"] if routed else b["arm"] == "exact"))
        sample = dict(zip(raw["fields"], batch["samples"][0], strict=True))
        change(sample)
        batch["samples"][0] = [sample[k] for k in raw["fields"]]
        expect(reason, lambda: rows(data))

    corrupt("bad output", lambda r: r["hits"].__setitem__(1, r["hits"][0]))
    corrupt("bad output", lambda r: r["hits"][0].__setitem__(0, raw["population"]))
    corrupt("bad output", lambda r: r["hits"][0].__setitem__(1, float("nan")))
    corrupt("wrong result size", lambda r: r["hits"].pop())
    corrupt("incomplete scan", lambda r: r.update(complete=False))
    corrupt("bad candidate coverage", lambda r: r.update(complete=not r["complete"]), True)
    corrupt("bad candidate coverage", lambda r: r.update(duplicates=r["duplicates"]+1), True)
    corrupt("query schedule", lambda r: r.update(query=-1))
    other = deepcopy(raw)
    other["batches"].append(other["batches"][0])
    expect("duplicate batch", lambda: rows(other))
    other = deepcopy(raw)
    other["batches"][0]["samples"].pop()
    expect("short run", lambda: rows(other))
    other = deepcopy(accepted)
    other["exact"][0]["hits"][0][1] += 1
    expect("mismatch", lambda: compare(other, accepted))
    print("positive cell verified, 17 rejected mutations")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("raw", type=Path)
    check(p.parse_args().raw)
