"""Source identity, document identity and replica identity are different keys."""
import argparse
import json
from pathlib import Path
import numpy as np

from audit_federation import fit, contract_controls
from layout_lab import record
from metrics import judged
from ordinal_reference import fp32, int8
from prepare_nf import require,sha


SAMPLES = {
    "federate1": "80834183caccd53af98c766f6f13655c019e6c011180587cf45dc7a0477905e7",
    "part-gnu": "af3a5c8c719a20a9b3f40638a145faeeede1475205ff3917609ad72a07f4be62",
    "federate-ms": "ef678656255ea3d4ca58ae27ae3b5af510004346eecd0b91a05ef824e21211b5",
    "part-ms": "a3aa050792df381f43438c51aedc41e9c303a6e8dc235a9396e060b8b45d6ac9",
}
TOPICS="933f390ebf4d7387dcaa0af6c5143d6c7eebdb38f9f4e3c919bcbd56fe969da6"


def compose(entries,depth,params,policy):
    # Fixed version, access universe and global document namespace in this
    # fixture. A group denotes one logical source, not a document ID.
    votes={}
    for source,group,generation,space,ranked in entries:
        require(generation==7 and space=="e5-v1","stale or foreign")
        for i,(doc,score) in enumerate(ranked[:depth]):
            key=(doc,7)
            bucket=votes.setdefault(key,{})
            a,b=params[group]
            value=a+b*score if policy=="calibrated" else 1/(61+i)
            origin=source if policy=="raw" else group if policy=="group" else 0
            bucket[origin]=max(bucket.get(origin,-np.inf),value)
    def priority(doc):
        scores=votes[doc,7]
        return -sum(scores[group] for group in sorted(scores)),doc
    return sorted((k[0] for k in votes),key=priority)


def common(ids,query,raw,score_fn=int8):
    score=score_fn(raw[np.asarray(ids)],query)
    return np.asarray(ids)[np.lexsort((ids,-score))[:10]].tolist()


def sweep(folder,labels,raw,floats,q,witness):
    name=folder.name
    require(sha(folder/"receipt.json")==SAMPLES[name],"changed source fixture")
    r=json.loads((folder/"receipt.json").read_bytes())
    require(sha(folder/"samples.json")==r["results"] and r["rejected_stale"] and
            sha(folder/"request.json")==r["request"],"source not bound")
    samples=json.loads((folder/"samples.json").read_bytes())["queries"]
    require(len(samples)==323,"rankings")
    ranks=[[s["ranked"] for s in item["mixed"]] for item in samples]
    truth=[{int(k):v for k,v in row.items()} for row in labels]
    params=[fit([s[j] for s in ranks],truth) for j in range(3)]
    use=[i for i in range(323) if i%5]
    test=[labels[i] for i in use]
    report={}
    for depth in (16,64,256):
        answers={policy:[[] for _ in range(4)] for policy in
                 ("raw","group","max","calibrated","int8","fp","int8_group64","int8_raw64")}
        for i in use:
            local=[(j,j,7,"e5-v1",hits) for j,hits in enumerate(ranks[i])]
            slot,=[s for s in samples[i]["workspace"] if s["limit"]==3*depth and s["depth"]==depth]
            pool=slot["ids"]
            require(len(pool)==len(set(pool)), "shared pool contains duplicates")
            for rep in range(4):
                votes=local if rep==0 else local+[(3,*local[rep-1][1:])]
                for key in ("raw","group","max","calibrated"):
                    ranking=compose(votes,depth,params,key)
                    require(ranking==compose(reversed(votes),depth,params,key),"fan-out order changed")
                    require(set(ranking)==set(pool),"different pool")
                    answers[key][rep].append(ranking[:10])
                    if key in ("group","raw"):
                        answers["int8_"+key+"64"][rep].append(common(ranking[:64],q[i],raw))
                    if key=="raw":
                        # Recompute *after* replicating and regrouping. The raw
                        # vote order can change even with identical membership.
                        for k,source,score_fn in (("int8",raw,int8),("fp",floats,fp32)):
                            result=common(ranking,q[i],source,score_fn)
                            require(result==slot[k]["top"], ("common rerank drift",k))
                            answers[k][rep].append(result)
        for key,sets in answers.items():
            baseline=np.asarray(sets[0])
            rows=[]
            for changed in sets:
                hits=np.asarray(changed)
                delta=int(np.any(hits!=baseline,axis=1).sum())
                if key not in ("raw","int8_raw64"):
                    require(not delta,"replica affected "+key)
                scores=judged(hits,test)
                rows.append(dict(ndcg=float(scores[:,0].mean()),mrr=float(scores[:,1].mean()),
                                 changed=delta))
            report[f"{depth}.{key}"]=rows
            witness[f"{name}.{depth}.{key}"]=np.asarray(sets,dtype="<u4")
        require(any(v["changed"] for v in report[f"{depth}.raw"]),"missing negative control")
    for field in (2,3):
        invalid=list(local[0])
        invalid[field]=None
        try:
            compose([invalid],16,params,"group")
        except ValueError:
            continue
        raise AssertionError("unbound source admitted")
    return dict(params=params,topics=len(use),reversed_checked=True,results=report)


def run(root,archive):
    from binding import LOCKS, check
    cfg=json.loads((root/"nf.json").read_bytes())
    proof=check(cfg,"nf",LOCKS)
    require(sha(root/"topic-ids.json")==TOPICS,"topic projection")
    labels=json.loads((root/"topic-ids.json").read_bytes())["nf"]["grades"]
    raw=np.memmap(cfg["int8"],"u1","r").reshape(3633,388)
    floats=np.memmap(cfg["fp"],"<f4","r").reshape(3633,384)
    q=np.fromfile(cfg["queries"],"<f4").reshape(323,384)
    witness={}
    output={name:sweep(root/name,labels,raw,floats,q,witness) for name in SAMPLES}
    for a,b in (("federate1","federate-ms"),("part-gnu","part-ms")):
        print(a,output[a]["results"]["64.raw"])
        require(output[a]["results"]==output[b]["results"],"different compiler outcomes")
    with archive.open("xb") as file:
        np.savez_compressed(file,**witness)
    return dict(source=proof,controls=contract_controls(),reports=output,predictions=sha(archive))


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("root",type=Path)
    p.add_argument("out",type=Path)
    args=p.parse_args()
    record(args.out,run(args.root,args.out.with_suffix(".npz")))
