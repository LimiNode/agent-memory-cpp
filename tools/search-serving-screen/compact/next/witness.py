"""Preserve exposed row IDs and labels, not texts, models or encoder outputs."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np

from layout_lab import record
from metrics import intersection, judged, measures
from prepare_nf import require, sha


TOPICS = "933f390ebf4d7387dcaa0af6c5143d6c7eebdb38f9f4e3c919bcbd56fe969da6"
SIZES = {"de": (152, 1000000), "sci": (300, 5183), "nf": (323, 3633)}


def digest(arr):
    return hashlib.sha256(np.ascontiguousarray(arr)).hexdigest()


def project(src, out):
    topics = src/"topic-ids.json"
    require(sha(topics) == TOPICS, "different topics or judgments")
    items = json.loads(topics.read_bytes())
    for tag in SIZES:
        path = src/("all-"+tag)/"gnu.npz"
        with np.load(path,allow_pickle=False) as archive:
            teacher = archive["all_0_fp"][:,5:15]
            require(np.array_equal(teacher,teacher.astype("<u4")), "invalid ID")
            items[tag].update(teacher=teacher.astype("<u4").tolist(), archive=sha(path))
    items["de"]["indices"] = np.fromfile(src/"layers/de.held","<i8").tolist()
    record(out, dict(items=items, topic_order=TOPICS))


def check(arr,count,n,width):
    require(arr.shape == (count,width) and arr.dtype == np.dtype("<u4")
            and arr.max() < n and np.all(np.diff(np.sort(arr,axis=1),axis=1)>0),
            "invalid witness")


class Replay:
    def __init__(self, path, tag):
        cfg = json.loads(path.read_bytes())
        self.tag = tag
        self.nq,self.n = SIZES[tag]
        self.outputs = []
        panel = cfg["items"][tag]
        self.ref = np.asarray(panel["teacher"], dtype="<u4")
        self.ids = panel["ids"]
        self.indices = list(map(str,panel.get("indices", self.ids)))
        self.labels = panel["grades"]
        check(self.ref,self.nq,self.n,10)
        require(cfg["topic_order"] == TOPICS and len(self.labels) == self.nq and
                len(self.ids)==len(set(self.ids))==len(set(self.indices))==self.nq and
                all(x and max(x.values())>0 for x in self.labels), "unbound labels")
        self.baseline = judged(self.ref,self.labels)
        self.pools = {}

    def add(self, name, rank, info, pool=None, *, topic_ids=False):
        check(rank,self.nq,self.n,10)
        # R4 historical DE reports label the worst row by held-out source
        # index. The geometry diagnostic uses the external topic ID.
        result = measures(rank, self.ref, self.labels, self.ids if topic_ids else self.indices)
        require(all(v==info[k] for k,v in result.items()), ("unverified results",name))
        scores = judged(rank,self.labels)
        hits = intersection(rank,self.ref)
        if pool:
            selected = self.pools[pool]
            require(np.all(intersection(rank,selected)==10), ("pool escape",name))
            retained = intersection(self.ref,selected)
        else:
            retained = np.full(self.nq,10)
        for i,topic in enumerate(self.ids):
            self.outputs.append(dict(corpus=self.tag,method=name,topic=topic,index=self.indices[i],
                hits=hits[i],filter_loss=10-retained[i] if self.tag=="de" else "",
                final_loss=retained[i]-hits[i] if self.tag=="de" else "",
                ndcg=scores[i,0],mrr=scores[i,1],delta_ndcg=scores[i,0]-self.baseline[i,0],
                delta_mrr=scores[i,1]-self.baseline[i,1]))

    def historical(self,root,base):
        with np.load(root/"history.npz",allow_pickle=False) as data:
            require(set(data.files)==set(base["methods"])|{"old","new","indices"} and
                    list(map(str,data["indices"]))==self.indices and
                    np.array_equal(self.ref,data["full.fp"]), "inconsistent teacher")
            self.pools = {k:data[k] for k in ("old","new")}
            a,b = self.pools.values()
            for arr in (a,b):
                check(arr,self.nq,self.n,128)
            current = np.fromfile(root/"dev-gnu.ranks","<u4").reshape(self.nq,2,2048)
            require(sha(root/"dev-gnu.ranks")==base["ranks"] and np.array_equal(current[:,1,:128],b)
                    and intersection(a,b).sum()==base["common_slots"]
                    and np.all(a==b,axis=1).sum()==base["ordered"], "different pools")
            for key,info in base["methods"].items():
                rank = data[key]
                arm = key.split(".")[0]
                pool = {"scan":"new", "saved":"old"}.get(arm,arm) if arm!="full" else None
                teacher = data[pool+".fp"] if pool else self.ref
                require(digest(rank)==info["digest"] and
                        intersection(rank,teacher).mean()/10==info["conditional"], key)
                self.add(key,rank,info,pool)

    def bridged(self,archive,model,details):
        with np.load(archive,allow_pickle=False) as data:
            require(set(data.files)==set(self.pools), "missing bridge arm")
            for pool in self.pools:
                rank = data[pool]
                info = details[pool]
                self.add("bridge."+model+"."+pool,rank,info,pool)
                present = intersection(self.ref,self.pools[pool]).sum()
                require(info["filter_loss"]==10*self.nq-present and
                        info["final_loss"]==present-info["positions"], "wrong loss assignment")
            require(np.any(data["old"]!=data["new"],axis=1).sum()==details["changed"],
                    "incorrect changed-query count")

    def observed(self,path,report):
        with np.load(path,allow_pickle=False) as data:
            require(set(data.files)==set(report["methods"]) and
                    digest(self.ref)==report["teacher"], "different reference")
            for key,info in report["methods"].items():
                self.add(key,data[key],info)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("parent",type=Path)
    p.add_argument("out",type=Path)
    a=p.parse_args()
    project(a.parent,a.out)
