"""Post-hoc paired ADC vs true thermometer distance on identical MDBX orders."""
import argparse
from pathlib import Path
import sys
import numpy as np
from analyze import summary, write
from audit import CONTROL, analyze
from binding import check, LOCKS
from comparisons import paired, costs
from layout_lab import Lab, fingerprint, options, record, run
from prepare_nf import require, sha
from profile_lab import job, SHAPES
from sessions import activity, identity, read
from topics import TASKS, describe


LAYOUTS = ("exact", "adc-int8", "split")


def sequence(n, q):
    return [dict(job(128, n, q), trace=True, ordinal_l1=choice)
            for choice in (False, True, True, False)]


def validate(mark, spec, report, reference, oracle):
    q, n = len(reference), spec["rows"]
    codec = spec["last"]
    top = {}
    seen = []
    for turn, params in zip(report["series"], sequence(n, q), strict=True):
        samples = turn["samples"]
        require(turn["params"] == params and len(samples) == q, "incomplete ABBA")
        mode = "hamming" if params["ordinal_l1"] else "adc"
        shortlist = np.array([s["shortlist"] for s in samples])
        final = np.array([s["top"] for s in samples])
        require(shortlist.shape == (q, 128) and np.issubdtype(shortlist.dtype, np.integer) and
                np.min(shortlist) >= 0 and np.max(shortlist) < n and
                (np.diff(np.sort(shortlist, axis=1), axis=1) > 0).all() and
                np.array_equal(shortlist, [t[mode]["ids"] for t in reference]), (mark, "shortlist", mode))
        require(final.shape == (q, 10) and np.issubdtype(final.dtype, np.integer) and
                (np.diff(np.sort(final, axis=1), axis=1) > 0).all() and
                (final[:, :, None] == shortlist[:, None, :]).any(axis=2).all(), "foreign finalist")
        if mode == "adc":
            require(np.array_equal(final, oracle["scan_128_"+codec][:, 5:15]), "ADC reference")
        require(np.array_equal(top.setdefault(mode, final), final), "unstable pass")
        require(all(0 < s["us"] < 1e9 and s["probes"] == s["visits"] == 0 and
                    s["adc_tiles"] == (0 if mode == "hamming" else (n+spec["a"]-1)//spec["a"])
                    for s in samples), "wrong kernel")
        seen.append([(s["filter_bytes"], s["filter_records"]) for s in samples])
    require(len({x for row in seen for x in row}) == 1, "unequal reads")
    return top


def measure(cfg):
    name = cfg.cfg.stem
    root = cfg.inputs
    lab = Lab(cfg, ("serve",))
    source = lab.source
    check(source, name, LOCKS, lab.digest)
    meta = root/f"thermo2-{name}.json"
    gold = root/("all-"+name)/"gnu.npz"
    ref = read(meta)["4"]["queries"]
    lab.record.update(ordinal=sha(Path(__file__)), ref=sha(meta), gold=sha(gold), lock=LOCKS[name])
    require(len(ref) == source["q"] and lab.record["ref"] ==
            read(root/"geometry2/inputs.json")[meta.name], "wrong reference")
    oracle = np.load(gold)

    def visit(owner, folder, request):
        args = dict(request, index={}, q=len(ref), route="none", queries=source["queries"],
                    jobs=sequence(source["n"], len(ref)), books=source["books"], disk=cfg.disk)
        result = run(owner.exe["serve"], **args)
        validate(name, request["spec"], result, ref, oracle)
        require(sha(owner.exe["serve"]) == owner.record["tools"]["serve"], "changed executable")
        record(folder/"ordinal.json", dict(args=args, receipt=result))

    for name_key in LAYOUTS:
        lab.case(source["n"], 4096, *SHAPES[name_key], callback=visit)
    check(source, name, LOCKS)
    require(sha(meta) == lab.record["ref"] and sha(gold) == lab.record["gold"], "changed inputs")


def timing(tag, arch, shape, r):
    series = r["series"]
    a, b = [np.vstack([costs(series[i]) for i in pick]) for pick in ((0, 3), (1, 2))]
    row = dict(dataset=tag, arch=arch, layout=shape, open_us=r["open_us"], load_us=r["load_us"],
               first=series[0]["samples"][0]["us"], **paired(a, b))
    for label, indices in (("adc", (0, 3)), ("hamming", (1, 2))):
        for field in ("us", "adc_or_int8_us", "prep_us", "final_us", "lut",
                      "filter_bytes", "bytes", "listed_buffers", "copied"):
            summary(row, label+"_"+field, [s[field] for i in indices for s in series[i]["samples"][1:]])
    for i, stage in enumerate(series):
        row[f"pass_{i}"] = np.median(costs(stage)[0, 1:])
        row.update({f"{k}_{i}": v for k, v in activity(stage).items()})
    return row

def audit(root, out):
    out.mkdir(exist_ok=False)
    projection = read(root/"topic-ids.json")
    times, stats, contrasts, worst = [], [], [], []
    hashes, binaries, covers = {}, {}, {}
    for tag in TASKS:
        ref_path = root/f"thermo2-{tag}.json"
        refs = read(ref_path)["4"]["queries"]
        q = len(refs)
        gold_path = root/("all-"+tag)/"gnu.npz"
        oracle = np.load(gold_path)
        teacher = oracle["all_0_fp"]
        n = int(teacher[0, 2])
        targets = {CONTROL: teacher[:, :15].astype(int)}
        for arch in ("gnu", "ms"):
            found = set()
            folder = root/f"ord-{tag}-{arch}"
            for path in sorted(folder.glob("*/evidence.json")):
                ev = read(path)
                hashes[path.parent.parent.name+"/"+path.parent.name] = sha(path)
                spec = ev["spec"]
                shape = identity(spec)
                require(shape in LAYOUTS and shape not in found and ev["ref"] == sha(ref_path) and
                        ev["lock"] == LOCKS[tag] and ev["gold"] == sha(gold_path) and spec["page"] == 4096 and
                        spec["identity"] == fingerprint(ev["inputs"]) and spec["rows"] == n and
                        ev["tools"]["serve"] == binaries.setdefault(arch, ev["tools"]["serve"]) and
                        set(ev["results"]) == {"read.json", "ordinal.json", "writes.json"} and
                        all(sha(path.parent/k) == v for k, v in ev["results"].items()), "evidence")
                found.add(shape)
                payload = read(path.parent/"ordinal.json")
                args, r = payload["args"], payload["receipt"]
                require(args["spec"] == spec and not args["index"] and args["route"] == "none" and
                        args["jobs"] == sequence(n, q) and r["initial"] == ev["create"]["initial"],
                        "fixture drift")
                finals = validate(tag, spec, r, refs, oracle)
                times.append(timing(tag, arch, shape, r))
                for mode, ids in finals.items():
                    short = np.array([s[mode]["ids"] for s in refs])
                    kept = (short[:, :, None] == teacher[:, None, 5:15]).any(axis=1).sum(axis=1)
                    key = (mode, 128, spec["last"])
                    data = np.column_stack((np.full(q, 10), kept, np.full(q, n),
                                            np.zeros((q, 2), int), ids))
                    require(np.array_equal(targets.setdefault(key, data), data), "compiler mismatch")
            require(found == set(LAYOUTS), "missing shape")
        judgments = [{int(k): v for k, v in codes.items()} for codes in projection[tag]["grades"]]
        table, rankings = analyze(targets, judgments)
        require(np.array_equal(rankings["all_0_fp"], teacher), "foreign labels")
        stats.extend(dict(dataset=tag, **row) for row in table)
        draws = np.random.default_rng(20261221).integers(q, size=(2000, q))
        for codec in ("fp", "int8", "pq"):
            describe(contrasts, worst, projection[tag]["ids"], tag, "hamming_vs_adc", codec,
                     rankings["adc_128_"+codec], rankings["hamming_128_"+codec], draws)
        covers[tag] = q*4*len(LAYOUTS)*2
        print(tag, covers[tag], "shortlists and top tens")
    for name, rows in (("cost", times), ("quality", stats), ("paired", contrasts), ("worst", worst)):
        write(out/(name+".csv"), rows)
    record(out/"audit.json", dict(script=sha(Path(__file__)), inputs=hashes, covers=covers,
                                 labels=sha(root/"topic-ids.json"), builds=binaries,
                                 artifacts={p.name: sha(p) for p in out.glob("*.csv")}))


if __name__ == "__main__":
    if sys.argv[1:2] == ["audit"]:
        p = argparse.ArgumentParser(description=__doc__)
        p.add_argument("root", type=Path)
        p.add_argument("out", type=Path)
        cmd = p.parse_args(sys.argv[2:])
        audit(cmd.root, cmd.out)
    else:
        p = options()
        p.add_argument("--inputs", type=Path, default=Path("."))
        measure(p.parse_args())
