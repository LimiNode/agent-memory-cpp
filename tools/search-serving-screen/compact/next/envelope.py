"""Post hoc all-topic prefix sensitivity. Never change the primary budgets."""
from itertools import product

import numpy as np

from auto_panel import PREFIXES, ROUTES, WIDTHS, TOPICS, gold
from metrics import intersection
from prepare_nf import require


def accuracy(root):
    results=[]
    for panel in TOPICS:
        data=gold(root,panel,full=True)
        for n in PREFIXES:
            records=[r[str(n)] for r in data]
            count=len(records)
            def ids(key):
                a=np.asarray([r[key] for r in records])
                require(a.shape==(count,10) and a.dtype.kind in "iu" and a.min()>=0 and a.max()<n
                        and np.all(np.diff(np.sort(a,axis=1),axis=1)>0),"invalid ranking")
                return a
            direct={k:ids(k) for k in ("fp","half","int8")}
            for route,width,final in product(ROUTES,WIDTHS,("int8","half","pq")):
                key=f"{route}.{width}."
                rank=ids(key+final)
                ties=sum(row[key+"tie"] for row in records)
                if width>=n:
                    other="adc" if route=="l1" else "l1"
                    full=direct[final] if final!="pq" else ids(f"{other}.{width}.pq")
                    require(ties==0 and np.array_equal(rank,full),"incorrect exhaustive prefix")
                result=dict(panel=panel,n=n,method=key+final,topics=count,pool_ties=ties)
                for k,ref in direct.items():
                    hits=intersection(rank,ref)
                    result[k+"_hits"]=int(hits.sum())
                    result[k+"_worst"]=int(hits.min())
                    result[k+"_ordered"]=int(np.all(rank==ref,axis=1).sum())
                    result[k+"_overlap99"]=result[k+"_hits"]*100>=count*10*99
                    result[k+"_perfect"]=result[k+"_ordered"]==count
                results.append(result)
    return results

def join(records,screen):
    """Report every pass/failure, first observed pass and first passing suffix."""
    lookup={(r["panel"],r["n"],r["method"]):r for r in records}
    require(len(lookup)==len(records)==len(PREFIXES)*len(TOPICS)*24,"missing panel")
    rows=[]
    for name,panels in screen["screens"].items():
        for label in ("speed","overlap99","perfect"):
            primary=panels[label]["common"]
            for all_topics in (False,True):
                passed=[n for n in primary if not all_topics or label=="speed" or
                        all(lookup[tag,n,name]["int8_"+label] for tag in TOPICS)]
                suffix=[n for n in PREFIXES if all(k in passed for k in PREFIXES if k>=n)]
                rows.append(dict(method=name,gate=label,quality_on="all" if all_topics else "timed",
                                 first=min(passed,default=None),suffix=min(suffix,default=None),
                                 passed=" ".join(map(str,passed)),
                                 lost=" ".join(str(n) for n in primary if n not in passed),
                                 passed_p99=" ".join(str(n) for n in passed if n in panels["tails"]["common"])))
    return rows


def frontier(records, screen):
    """Secondary FP32 / scorer checks. Reuse timings; never relax the primary gate."""
    data = {(r["panel"], r["n"], r["method"]): r for r in records}
    panels = screen["panels"]
    require(set(panels)=={a+"."+p for a in ("auto-gnu","auto-ms") for p in TOPICS},
            "missing physical panel")
    methods = sorted({r["method"] for r in records})
    rows = []
    for method in methods:
        final = method.rsplit(".",1)[-1]
        # There is no exhaustive PQ baseline on every prefix. Use the
        # teacher here, not the closest approximation among the others.
        for teacher in (("fp",final) if final!="pq" else ("fp",)):
            baselines = ["fp","fp128","int8"]
            if teacher=="half":
                baselines.append("half")
            for test in ("overlap99","perfect"):
                passed, quality, speed, tails = [], [], [], []
                for n in PREFIXES:
                    trials = [r["sizes"][str(n)][method] for r in panels.values()]
                    vs = [t["vs"][b] for t in trials for b in baselines]
                    if all(o["win"] for o in vs):
                        speed.append(n)
                    if all(data[tag,n,method][teacher+"_"+test] for tag in TOPICS):
                        quality.append(n)
                    if n in speed and n in quality:
                        passed.append(n)
                        if all(o["p99_win"] for o in vs):
                            tails.append(n)
                stable = [n for n in PREFIXES if all(k in passed for k in PREFIXES if k>=n)]
                rows.append(dict(method=method, teacher=teacher, gate=test,
                                 against=" ".join(baselines),
                                 first=min(passed,default=None), suffix=min(stable,default=None),
                                 speed=" ".join(map(str,speed)), quality=" ".join(map(str,quality)),
                                 passed=" ".join(map(str,passed)), passed_p99=" ".join(map(str,tails))))
    return rows
