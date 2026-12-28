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


def archived(directory):
    """Negative controls available without redistributing any corpus or running a DB."""
    import numpy as np
    import summarize
    from verify_blocks import exposure, validate
    from verify_transfer import check as transfer

    arms = read(directory/"de-152-plus.json")["arms"]
    summarize.check_judgments(arms)
    for field in ("worst", "mean", "large", "query", "p05", "better"):
        other = deepcopy(arms)
        other["int8"]["quality"]["ndcg"][field] += 1
        expect("changed ndcg summary", lambda: summarize.check_judgments(other))

    nf = read(directory/"nf-compact.json")
    data = rows(nf)
    held = read(directory/"nf-compact-stats.json")["arms"]
    summarize.check_transfer(nf, data, held)
    changed = deepcopy(held)
    changed["exact"]["total"][1] += 1
    expect("different transfer measurements", lambda: summarize.check_transfer(nf, data, changed))
    changed = deepcopy(held)
    changed["exact"]["per_query"][0][0] -= 1
    expect("teacher count mismatch", lambda: summarize.check_transfer(nf, data, changed))

    ids = np.arange(393216,dtype=np.int32)
    count, payload = exposure(ids,1000000,128)
    require((count,payload) == (3072,3072*12292) and
            exposure(np.array([0,999999]),1000000,128) == (2,12292*2-6144), "block extent")
    good = dict(pool=len(ids),complete=True,records=129+count,fp_dots=128,
                bytes=101+128*1540+payload,hits=[[42,1]])
    require(validate([good]*5,ids) == count, "block count")
    for field,v in (("fp_dots",127), ("records",count+128), ("bytes",good["bytes"]+1),
                    ("hits",[[999999,1]])):
        edited = [good]*4 + [dict(good, **{field:v})]
        expect("unmatched packed gathers", lambda: validate(edited,ids))
    expect("incomplete repetitions",lambda: validate([good]*4,ids))
    expect("invalid candidate count",lambda: validate([good]*5,ids//2))

    stem = "touchM-thq128-500000-r1"
    cold = read(directory/(stem+".json"))
    reference = rows(read(directory/"de-ram-1000000.json"))
    summarize.validate_touch(cold,reference,stem)
    expect("reused or mislabeled",lambda: summarize.validate_touch(cold,reference,stem[:-1]+"2"))
    for reason,key,field in (("wrong cold setup","parameters","warm"),
                             ("wrong partial-residency range","pre_touch","bytes")):
        broken = deepcopy(cold)
        broken[key][field] += 1
        expect(reason,lambda: summarize.validate_touch(broken,reference,stem))
    broken = deepcopy(cold)
    broken["batches"][0]["samples"][0][cold["fields"].index("fp_dots")] += 1
    expect("first access changed the work",lambda: summarize.validate_touch(broken,reference,stem))

    _, lists, _, _ = transfer(directory)
    list(summarize.rank_changes(lists))
    for arm in ("thq256","lsq128","ff32-8192-5000-thq"):
        changed = dict(lists)
        changed[arm] = [[]] + lists[arm][1:]
        reason = "inconsistent direct" if arm.startswith("ff") else "lost an already selected teacher"
        expect(reason,lambda: list(summarize.rank_changes(changed)))
    print("verified archived records, 21 rejected mutations")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("raw", type=Path)
    p.add_argument("--archived", action="store_true", help="check the retained measurement directory")
    args = p.parse_args()
    (archived if args.archived else check)(args.raw)
