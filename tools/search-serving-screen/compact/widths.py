"""Narrow Hamming follow-up: one final, no ANN, fixed inputs and budgets."""
import argparse
from pathlib import Path
import numpy as np
from analyze import summary, write
from audit import GRID, quality, tail
from binding import check, LOCKS
from comparisons import paired, costs, validate
from layout_lab import Lab, fingerprint, options, record, run
from ordinal_reference import int8
from prepare_nf import require, sha
from profile_lab import job, SHAPES
from sessions import activity, identity, read
from topics import TASKS


PREFIXES = (100, 300, 500, 1000, 1250, 2000, 5000, 7500, 10000, 12500,
            15000, 17500, 20000, 25000, 50000, 100000, 250000, 500000, 750000, 1000000)


def candidates(items, n, whole):
    ids = np.asarray([t[str(n)] for t in items])
    width = min(n, 5000 if whole else 128)
    require(ids.shape == (len(items), width) and np.issubdtype(ids.dtype, np.integer)
            and (np.diff(np.sort(ids, axis=1), axis=1) > 0).all()
            and ids.min() >= 0 and ids.max() < n, "invalid reference pool")
    return ids


def streams(rows, n):
    yield n, candidates(rows, n, True)
    if n == 1000000:
        for size in PREFIXES[:-1]:
            yield size, candidates(rows[:32], size, False)

def generate(root, bound, folder):
    import subprocess
    folder.mkdir(exist_ok=False)
    for tag in TASKS:
        cfg = bound/(tag+".json")
        source = read(cfg)
        check(source, tag, LOCKS)
        n, q = source["n"], source["q"]
        path = folder/(tag+".json")
        subprocess.run([root/"thermometer.exe", cfg, "--wide", path], check=True, timeout=600)
        x = read(path)["4"]
        require(x["thermometer_width"] == 144 and len(x["queries"]) == q, "wrong encoding")
        quant = np.memmap(source["int8"], "u1", "r").reshape(n, 388)
        query = np.fromfile(source["queries"], "<f4").reshape(q, 384)
        tables = {}
        for size, ids in streams(x["queries"], n):
            tables[str(size)] = np.stack([int8(quant[row], query[i:i+1]) for i, row in enumerate(ids)])
        scores = folder/(tag+".npz")
        np.savez_compressed(scores, **tables)
        record(folder/(tag+"-receipt.json"), dict(reference=sha(path), scores=sha(scores),
               script=sha(Path(__file__)), binary=sha(root/"thermometer.exe"), config=sha(cfg),
               inputs=LOCKS[tag]))
        print(tag, sum(x.size for x in tables.values()), "reference scores", flush=True)

def orders(root, tag, n, q):
    directory = root/"wide-reference"
    info = read(directory/(tag+"-receipt.json"))
    path = directory/(tag+".json")
    scores = directory/(tag+".npz")
    require(info["reference"] == sha(path) and info["scores"] == sha(scores)
            and info["inputs"] == LOCKS[tag], "different reference")
    ref = read(root/f"thermo2-{tag}.json")["4"]["queries"]
    source = read(path)["4"]["queries"]
    require(len(source) == len(ref) == q, "topics")
    expected = {}
    kept = {}
    teacher = np.load(root/("all-"+tag)/"gnu.npz")["all_0_fp"][:, 5:15]
    with np.load(scores) as inputs:
        for size, ids in streams(source, n):
            value = inputs[str(size)]
            require(value.shape == ids.shape and np.isfinite(value).all(), "scores")
            if size == n:
                require(np.array_equal(ids[:, :128], [t["hamming"]["ids"] for t in ref]),
                        "different thermometer")
            for width in GRID if size == n else (128,):
                k = min(width, size)
                cut = ids[:, :k]
                best = np.lexsort((cut, -value[:, :k]), axis=1)[:, :10]
                expected[size, width] = np.take_along_axis(cut, best, axis=1)
                if size == n:
                    kept[width] = (cut[:, :, None] == teacher[:, None, :]).any(axis=1).sum(axis=1)
    return expected, kept


def full(n, q):
    return [dict(job(min(w, n), n, q), ordinal_l1=True) for w in (*GRID, *reversed(GRID))]


def ranges(exact):
    return [dict(job(0 if exact else 128, n, 32, 4 if n <= 50000 else 1), ordinal_l1=not exact)
            for n in PREFIXES]

def earlier(root):
    controls = {}
    for run in ("cf-scans", "s-sensitivity"):
        for group in (21, 128):
            name = f"1000000-4096-fp-fp-{group}-together"
            _, data = validate(root/run/name/"none-ranges.series.json")
            series = data["receipt"]["series"]
            require([s["params"]["eligible"] for s in series] == list(PREFIXES), "prefix grid")
            controls[run+str(group)] = series
    return controls


def verify(series, jobs, orders_by_size, exact=None):
    for i, (turn, plan) in enumerate(zip(series, jobs, strict=True)):
        samples = turn["samples"]
        n = plan["eligible"]
        require(turn["params"] == plan and len(samples) == plan["reps"]*plan["count"]
                and all(s["us"] > 0 and not s["adc_tiles"] and not s["probes"] and not s["lut"]
                        for s in samples), "wrong workload")
        output = [s["top"] for s in samples]
        if exact:
            for control in exact.values():
                require(output == [s["top"] for s in control[i]["samples"]], "different FP32 prefix")
        else:
            width = 5000 if plan["limit"] == n and n < 5000 else plan["limit"]
            ref = orders_by_size[n, width][:plan["count"]]
            require(np.array_equal(output, np.tile(ref, (plan["reps"], 1))), (n, width, "wrong final"))


def execute(cfg):
    lab = Lab(cfg, ("serve",))
    source = lab.source
    tag = cfg.cfg.stem
    n, q = source["n"], source["q"]
    check(source, tag, LOCKS, lab.digest)
    oracle, _ = orders(cfg.inputs, tag, n, q)
    lab.record.update(widths=sha(Path(__file__)), inputs_lock=LOCKS[tag])

    def visit(owner, folder, request):
        exact = request["spec"]["first"] == "fp"
        work = {} if exact else {"widths": full(n, q)}
        if tag == "de":
            work["ranges"] = ranges(exact)
        for label, jobs in work.items():
            args = dict(request, index={}, q=q, route="none", queries=source["queries"],
                        jobs=jobs, books=source["books"], disk=cfg.disk)
            result = run(owner.exe["serve"], **args)
            verify(result["series"], jobs, oracle, earlier(cfg.inputs) if exact else None)
            require(sha(owner.exe["serve"]) == owner.record["tools"]["serve"], "changed executable")
            record(folder/(label+".json"), dict(args=args, receipt=result))

    if tag == "de":
        lab.case(n, 4096, *SHAPES["fp"], callback=visit)
    lab.case(n, 4096, *SHAPES["adc-int8"], callback=visit)
    check(source, tag, LOCKS)


def join(folder, name, tag, jobs, gold, hashes, exact=None):
    item = folder/"evidence.json"
    hashes[folder.parent.name+"/"+folder.name] = sha(item)
    e = read(item)
    path = folder/(name+".json")
    p = read(path)
    require(e["results"][path.name] == sha(path) and e["inputs_lock"] == LOCKS[tag] and
            p["args"]["spec"] == e["spec"] and p["args"]["jobs"] == jobs and
            fingerprint(e["inputs"]) == e["spec"]["identity"] and
            p["receipt"]["initial"] == e["create"]["initial"] and
            identity(e["spec"]) == ("fp" if exact else "adc-int8"), "manifest")
    series = p["receipt"]["series"]
    verify(series, jobs, gold, exact)
    return series

def comparison(arch, select, direct, earlier_jobs):
    rows = []
    for i, stage in enumerate(select):
        size = stage["params"]["eligible"]
        v = costs(stage)
        a = np.array([s["top"] for s in stage["samples"][:32]])
        b = np.array([s["top"] for s in direct[i]["samples"][:32]])
        hits = (a[:, :, None] == b[:, None, :]).sum()
        row = dict(arch=arch, n=size, hits=hits, ordered=(a == b).all(axis=1).sum())
        summary(row, "l1", v.ravel()[1:])
        for label, series in {"exact":direct, **earlier_jobs}.items():
            baseline = costs(series[i])
            summary(row, label, baseline.ravel()[1:])
            changes = paired(baseline, v)
            row[label+"_upper"] = changes["hi"]
            row[label+"_passes"] = (changes["hi"] < 0 and
                                     all(row["l1_"+p] < row[label+"_"+p] for p in ("p50", "p95")))
        row["passes"] = all(row[k] for k in row if k.endswith("_passes"))
        row["tails"] = row["passes"] and all(row["l1_p99"] < row[k+"_p99"]
                                            for k in ("exact", *earlier_jobs))
        rows.append(row)
    return rows


def audit(root, output):
    output.mkdir(exist_ok=False)
    grades = read(root/"topic-ids.json")
    stats, summary_rows, timing, hashes = [], [], [], {}
    prior = earlier(root)
    total = 0
    for tag in TASKS:
        ref = np.load(root/("all-"+tag)/"gnu.npz")
        teacher = ref["all_0_fp"]
        n, q = int(teacher[0, 2]), len(teacher)
        gold, kept = orders(root, tag, n, q)
        judgments = [{int(k):v for k, v in y.items()} for y in grades[tag]["grades"]]
        for width in GRID:
            current = gold[n, width]
            adc = ref[f"scan_{min(n,width)}_int8"]
            hits = (current[:, :, None] == teacher[:, None, 5:15]).any(axis=1).sum(axis=1)
            require((hits <= kept[width]).all(), "impossible recovery")
            metrics = quality(current, judgments)
            change = metrics - teacher[:, 16:18]
            stats.append(dict(dataset=tag, width=width, actual=min(n, width), topics=q,
                              retained=int(kept[width].sum()), hits=int(hits.sum()),
                              order=(current == teacher[:, 5:15]).all(axis=1).sum(),
                              ndcg=metrics[:, 0].mean(), mrr=metrics[:, 1].mean(),
                              adc_hit=int(adc[:, 15].sum()), adc_ndcg=adc[:, 16].mean(),
                              topic=grades[tag]["ids"][change[:, 0].argmin()],
                              **tail(change[:, 0], "full_"), **tail(change[:, 1], "rr_"),
                              **tail(metrics[:, 0]-adc[:, 16], "adc_")))
        for arch in ("gnu", "ms"):
            parent = root/f"wide-{tag}-{arch}"
            folder = parent/f"{n}-4096-adc-int8-42-21"
            seq = join(folder, "widths", tag, full(n, q), gold, hashes)
            total += q*len(seq)
            for i, width in enumerate(GRID):
                turns = (seq[i], seq[-i-1])
                row = dict(dataset=tag, arch=arch, width=width,
                           first_us=seq[0]["samples"][0]["us"] if not i else "")
                for field in ("us","adc_or_int8_us","final_us","bytes","records","listed_buffers"):
                    summary(row, field, [s[field] for turn in turns for s in turn["samples"][1:]])
                for suffix, turn in zip(("forward", "backward"), turns, strict=True):
                    row[suffix] = np.median(costs(turn)[0, 1:])
                    row.update({suffix+"_"+k:v for k, v in activity(turn).items()})
                timing.append(row)
            if tag == "de":
                base = join(parent/f"{n}-4096-fp-fp-21-together", "ranges", tag, ranges(True),
                            gold, hashes, prior)
                small = join(folder, "ranges", tag, ranges(False), gold, hashes)
                total += 2*sum(len(j["samples"]) for j in base)
                summary_rows.extend(comparison(arch, small, base, prior))
    for name, data in (("cost", timing), ("quality", stats), ("ranges", summary_rows)):
        write(output/(name+".csv"), data)
    record(output/"audit.json", dict(checked=total, evidence=hashes, script=sha(Path(__file__)),
                                     tables={p.name:sha(p) for p in output.glob("*.csv")}))
    print(total, "ordered outputs checked")


if __name__ == "__main__":
    import sys
    if sys.argv[1:2] in (["generate"], ["audit"]):
        p = argparse.ArgumentParser(description=__doc__)
        p.add_argument("root", type=Path)
        if sys.argv[1] == "generate":
            p.add_argument("config", type=Path)
        p.add_argument("out", type=Path)
        a = p.parse_args(sys.argv[2:])
        if sys.argv[1] == "generate":
            generate(a.root, a.config, a.out)
        else:
            audit(a.root, a.out)
    else:
        p = options()
        p.add_argument("--inputs", type=Path, default=Path("."))
        execute(p.parse_args())
