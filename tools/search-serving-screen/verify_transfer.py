"""Audit transfer to new German topics without relevance labels or parameter tuning."""
import argparse
import json
from pathlib import Path

import numpy as np
from threadpoolctl import threadpool_limits

from judge import read, rows
from prepare_nf import require, sha
from prepare_screen import DE
from verify_nf import dot


PRIMARY = {"exact", "int8", "int8x128", "thq128", "thq256", "lsq", "lsq128",
           "bank8-65536-5000", "ff32-8192-5000-thq",
           *(f"ff{w}-8192-{k}" for w in (16,32) for k in (528,5000))}
DEPTH = {"ff32-16384-5000"}
IVF = {f"ivf-65536-{n}-thq" for n in (262144,393216,458752)}


def unit(x):
    require(np.isfinite(x).all() and np.max(np.abs(np.linalg.norm(x,axis=1)-1)) < .001,
            "non-unit or invalid rows")


def teacher(docs, queries):
    # Independent exhaustive matrix multiply. Keep not just ten per tile:
    # recompute the entire numerical fringe, including every boundary tie,
    # with a separately expressed 48x8 FP32 reduction.
    queries = queries.astype(np.float64)
    unit(queries)
    found = [[] for _ in queries]
    for base in range(0,len(docs),16384):
        block = docs[base:base+16384].astype(np.float64)
        unit(block)
        scores = queries @ block.T
        require(np.isfinite(scores).all(), "invalid product")
        boundary = np.partition(scores, -10, axis=1)[:,-10]
        for j,s in enumerate(scores):
            near = np.flatnonzero(s >= boundary[j]-2e-5)
            found[j].append((near+base,s[near]))
    for q,groups in zip(queries,found,strict=True):
        ids = np.concatenate([g[0] for g in groups])
        scores = np.concatenate([g[1] for g in groups])
        high = np.lexsort((ids,-scores))[:10]
        active = scores >= scores[high[-1]]-2e-5
        precise = dot(docs[ids[active]],q.astype(np.float32))
        require(np.max(np.abs(precise-scores[active])) < 1e-5, "fringe disagreement")
        selected = np.lexsort((ids[active],-precise))[:10]
        yield ids[high], ids[active][selected], precise[selected], int(active.sum())


def check_fringe():
    docs = np.random.default_rng(20261220).standard_normal((16420,384),dtype=np.float32)
    docs /= np.linalg.norm(docs,axis=1,keepdims=True)
    docs[[3,5,8,19,280,333,1220,1456,3600,15000,16383,16384,16385]] = docs[0]
    queries = docs[[0,16419,10,101,3633]]
    for i,(_,ids,scores,extent) in enumerate(teacher(docs,queries)):
        values = dot(docs,queries[i])
        selected = np.lexsort((np.arange(len(docs)),-values))[:10]
        require(np.array_equal(ids,selected) and np.array_equal(scores,values[selected]) and
                (i != 0 or extent == 14), "lost tied or near-boundary inputs")


def bootstrap(values):
    draws = np.random.default_rng(20261220).integers(
        len(values),size=(10000,len(values)),dtype=np.int32)
    return np.percentile(values[draws].mean(axis=1),[2.5,97.5]).tolist()


def overlap(values):
    exact = values["exact"]
    truth = [{v[0] for v in x} for x in exact]
    summary = {}
    counts = {}
    for key, data in values.items():
        keep = np.asarray([len(t.intersection(i for i,_ in h)) for t,h in zip(truth,data,strict=True)])
        counts[key] = keep
        ranked = sum([i for i,_ in t] == [i for i,_ in h] for t,h in zip(exact,data,strict=True))
        summary[key] = dict(retained=int(keep.sum()), ordered=ranked,
                            any_loss=int((keep < 10).sum()), multiple=int((keep < 9).sum()),
                            worst=int(10-keep.min()), worst_query=int(keep.argmin()),
                            interval=bootstrap(keep/10), per_query=keep.tolist())
    pairs = {}
    for cap in (528,5000):
        delta = counts[f"ff32-8192-{cap}"]-counts[f"ff16-8192-{cap}"]
        pairs[str(cap)] = dict(ff32_wins=int((delta>0).sum()), ff16_wins=int((delta<0).sum()),
                               net=int(delta.sum()), interval=bootstrap(delta/10))
    return summary, pairs


def check(directory):
    values, incomplete, inputs = {}, {}, {}
    for group,expected in (("primary",PRIMARY),("depth",DEPTH),("ivf",IVF)):
        path = directory/("transfer-"+group+".json")
        raw = read(path)
        inputs[path.name] = sha(path)
        cfg = raw["parameters"]
        record = rows(raw)
        require(record.keys() == expected and raw["population"] == 1000000 and
                cfg["count"] == 709 and cfg["warm"] == 0 and cfg["reps"] == 1
                and cfg["page"] == 4096 and cfg["block"] == 1
                and cfg["database"] and "held_queries" not in cfg
                and cfg["test_b_queries"] and raw["borrowed_build"] == 1,
                "wrong transfer cell")
        if group == "primary":
            primary = cfg
        require(all(cfg[k] == primary[k] for k in ("input","test_b_queries","lsq","database")),
                "different corpus, model, or topics")
        for arm,results in record.items():
            require([v["query"] for v in results] == list(range(709)), "unexpected query order")
            values[arm] = [v["hits"] for v in results]
            incomplete[arm] = sum(not v["complete"] for v in results)
    return inputs, values, incomplete, primary


def proximity(queries, path, digest):
    require(sha(path) == digest, "different dev vectors")
    prior = np.fromfile(path,"<f4").reshape(305,384)
    unit(prior)
    def normalized(values):
        return values/np.linalg.norm(values,axis=1,keepdims=True)
    similarity = (normalized(queries) @ normalized(prior).T).max(axis=1)
    require(np.isfinite(similarity).all() and (similarity < .95).sum() == 699 and
            (similarity < .90).sum() == 678, "different proximity controls")
    return similarity.tolist()


def sensitivity(scores, arms):
    for limit in (.95,.90):
        indices = np.flatnonzero(np.asarray(scores) < limit)
        for key in sorted(arms):
            retained = np.asarray(arms[key]["per_query"])[indices]
            yield dict(dev_similarity_below=limit,arm=key,n=len(indices),
                       retained=int(retained.sum()),any_loss=int((retained<10).sum()),
                       multiple=int((retained<9).sum()),worst=int(10-retained.min()))


def audit(directory):
    check_fringe()
    inputs, values, short, params = check(directory)
    topics = Path(params["test_b_queries"])
    queries = np.fromfile(topics,"<f4").reshape(709,384)
    check_prior = read(directory/"test-b/overlap.json")
    require(sha(topics) == check_prior["queries"] and len(check_prior["previous"]) == 6 and
            len(set(map(bytes,queries))) == len(queries), "foreign transfer topics")
    manifest = read(Path(params["input"])/"manifest.json")
    source = Path(manifest["docs"])
    require(sha(source) == DE, "wrong German collection")
    docs = np.memmap(source,"<f4","r",shape=(1000000,384))
    nearby = proximity(queries,source.with_name("evaluation-query-vectors.f32"),
                       check_prior["previous"]["de"]["sha256"])
    numeric = []
    with threadpool_limits(limits=8, user_api="blas"):
        for i, (high, ids, scores, fringe) in enumerate(teacher(docs,queries)):
            actual = values["exact"][i]
            require(ids.tolist() == [j for j,_ in actual] and
                    scores.tolist() == [v for _,v in actual], f"teacher mismatch: {i}")
            numeric.append(dict(query=i, fringe=fringe, changed=int((high!=ids).sum()),
                                lost=len(set(high)-set(ids))))
    arms, pairs = overlap(values)
    return dict(activation=False, source=sha(Path(__file__)), math=sha(Path(__file__).with_name(
                "verify_nf.py")), docs=DE, queries=sha(topics), inputs=inputs, n=709,
                oracle=numeric, arms=arms, incomplete=short, pairs=pairs, dev_cosine=nearby,
                sensitivity=list(sensitivity(nearby,arms)))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("directory",type=Path)
    p.add_argument("output",type=Path)
    args = p.parse_args()
    result = audit(args.directory)
    with args.output.open("x", encoding="utf-8") as target:
        print(json.dumps(result,sort_keys=True,allow_nan=False),file=target)
