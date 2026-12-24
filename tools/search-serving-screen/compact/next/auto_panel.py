"""Two prefix panels. Time only the real, read-only MDBX workload."""
import argparse
import json
from pathlib import Path
import sys

import numpy as np

from binding import check, LOCKS
from comparisons import paired, costs
from layout_lab import Lab, fingerprint, options, record, run
from metrics import intersection, ROUTES, WIDTHS
from prepare_nf import require, sha
from profile_lab import job, SHAPES
from widths import PREFIXES

BASELINES = ("fp", "fp128", "int8", "half")
CASCADES = ("adc-int8", "adc-half", "split")
TOPICS = ("dev", "german")
N = 1000000
FRESH = "f75730494122701144db76c4863efc659ec0765303f2530ad9502427a3c333a1"


def read(path):
    return json.loads(path.read_bytes())


def plan(shape, reverse):
    seq = []
    cuts = [(r, w) for w in WIDTHS for r in ROUTES] if shape in CASCADES else [("all", 0)]
    for n in PREFIXES:
        for r, w in cuts:
            seq.append(dict(job(w, n, 32, 4 if n<=50000 else 1), ordinal_l1=(r=="l1")))
    return list(reversed(seq)) if reverse else seq


def key(shape, trial):
    final = SHAPES[shape][1]
    if not trial["limit"]:
        return final
    route = "l1" if trial["ordinal_l1"] else "adc"
    return f"{route}.{trial['limit']}.{final}"


def gold(root, panel, full=False):
    count = (152 if panel=="dev" else 256) if full else 32
    data = read(root / (panel + ("-full" if full else "") + "-oracle.json"))["4"]
    require(len(data)==count and all(set(x)==set(map(str,PREFIXES)) for x in data), "bad prefix oracle")
    if full:
        require(data[:32]==gold(root,panel),"changed primary timing controls")
    seen = set()
    for line in (root / (panel + "-gnu.txt")).read_text().splitlines():
        idx,r,w,k,tie,_,*values = line.split()
        i = int(idx)
        if i>=count or (k=="fp" and r!="all"):
            continue
        row = data[i][str(N)]
        name = k if r=="all" else f"{r}.{w}.{k}"
        require(row[name] == list(map(int,values)) and (i,name) not in seen,
                (i,name,"disagrees with resident holdout"))
        if r!="all":
            require(row[f"{r}.{w}.tie"] == int(tie), "different boundary tie")
        seen.add((i,name))
    require(len(seen)==count*27, "missing controls")
    return data


def verify(shape, jobs, series, oracle):
    total = 0
    for test, turn in zip(jobs, series, strict=True):
        params = turn["params"]
        n = str(params["eligible"])
        samples = turn["samples"]
        name = key(shape, params)
        ref = [row[n][name] for row in oracle]
        require(params == test and [s["top"] for s in samples] == ref*test["reps"],
                (shape, n, name, "wrong ranking or workload"))
        require(all(s["us"]>0 and not s["probes"] and not s["route_us"] and
                    (s["adc_tiles"]>0)==name.startswith("adc.") for s in samples), "wrong path")
        total += len(samples)
    return total

def execute(cfg):
    lab = Lab(cfg, ("serve",))
    frozen = check(lab.source, "de", LOCKS, lab.digest)
    tasks = {"dev":lab.source, "german":read(cfg.inputs / "german.json")}
    oracles = {tag:gold(cfg.inputs,tag) for tag in TOPICS}
    references = {tag:sha(cfg.inputs/(tag+"-oracle.json")) for tag in TOPICS}
    lab.record.update(auto=sha(Path(__file__)), inputs_lock=LOCKS["de"], references=references,
                      reverse=cfg.reverse, frozen=frozen)
    for shape in cfg.shapes:
        def visit(owner, folder, request):
            jobs = plan(shape,cfg.reverse)
            for tag in (reversed(TOPICS) if cfg.reverse else TOPICS):
                task = tasks[tag]
                stamp = FRESH if tag=="german" else frozen["payload"]["queries"]
                require(sha(Path(task["queries"]))==stamp, "different topics")
                args = dict(request,index={},q=task["q"],route="none",queries=task["queries"],
                            jobs=jobs,books=lab.source["books"],disk=cfg.disk)
                result = run(owner.exe["serve"],**args)
                require(sha(Path(task["queries"]))==stamp and sha(owner.exe["serve"])==
                        owner.record["tools"]["serve"], "changed query inputs")
                record(folder/(tag+".json"),dict(args=args, receipt=result, queries=stamp))
                print(tag,verify(shape,jobs,result["series"],oracles[tag]),"matches",flush=True)
                if shape=="adc-int8" and cfg.control:
                    from kernel_control import probe
                    probe(folder,tag,args,oracles[tag],owner.exe["serve"],cfg.control)
        lab.case(N,4096,*SHAPES[shape],callback=visit)
    check(lab.source,"de",LOCKS)


def group_name(shape):
    a,b,x,y = SHAPES[shape]
    return f"{N}-4096-{a}-{b}-{x}-" + (str(y) if y else "together")


def physical(root,shape):
    folder=root/group_name(shape)
    src=folder/"evidence.json"
    info=read(src)
    frozen=info["frozen"]
    a,b,x,y=SHAPES[shape]
    files=info["results"]
    before=read(folder/"read.json")
    writes=read(folder/"writes.json")
    reopen=info["reopen"]
    names={"read.json","writes.json","dev.json","german.json"}
    if shape=="adc-int8":
        names.update({"dev-control.json","german-control.json"})
    require(set(files)==names and all(files[p]==sha(folder/p) for p in names),"altered physical evidence")
    columns={"fp" if s=="half" else s for s in (a,b)}
    inputs={k:frozen["payload"][k] for k in columns}
    inputs["books"]=frozen["books"]
    require(fingerprint(frozen)==info["inputs_lock"]==LOCKS["de"] and info["inputs"]==inputs and
            fingerprint(inputs)==info["spec"]["identity"], "different physical source columns")
    initial=before["initial"]
    require(initial==info["create"]["initial"] and writes["after"]==reopen["initial"]
            and all(initial[k]==writes["before"][k] for k in initial if k not in ("txn","file")),
            "local state changed before mutation")
    require(all(reopen["runs"][k][0]["checksum"]==v[0]["checksum"]
                for k,v in before["runs"].items() if isinstance(v,list)), "reopen mismatch")
    stats=dict(compiler=root.name,shape=shape,rows=N,file=initial["file"],active=initial["active"],
               initial_txn=initial["txn"],writer_open_txn=writes["before"]["txn"],
               final_txn=writes["after"]["txn"],evidence=sha(src))
    for op in ("update","delete","reinsert"):
        batch=writes[op]
        require(batch and all(q["us"]>0 for q in batch),"invalid write sample")
        stats[op+"_samples"]=len(batch)
        stats[op+"_write"]=float(np.median([q["process_write"] for q in batch]))
    return stats


def collect(path, shape, tag, oracle, proof):
    folder = path / group_name(shape)
    src = folder / (tag + ".json")
    d = read(src)
    info = read(folder / "evidence.json")
    jobs = plan(shape, info["reverse"])
    spec = info["spec"]
    a,b,x,y = SHAPES[shape]
    require(info["auto"]==sha(Path(__file__)) and
            d["queries"]==(FRESH if tag=="german" else info["frozen"]["payload"]["queries"]) and
            fingerprint(info["frozen"]) == info["inputs_lock"] == LOCKS["de"] and
            d["receipt"]["initial"] == info["create"]["initial"] and
            info["results"][src.name] == sha(src) and
            info["references"][tag] == proof and
            d["args"]["spec"] == spec == dict(rows=N, page=4096, first=a, last=b, a=x, b=y or x,
            split=y is not None, identity=fingerprint(info["inputs"])) and
            d["args"]["q"] == (256 if tag=="german" else 152) and
            d["args"]["jobs"] == jobs and d["args"]["route"] == "none", "invalid provenance")
    series = d["receipt"]["series"]
    verified = verify(shape,jobs,series,oracle)
    stats = {k:d["receipt"][k] for k in ("open_us","load_us","models","initial")}
    stats.update(checked=verified, first_us=series[0]["samples"][0]["us"],
                 first_plan=series[0]["params"], evidence=sha(folder/"evidence.json"), source=sha(src),
                 reverse=info["reverse"], tool=info["tools"]["serve"])
    return stats, {(s["params"]["eligible"],key(shape,s["params"])):s for s in series}

def sample(series):
    # Exclude topic zero on every pass; startup is recorded per process.
    warm = [s for i,s in enumerate(series["samples"]) if i%32]
    v = [s["us"] for s in warm]
    result = dict(zip(("p50","p95","p99"), map(float,np.percentile(v,[50,95,99])), strict=True))
    for k in ("bytes", "records", "adc_or_int8_us", "final_us"):
        result[k] = float(np.median([s[k] for s in warm]))
    result["first_us"] = series["samples"][0]["us"]
    return result


def compare(series, baselines, ref):
    row = sample(series)
    row["vs"] = {}
    for key0, base in baselines.items():
        comp = paired(costs(base),costs(series))
        prior = sample(base)
        comp["win"] = bool(comp["hi"]<0 and row["p50"]<prior["p50"] and row["p95"]<prior["p95"])
        comp["p99_win"] = row["p99"]<prior["p99"]
        row["vs"][key0] = comp
    row["speed"] = all(row["vs"][name]["win"] for name in ("fp","fp128","int8"))
    row["tails"] = all(row["vs"][name]["p99_win"] for name in ("fp","fp128","int8"))
    name = ref[0]
    for base in ("int8","fp","half"):
        outputs = np.asarray([s["top"] for s in series["samples"][:32]])
        target = np.asarray([s[base] for s in ref[1]])
        hits = intersection(outputs,target)
        row[base] = dict(hits=int(hits.sum()),worst=int(hits.min()),
                         ordered=int(np.all(outputs==target,axis=1).sum()),
                         failed=np.flatnonzero(np.any(outputs!=target,axis=1)).tolist())
    row["ties"] = int(sum(s[name.rsplit(".",1)[0]+".tie"] for s in ref[1]))
    row["perfect"] = row["speed"] and row["int8"]["ordered"]==32
    row["overlap99"] = row["speed"] and row["int8"]["hits"]*100>=320*99
    return row

def audit(root, sources, target):
    output = {}
    for tag in TOPICS:
        oracle = gold(root,tag)
        digest = sha(root/(tag+"-oracle.json"))
        for arch in sources:
            loaded, start = {}, {}
            for shape in (*BASELINES,*CASCADES):
                start[shape],loaded[shape] = collect(arch,shape,tag,oracle,digest)
            require(len({x["tool"] for x in start.values()})==1, "binary changed")
            entries = {}
            for n in PREFIXES:
                ref = [s[str(n)] for s in oracle]
                baseline = {s:loaded[s][n,SHAPES[s][1]] for s in BASELINES}
                results = {s:sample(v) for s,v in baseline.items()}
                for shape in CASCADES:
                    for (size, name), data in loaded[shape].items():
                        if size==n:
                            require(name not in results, "duplicate key")
                            results[name] = compare(data, baseline, (name,ref))
                require(len(results)==28, "missing screen")
                entries[str(n)] = results
            panel = arch.name+"."+tag
            require(panel not in output, "duplicate panel")
            output[panel] = dict(start=start, sizes=entries)
            print(panel, sum(s["checked"] for s in start.values()), "verified")
    screens = {}
    for r in ROUTES:
        for w in WIDTHS:
            name = f"{r}.{w}.int8"
            screens[name] = {}
            for test in ("speed","overlap99","perfect","tails"):
                grid = {p:[n for n in PREFIXES if v["sizes"][str(n)][name][test]]
                        for p,v in output.items()}
                grid["common"] = [n for n in PREFIXES if all(n in s for s in grid.values())]
                screens[name][test] = grid
                print(name, test, grid["common"])
    record(target, dict(panels=output, screens=screens, script=sha(Path(__file__))))


if __name__=="__main__":
    if sys.argv[1:2]==["audit"]:
        p=argparse.ArgumentParser(description=__doc__)
        p.add_argument("inputs",type=Path)
        p.add_argument("output",type=Path)
        p.add_argument("panels",type=Path,nargs="+")
        a=p.parse_args(sys.argv[2:])
        audit(a.inputs,a.panels,a.output)
    else:
        p=options()
        p.add_argument("--inputs",type=Path,required=True)
        p.add_argument("--control",type=Path)
        p.add_argument("--reverse",action="store_true")
        p.add_argument("--shapes",choices=(*BASELINES,*CASCADES),nargs="+",
                       default=(*BASELINES,*CASCADES))
        execute(p.parse_args())
