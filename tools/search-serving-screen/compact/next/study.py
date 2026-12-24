"""Rebuild compact audit tables from captured outputs, without documents or engines."""
import argparse
import csv
import hashlib
import json
from pathlib import Path

import numpy as np

from layout_lab import record
from metrics import intersection, judged, measures, paired, read, summarize
from prepare_nf import require,sha
from witness import Replay


def load(path):
    return json.loads(path.read_bytes())


def identity(a):
    return hashlib.sha256(np.ascontiguousarray(a)).hexdigest()


def write(folder, name, rows):
    fields = list(dict.fromkeys(k for row in rows for k in row))
    require(fields and name.endswith(".csv"), "no rows")
    with (folder/name).open("x", encoding="utf-8", newline="") as out:
        writer=csv.DictWriter(out,fieldnames=fields,lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


def display(k,v):
    obj = {"method":k}
    for key in ("positions","recall","worst_hits","first_worst_id","p05_hits","fp_order",
                "identical_sets","filter_loss","final_loss","pool_ties","top_ties","direct_order",
                "direct_overlap","direct_missed","conditional","oracle_changed","rescored_changed",
                "changed_vs_native","changed_vs_live","archive_decode_changed","hits_train","hits_other"):
        if key in v:
            obj[key]=v[key]
    if "ndcg10" in v:
        for name in ("ndcg10","mrr10"):
            m=v[name]
            for field in ("mean","delta","down","up","tail_loss_010","worst","first_worst_id"):
                obj[name+"_"+field]=m[field]
            obj[name+"_lo"],obj[name+"_hi"]=m["ci95"]
    return obj


def fresh(root,out):
    summary,tail=[],[]
    stats={}
    for name in ("german","fiqa"):
        report=load(root/(name+"-quality.json"))
        ranks, rows=read(root,name,"gnu")
        other=read(root,name,"ms")
        require(np.array_equal(ranks,other[0]) and all(np.array_equal(rows[k],other[1][k])
                for k in rows), "different compiler outcomes")
        observed=summarize(root,name,"gnu")
        require(observed==report["gnu"]==report["ms"] and not report["changed_slots"]
                and not any(report["changed_queries"].values()), "incorrect metrics")
        fp=rows["all",0,"fp"][:,2:]
        topics=load(root/name/"selection.json")
        labels=topics.get("qrels")
        if labels is not None:
            base=judged(fp,labels)
        for tag,item in observed["methods"].items():
            summary.append(dict(corpus=name,**display(tag,item)))
            route,w,k=tag.split(".")
            hits=rows[route,int(w),k][:,2:]
            scores=intersection(hits,fp)
            if labels is not None:
                grades=judged(hits,labels)
            for i,topic in enumerate(topics["ids"]):
                r=dict(corpus=name, topic=topic, method=tag, hits=scores[i],
                       exact=int(np.array_equal(hits[i],fp[i])))
                if labels is not None:
                    r.update(ndcg=grades[i,0],mrr=grades[i,1],
                             delta_ndcg=grades[i,0]-base[i,0], delta_mrr=grades[i,1]-base[i,1])
                tail.append(r)
        misses=load(root/(name+"-miss.json"))
        lost=observed["methods"]["l1.2048.int8"]["direct_missed"]
        require(len(misses)==lost and all(m["score"]>m["cutoff"] and not m["tie_at_cut"]
                and m["l1_rank"]>2048 for m in misses),"not all misses verified")
        stats[name]=dict(misses=lost,positions=int(ranks.size),orders=len(fp)*len(rows))
    write(out,"holdout.csv",summary)
    write(out,"topics.csv",tail)
    blank=load(root/"nonempty/blank.json")
    stats["sensitivity"]=dict(n=len(blank["empty"]), ids=blank["affected"],
                              blank_misses=blank["empty_misses"])
    write(out,"sensitivity.csv",[dict(**display(k,v),order=v.get("direct_order",""))
                                 for k,v in blank["methods"].items()])
    record(out/"fresh.json",stats)


def historic(root,out):
    base=load(root/"continuity.json")
    replay_ids=Replay(root/"exposed-truth.json","de")
    replay_ids.historical(root,base)
    full=base["methods"]
    rows=[display(k,v) for k,v in full.items()]
    replay=load(root/"rslm-replay.json")
    require(replay["assigned"]==replay["archived"]==replay["flat"] and replay["size"]==463258
            and all(info["changed"]==0 for info in replay["methods"].values()), "RSLM drift")
    rows.extend(display("rslm."+k,v) for k,v in replay["methods"].items())
    proof=load(root/"seed-v4.json")
    require(proof["effective"]==20260957 and proof["n"]==proof["same"]==18362 and
            proof["assignment"]==proof["gold"] and proof["same_output"]==152, "bad seed control")
    assignments=[]
    for k in ("lsq32","plsq4","plsq6"):
        cfg=load(root/"assignment"/(k+".json"))
        require(cfg["count"]==18362 and (k=="lsq32" or
                cfg["results"]["strong"]["matches_gold"]==18362), "old overlap")
        for name,v in cfg["results"].items():
            assignments.append(dict( **display(k+"."+name,v),
                                    **{field:v.get(field,"") for field in
                                       ("seed","batch","mse","matches_gold","matches_flat")}))
    for model,details in load(root/"bridge/report.json")["methods"].items():
        name=root/"bridge"/(model.replace(".","-")+".npz")
        require(details["results"]==sha(name),"changed bridge results")
        replay_ids.bridged(name,model,details)
        rows.extend(display("bridge."+model+"."+which,details[which]) for which in ("old","new"))
    for name in ("lsq32","plsq4","plsq6","pq"):
        require(not full["saved."+name]["archive_decode_changed"] and
                not full["scan."+name]["oracle_changed"], "old assignment parity")
    require(full["saved.pq"]["pq_rows_equal"]==18362, "PQ drift")
    write(out,"history.csv",rows)
    write(out,"history-topics.csv",replay_ids.outputs)
    write(out,"assignment.csv",assignments)


def observed(root,out):
    summary=[]
    tails=[]
    for tag in ("nf","sci"):
        rpt=load(root/"exposed"/(tag+".json"))
        require(rpt["predictions"]==sha(root/"exposed"/(tag+".npz")), "transfer outputs")
        replay=Replay(root/"exposed-truth.json",tag)
        replay.observed(root/"exposed"/(tag+".npz"),rpt)
        tails.extend(replay.outputs)
        for k,v in rpt["methods"].items():
            profile=rpt["profiles"][k.split(".")[0]]
            summary.append(dict(corpus=tag,topics=rpt["topics"],present=profile["present"],
                                overlap=profile["overlap"],**display(k,v)))
    write(out,"exposed.csv",summary)
    write(out,"exposed-topics.csv",tails)


class FitCheck:
    """Check that the offline tables actually cross the claimed treatments."""
    def __init__(self,root,sample):
        from binding import LOCKS
        from layout_lab import fingerprint
        de=load(root/"german-provenance.json")["frozen"]
        require(fingerprint(de)==LOCKS["de"],"source books")
        self.de=de["books"]
        self.data=load(root/"fiqa-provenance.json")
        self.files=dict(self.data["files"], **load(root/"fiqa-quality.json")["gnu"]["inputs"])
        self.fit={}
        self.base={}
        for profile in ("fixed","joint"):
            fit=load(root/profile/"fit.json")
            extra=load(root/(profile+"-v4")/"fit.json")
            nominal=fit["hashes"]
            for item in (fit,extra):
                require(item["mode"]==profile and item["train"]==identity(sample) and
                        item["rows"]==len(sample) and item["corpus"]==self.files["fp"] and
                        item["omp"]==8 and item["faiss"]==fit["faiss"], "inconsistent training")
            require(fit["seed"]==20261221 and nominal["train.u4"]==identity(sample) and
                    extra["method"]==[1,32,20260957] and fit["methods"]["lsq32"]==[1,32,20260925]
                    and extra["thresholds"]==nominal["thresholds"] and extra["base"]==nominal["base"]
                    and extra["book"]!=nominal["lsq32.book"], "inconsistent LSQ control")
            self.fit[profile]=dict(nominal,effective=extra["book"])
        require(all(self.de[k]==self.fit["fixed"][k]!=self.fit["joint"][k]
                    for k in ("base","thresholds")),"unexpected base fit")

    def verify(self,mode,codec,report):
        require(report["mode"]==mode and report["codec"]==codec and report["omp"]==4 and
                report["topics"]==648 and report["files"]==self.files,"wrong fitted inputs")
        if codec=="rotation":
            require(mode=="fixed" and set(report["controls"])=={"canonical","identity"} and
                    len({x["book"] for x in report["controls"].values()})==2,"rotation fit")
            return
        base=self.fit["joint"] if mode in ("base","joint") else self.de
        book=self.fit.get(mode,self.de)
        if codec=="simple":
            center=report["centers"]
            if mode=="recenter":
                require(center not in (self.de["base"],self.fit["joint"]["base"]),"not recentered")
            else:
                require(center==base["base"],"wrong THQ base")
            require(report["pq"]==book["pq.book"] and report["thresholds"]==base["thresholds"]
                    and report["encoder"]==self.data["encoder"],"different encoder or PQ book")
            reference=self.base["base"][1] if mode=="joint" else self.files["adc"]
            require((report["packed"]==reference)==(mode!="base"),"wrong THQ assignments")
            self.base[mode]=(center,report["packed"])
            return
        require((report["centers"],report["packed"])==self.base[mode],"mixed THQ encoders")
        lsq=codec=="lsq32"
        seed=20260957 if lsq else 74565
        native=report["assignments"][codec]
        extra=lsq and mode in self.fit
        expected=book["effective" if extra else codec+".book"]
        require(native["book"]==expected and native["effort"]==[16,4,4] and native["seed"]==seed,
                "assignment policy mismatch")
        if extra:
            for k,chosen in (("nominal_fit",seed),("nominal_both",20260925)):
                obs=report["assignments"][k]
                require(obs["seed"]==chosen and obs["book"]==book[codec+".book"],
                        "missing seed distinction")
        if mode=="transport":
            controls=report["assignments"]
            require(all(x["book"]==expected for x in controls.values()) and
                    controls["quick"]["effort"]==controls["quick_seed"]["effort"]==[1,1,1]
                    and controls["quick_seed"]["seed"]==seed and
                    controls["transfer"]["seed"]==20260921, "transfer assignment mismatch")


def transfers(root,out):
    from effects import effects
    contrasts={}
    panels,comparisons,quality=[],[],[]
    selection=load(root/"fiqa"/"selection.json")
    labels,ids=selection["qrels"],selection["ids"]
    ranks,rows=read(root,"fiqa","gnu")
    fp=rows["all",0,"fp"][:,2:]
    truth=judged(fp,labels)
    support={}
    sample=np.random.default_rng(20261221).choice(57638,25000,replace=False).astype("<u4")
    mask=np.zeros(57638,dtype=bool)
    mask[sample]=True
    blank=set(load(root/"nonempty/blank.json")["empty"])
    sizes={"in_fit":int(mask[fp].sum()),"other":int((~mask[fp]).sum())}
    verify=FitCheck(root,sample)
    for mode in ("transport","fixed","base","joint","recenter"):
        for codec in ["simple","lsq32","plsq4","plsq6"]+(["rotation"] if mode=="fixed" else []):
            path=root/(mode+"-"+codec)
            report=load(path/"report.json")
            verify.verify(mode,codec,report)
            require(sha(path/"predictions.npz")==report["predictions"] and
                    report["train_teacher"]==sizes["in_fit"] and
                    report["teacher"]==identity(fp.astype("<u4")), "different population")
            if mode=="transport" and codec=="simple":
                require(not any(report["audit"]["pq"]["native_pq_changed"].values()),
                        "packed scorer drift")
            with np.load(path/"predictions.npz",allow_pickle=False) as archive:
                require(set(archive.files)==set(report["methods"]), "missing answer")
                for name,metric in report["methods"].items():
                    rank=archive[name]
                    require(rank.shape==fp.shape and rank.dtype==np.dtype("<u4")
                            and rank.max()<57638 and np.all(np.diff(np.sort(rank,axis=1),axis=1)>0)
                            and identity(rank)==metric["ids"],"invalid prediction")
                    present=(fp[:,:,None]==rank[:,None,:]).any(axis=2)
                    require(int(present.sum())==metric["positions"] and
                            int((present & mask[fp]).sum())==metric["hits_train"] and
                            int((present & ~mask[fp]).sum())==metric["hits_other"], "fit overlap")
                    row=display(name,metric)
                    suffix=name.split(".")[-1]
                    if suffix not in ("cos","dot","packed"):
                        if suffix.startswith("l1"):
                            pool=ranks[:,0,:int(suffix[2:])]
                        else:
                            require(suffix.startswith("adc"),"unknown route")
                            pool=ranks[:,1,:int(suffix[3:])]
                        require(pool.shape[1] in (128,2048) and np.all(intersection(rank,pool)==10),
                                "ranking outside the frozen pool")
                        coverage=int(intersection(fp,pool).sum())
                        row.update(filter_loss=fp.size-coverage,final_loss=coverage-int(present.sum()))
                    panels.append(dict(profile=mode,codec=codec,**row,
                                       training_ratio=row["hits_train"]/sizes["in_fit"],
                                       other_ratio=row["hits_other"]/sizes["other"]))
                    if name in ("fp.dot","fp.cos"):
                        require(all((set(ref)^set(hits)) <= blank
                                    for ref,hits in zip(fp,rank,strict=True)), "unexpected FP64 loss")
                    check=measures(rank,fp,labels,ids)
                    require(all(metric[k]==v for k,v in check.items()),"inconsistent quality")
                    scorer=name.split(".")[0]
                    if scorer in ("base","tq","pq","lsq32","plsq4","plsq6","rslm1") and suffix not in ("packed","dot"):
                        require((mode,name) not in contrasts,"repeated contrast")
                        contrasts[mode,name]=np.column_stack((present.sum(axis=1)/10,judged(rank,labels)))
                    if not name.endswith(".cos"):
                        continue
                    scores=judged(rank,labels)
                    hits=intersection(rank,fp)
                    if mode=="transport":
                        support[codec,name]=scores
                    if mode!="transport" and (codec,name) in support:
                        other=support[codec,name]
                        for i,what in enumerate(("ndcg10","mrr10")):
                            delta=scores[:,i]-other[:,i]
                            lo,hi=paired(delta)
                            comparisons.append(dict(profile=mode,codec=codec,method=name,metric=what,
                                mean=float(delta.mean()),lo=lo,hi=hi,worst=float(delta.min()),
                                down=int((delta<0).sum()),up=int((delta>0).sum()),
                                tail_loss_010=int((delta<=-.10).sum())))
                    for i,t in enumerate(ids):
                        quality.append(dict(profile=mode,codec=codec,method=name,topic=t,
                            hits=hits[i],ndcg=scores[i,0],mrr=scores[i,1],
                            delta_ndcg=scores[i,0]-truth[i,0],delta_mrr=scores[i,1]-truth[i,1]))
    write(out,"domain.csv",panels)
    write(out,"effects.csv",effects(contrasts,ids))
    write(out,"domain-topics.csv",quality)
    write(out,"relative-to-transfer.csv",comparisons)
    record(out/"domain.json",sizes)


TRAIN="1f581860cff679989f0661fb27623c650bc130e8ed4593b0abe08e5474c00b80"


def source_fit(root,out):
    expected={"pq":[8,20260924,25,3], "lsq32":[1,32,20260957],
              "plsq4":[8,4,74565],"plsq6":[8,6,74565]}
    import binding
    from layout_lab import fingerprint
    proof=load(root/"german-provenance.json")["frozen"]
    require(fingerprint(proof)==binding.LOCKS["de"],"DE model binding")
    books=proof["books"]
    results=[]
    for codec,knobs in expected.items():
        fit=load(root/"source-fit"/(codec+".json"))
        require(fit["rows"]==25000 and fit["codec"]==codec and fit["knobs"]==knobs and
                fit["training"]==TRAIN and fit["thresholds"]==books["thresholds"] and
                fit["base"]==books["base"] and fit["reference"]==books[codec+".book"] and
                fit["omp"]==8 and fit["faiss"]=="1.15.0" and
                fit["runner"]==sha(Path(__file__).with_name("source_fit.py")) and
                (fit["fresh"]==fit["reference"])==(fit["equal"]==fit["total"]),"invalid source replay")
        results.append(fit)
    require(len({x["residual"] for x in results})==len({x["runner"] for x in results})==1,
            "changed source residuals")
    write(out,"source-fit.csv",results)


def source_drift(root,out):
    from witness import check
    truth=Replay(root/"exposed-truth.json","de")
    location=root/"source-fit"
    rows=[]
    with np.load(root/"history.npz",allow_pickle=False) as history:
        pool=history["old"]
        check(pool,truth.nq,truth.n,128)
        require(np.array_equal(truth.ref,history["full.fp"]),"DE teacher")
        for codec in ("lsq32","plsq4","plsq6"):
            report=load(location/(codec+"-drift.json"))
            ref=load(root/"assignment"/(codec+".json"))
            path=location/(codec+"-drift.npz")
            fit=location/(codec+".json")
            require(report["codec"]==codec and report["docids"]==ref["union"] and
                    report["gold"]==ref["results"]["gold"]["codes"] and
                    report["predictions"]==sha(path) and report["fit"]==sha(fit) and
                    report["omp"]==4 and report["faiss"]=="1.15.0" and
                    report["runner"]==sha(Path(__file__).with_name("source_drift.py")) and
                    (report["assigned"]==report["gold"])==(report["same_codes"]==18362)
                    and 0<=report["same_codes"]<=18362,"invalid source assignments")
            data=load(fit)
            with np.load(path,allow_pickle=False) as result:
                require(set(result.files)==set(report["profiles"])=={"saved","assigned"},"test arms")
                for name in result.files:
                    observed=result[name]
                    check(observed,truth.nq,truth.n,10)
                    compare=report["profiles"][name]
                    require(np.all(intersection(observed,pool)==10) and
                            compare["order"]==np.all(observed==history["saved."+codec],axis=1).sum(),
                            "invalid source order")
                    if data["equal"]==data["total"]:
                        require(report["same_codes"]==compare["same_vector"]==18362 and
                                compare["order"]==152,"different result on identical book")
                    metrics=measures(observed,truth.ref,truth.labels,truth.indices)
                    rows.append(dict(**display(codec+"."+name,metrics),**compare,
                        same_codes=18362 if name=="saved" else report["same_codes"]))
    write(out,"source-drift.csv",rows)


def source_blas(root,out):
    fit=load(root/"source-fit/plsq6.json")
    books=load(root/"german-provenance.json")["frozen"]["books"]
    expected=dict(train=TRAIN,thresholds=books["thresholds"],base=books["base"],
                  historical=books["plsq6.book"],reproduced=fit["fresh"],
                  pyd="31bf800d7899fd93538c02b556422017da73187fc25d56a9b174116f1aa5b3d5")
    tuning=dict(train_iters=25,train_ils_iters=8,encode_ils_iters=16,
                icm_iters=4,nperts=4,random_seed=74565)
    panels=[]
    models=set()
    variants={}
    for threads in (1,36):
        receipt=load(root/"plsq6-blas-control"/f"split6-omp8-blas{threads}.json")
        require(receipt["runner_sha256"]==sha(Path(__file__).with_name("plsq6_blas_control.py")) and
                receipt["inputs"]==expected and receipt["residual_sha256"]==fit["residual"] and
                receipt["tuning"]==tuning and receipt["omp"]==8 and
                receipt["blas_threads"]==threads and receipt["stages"]==6 and
                receipt["group_zero_based"]==5 and receipt["dimensions"]==48 and
                receipt["rows"]==25000 and receipt["nbits"]==8 and receipt["faiss"]=="1.15.0",
                "different BLAS experiment")
        require(receipt["threadpool_started"]==receipt["threadpool_after_fit"] and
                any(t["internal_api"]=="openblas" and t["num_threads"]==threads and
                    t["filepath"]=="libopenblas.dll" for t in receipt["threadpool_started"]),
                "missing runtime BLAS control")
        models.add((receipt["faiss_openblas_sha256"],receipt["split_sha256"]))
        groups=receipt["groups"]
        own="reproduced" if threads==1 else "historical"
        other="historical" if threads==1 else "reproduced"
        require(set(groups)=={own,other} and
                groups[own]["reference_group_sha256"]==receipt["book_sha256"] and
                groups[own]["equal_words"]==groups[own]["words"]==73728 and
                groups[own]["unequal_by_stage"]==[0]*6 and groups[own]["max_abs"]==0 and
                groups[other]["words"]==73728 and groups[other]["equal_words"]==0 and
                groups[other]["unequal_by_stage"]==[12288]*6 and
                groups[other]["max_abs"]==0.006397056393325329,
                "changed split result")
        variants[threads]=groups
        for model,v in groups.items():
            panels.append(dict(blas_threads=threads,reference=model,**v,
                               output=receipt["book_sha256"],source=receipt["runner_sha256"]))
    require(len(models)==1,"different BLAS library or training split")
    for model in ("historical","reproduced"):
        require(variants[1][model]["reference_group_sha256"]==
                variants[36][model]["reference_group_sha256"],"different reference split")
    write(out,"source-blas.csv",panels)


def cuts(root,out):
    d=root/"cuts"
    rpt=load(d/"report.json")
    inputs=load(root/"fiqa"/"selection.json")
    ids,labels=inputs["ids"],inputs["qrels"]
    pools,control=read(root,"fiqa","gnu")
    fp=control["all",0,"fp"][:,2:]
    base=load(root/"transport-simple/report.json")
    fitted=load(root/"joint-simple/report.json")
    require(rpt["source"]==TRAIN and rpt["source_base"]==base["centers"] and
            rpt["cuts100"]==base["thresholds"] and rpt["de25_difference"]==1152 and
            rpt["files"]==base["files"] and rpt["encoder"]==base["encoder"] and
            rpt["teacher"]==base["teacher"] and rpt["predictions"]==sha(d/"predictions.npz"),
            "cut control source")
    models=rpt["profiles"]
    require(len({x["t"] for x in models.values()}|{rpt["cuts100"]})==4 and
            models["de25"]["train"]==models["prefix25"]["train"]==TRAIN and
            models["fiqa25"]["train"]!=TRAIN,"cut inputs did not vary")
    require(all(models["fiqa25"][k]==fitted[j] for k,j in
                (("c","centers"),("t","thresholds"),("book","pq"),("side","side"),("packed","packed"))),
            "different target refit")
    results=[]
    differences=[]
    empty=load(root/"nonempty/blank.json")["empty"]
    for tag in ("prefix25","de25","fiqa25"):
        values,rows=read(d,tag,"gnu")
        require([sha(d/(tag+"-gnu"+ext)) for ext in (".txt",".ranks")]==models[tag]["matched"]
                and all(np.array_equal(rows["all",0,k],control["all",0,k])
                        for k in ("fp","half","int8")),"different direct controls")
        for (route,width,k),batch in rows.items():
            if not width:
                continue
            j=("l1","adc").index(route)
            pool=values[:,j,:width]
            top=batch[:,2:]
            scores=measures(top,fp,labels,ids)
            hits=int(intersection(fp,pool).sum())
            scores.update(filter_loss=fp.size-hits,final_loss=hits-scores["positions"],
                          pool_ties=int(batch[:,0].sum()))
            require(scores["final_loss"]>=0 and (k!="fp" or scores["final_loss"]==0),
                    "rebuilt filter inconsistency")
            if k!="pq":
                direct=control["all",0,k][:,2:]
                missing=~(direct[:,:,None]==pool[:,None,:]).any(axis=2)
                scores.update(direct_order=int(np.all(top==direct,axis=1).sum()),
                              direct_missed=fp.size-int(intersection(direct,pool).sum()))
                blank=int(np.isin(direct[missing],empty).sum())
            else:
                blank=""
            key=f"{route}.{width}.{k}"
            before=control[route,width,k][:,2:]
            different=np.any(top!=before,axis=1)
            delta=judged(top,labels)-judged(before,labels)
            for i,metric in enumerate(("ndcg","mrr")):
                v=delta[:,i]
                lo,hi=paired(v)
                differences.append(dict(profile=tag,method=key,metric=metric,
                    changed=int(different.sum()),blank_direct_misses=blank,
                    delta=float(v.mean()),lo=lo,hi=hi,
                    positive=int((v>0).sum()),negative=int((v<0).sum()),
                    tail_loss_010=int((v<=-.10).sum()),worst=float(v.min()),
                    worst_topic=ids[int(v.argmin())]))
            results.append(dict(profile=tag,scope="refilter",**display(f"{route}.{width}.{k}",scores)))
    with np.load(d/"predictions.npz",allow_pickle=False) as data:
        require(set(data.files)==set(rpt["methods"]),"different cut controls")
        for key in data.files:
            tag,name=key.split("_",1)
            rank=data[key]
            require(rank.shape==fp.shape and rank.dtype==np.dtype("<u4") and
                    rank.max()<57638 and np.all(np.diff(np.sort(rank,axis=1),axis=1)>0) and
                    identity(rank)==rpt["methods"][key]["ids"],"invalid cut ranking")
            scores=measures(rank,fp,labels,ids)
            expected=rpt["methods"][key]
            require(all(expected[k]==v for k,v in scores.items()),"changed cut scores")
            if tag=="fiqa25":
                require(expected==fitted["methods"][name],"different fixed-pool target result")
            suffix=name.split(".")[-1]
            if suffix not in ("cos","dot","packed"):
                j=0 if suffix.startswith("l1") else 1
                width=int(suffix[2 if j==0 else 3:])
                pool=pools[:,j,:width]
                require(width in (128,2048) and np.all(intersection(rank,pool)==10),
                        "changed fixed pool")
                hits=int(intersection(fp,pool).sum())
                scores.update(filter_loss=fp.size-hits,final_loss=hits-scores["positions"])
            results.append(dict(profile=tag,scope="fixed_or_full",**display(name,scores)))
    write(out,"source-cuts.csv",results)
    write(out,"cut-effects.csv",differences)


def federation(root,out):
    from layout_lab import fingerprint
    from binding import LOCKS
    evidence=load(root/"replica3.json")
    require(fingerprint(evidence["source"])==LOCKS["nf"],"different federation space")
    archive=root/"replica3.npz"
    require(sha(archive)==evidence["predictions"], "changed federation results")
    truth=Replay(root/"exposed-truth.json","nf")
    test=[g for i,g in enumerate(truth.labels) if i%5]
    rows=[]
    contrasts=[]
    with np.load(archive,allow_pickle=False) as data:
        require(len(evidence["reports"])==4 and len(data.files)==96,"missing votes")
        for group,report in evidence["reports"].items():
            require(report["topics"]==len(test)==258 and report["reversed_checked"] and
                    len(report["results"])==24, "different split")
            for key,batch in report["results"].items():
                depth,method=key.split(".")
                results=data[group+"."+key]
                reference=data[group+"."+depth+".fp"][0]
                contrasts.append(dict(group=group,depth=depth,
                                  **display(method,measures(results[0],reference,test,[x for j,x in enumerate(truth.ids) if j%5]))))
                require(results.shape==(4,258,10) and results.dtype==np.dtype("<u4")
                        and results.max()<3633 and np.all(np.diff(np.sort(results,axis=2),axis=2)>0)
                        and len(batch)==4 and (method in ("raw","int8_raw64") or
                        not any(v["changed"] for v in batch)), "replica influence")
                for i,(rep,table) in enumerate(zip(("none","A","B","C"),batch,strict=True)):
                    scores=judged(results[i],test)
                    require(int(np.any(results[i]!=results[0],axis=1).sum())==table["changed"]
                            and scores[:,0].mean()==table["ndcg"] and scores[:,1].mean()==table["mrr"],
                            (group,key,rep,"replica result"))
                    rows.append(dict(group=group,depth=depth,policy=method,clone=rep,**table))
    write(out,"federation.csv",rows)
    write(out,"federation-effects.csv",contrasts)


def geometry(root,out):
    summary=[]
    for tag in ("nf","sci","de"):
        truth=Replay(root/"exposed-truth.json",tag)
        report=load(root/"geometry"/(tag+".json"))
        files=root/"geometry"/(tag+".npz")
        require(sha(files)==report["predictions"] and len(report["results"])==12,
                "changed geometry experiment")
        with np.load(files,allow_pickle=False) as data:
            for name,info in report["results"].items():
                levels,width=map(int,name.split("."))
                rank=data[name]
                truth.add(name,rank,info,topic_ids=True)
                counts=data["coverage."+name]
                require(counts.shape==(truth.nq,) and np.all(counts<=10) and
                        np.all(counts>=intersection(rank,truth.ref)) and
                        int(counts.sum())==truth.ref.size-info["filter_loss"]==
                        info["positions"]+info["final_loss"] and
                        np.all(rank==data["direct"],axis=1).sum()==info["direct_order"],
                        "incorrect geometry counts")
                summary.append(dict(corpus=tag,levels=levels,width=width,
                    thermometer_bytes=48*(levels-1),**display(name,info)))
    write(out,"geometry.csv",summary)


def banks(root,out):
    from banks import audit_quality
    data=audit_quality(root)
    require(data==load(root/"bank-quality-v3.json"),"unstable bank quality")
    results=[]
    for name,q in data["results"].items():
        cross = {"compiler_"+k:v for k,v in data["ms"].get(name,{}).items()}
        results.append({k:v for k,v in dict(name=name,**q,**cross).items()
                        if k!="hit_hist"})
    write(out,"bank.csv",results)


def dispatch(root,out):
    from dispatch_guest import CASES, LOCK, verify
    src=root/"dispatch"
    info=load(src/"dispatch.json")
    trials=[verify(src/(k+".log"),k) for k in CASES]
    require(info["reports"]==trials and
            info["launcher"]==sha(Path(__file__).with_name("dispatch_guest.py")) and
            info["inputs"]=={k:LOCK[k] for k in ("boot","init","qemu")} and
            all(len(info[k])==64 for k in ("image","exe","launcher")),"changed dispatch tests")
    write(out,"dispatch.csv",[dict(exe=info["exe"],**r) for r in trials])


def resident(root,out):
    from banks import audit_times
    data=audit_times(root)
    require(data==load(root/"bank-times.json"),"unverified resident results")
    results=[]
    for turn,pairs in data.items():
        for key,arches in pairs.items():
            for arch,r in arches.items():
                results.append(dict(turn=turn,arch=arch,method=key,
                    **{k:v for k,v in r.items() if not isinstance(v,dict)},
                    **{k+"_"+p:x for k in ("route","total") for p,x in r[k].items()}))
    write(out,"ram.csv",results)


def vm(root,out):
    from vm_audit import run
    data=run(root)
    require(data==load(root/"vm.json"),"unverified guest results")
    rows=[]
    matched=[]
    topics=load(root/"german/selection.json")["ids"]
    for policy,methods in data["results"].items():
        for key,r in methods.items():
            row=dict(cache=policy,method=key,
                     **{k:v for k,v in r.items() if not isinstance(v,(dict,list))})
            row.update({"host_"+k:v for k,v in r["host"].items()})
            row.update({"first_"+k:v for k,v in r["first"].items()})
            row.update({s+"_"+p:v for s,values in r["rest"].items() for p,v in values.items()})
            rows.append(row)
            require(len(r["first_eight"])==8,"unmatched warm/cache diagnostic")
            for idx,trial in enumerate(r["first_eight"]):
                matched.append(dict(cache=policy,method=key,topic=topics[idx],
                                    query_index=idx,first=idx==0,**trial))
    write(out,"vm.csv",rows)
    write(out,"vm-matched-eight.csv",matched)
    allocation=load(root/"host-extents.json")
    require({v["name"]:v["bytes"] for v in allocation}==
            {"documents.f32":1536000000,"de.int8":388000000},"different allocation sample")
    placement=[]
    for v in allocation:
        cursor=0
        sizes=[]
        for extent in v["extents"]:
            require(extent["vcn"]==cursor and extent["clusters"]>0 and extent["lcn"]>=0,
                    "invalid logical allocation")
            cursor+=extent["clusters"]
            sizes.append(extent["clusters"]*4096)
        require(cursor==(v["bytes"]+4095)//4096,"different NTFS allocation unit")
        placement.append(dict(name=v["name"],bytes=v["bytes"],cluster_bytes=4096,
                              extents=len(sizes),smallest=min(sizes),largest=max(sizes)))
    write(out,"host-layout.csv",placement)


def lowram(root,out):
    from lowram import audit
    import lowram128
    try:
        lowram128.audit(root)
    except ValueError as error:
        require(str(error)=="THQ still fits: do not claim the intended pressure",
                "unexpected qualification failure")
    else:
        raise ValueError("the archived negative control no longer fails")
    boundary=[]
    proto=load(root/"lowram-protocol.json")
    require(proto["ram"]==128 and proto["count"]==8 and
            proto["source"]==sha(Path(lowram128.__file__)),"different negative protocol")
    for policy in ("writeback","none"):
        for name in ("int8","l2048","i393"):
            directory=root/("lowram128-"+policy)
            info=load(directory/(name+".json"))
            log=directory/(name+".log")
            text=log.read_text(errors="replace")
            meta=json.loads(next(line[5:] for line in text.splitlines() if line.startswith("DATA ")))
            total=meta["loaded"]["MemTotal:"]*1024
            require(info["log"]==sha(log) and info["script"]==proto["source"] and
                    info["exe"]==proto["binary"] and info["ram"]==128 and
                    "GUEST-EXIT-0" in text and not meta["loaded"]["SwapTotal:"] and
                    total>=96000000,"invalid boundary control")
            boundary.append(dict(cache=policy,method=name,ram_mib=128,
                                 visible_bytes=total,thq_bytes=96000000,qualified=False))
    write(out,"lowram-boundary.csv",boundary)
    data=audit(root)
    require(data==load(root/"lowram.json"),"unverified lower-RAM screen")
    rows=[]
    samples=[]
    topics=load(root/"german/selection.json")["ids"]
    for policy,methods in data["results"].items():
        for key,r in methods.items():
            row=dict(cache=policy,method=key,
                     **{k:v for k,v in r.items() if not isinstance(v,(dict,list))})
            row.update({"host_"+k:v for k,v in r["host"].items()})
            row.update({"first_"+k:v for k,v in r["first"].items()})
            row.update({s+"_"+p:v for s,values in r["rest"].items() for p,v in values.items()})
            rows.append(row)
            require(len(r["first_eight"])==8,"unmatched lower-RAM samples")
            for idx,trial in enumerate(r["first_eight"]):
                samples.append(dict(cache=policy,method=key,topic=topics[idx],
                                    query_index=idx,first=idx==0,**trial))
    write(out,"lowram.csv",rows)
    write(out,"lowram-topics.csv",samples)


def auto(root,out):
    from envelope import accuracy,frontier,join
    from auto_panel import audit,gold,group_name,physical,TOPICS,BASELINES,CASCADES
    from kernel_control import audit as controls
    checked=[]
    fixtures=[]
    for arch in ("auto-gnu","auto-ms"):
        fixtures.extend(physical(root/arch,s) for s in (*BASELINES,*CASCADES))
        folder=root/arch/group_name("adc-int8")
        proof=load(folder/"evidence.json")
        for tag in TOPICS:
            path=folder/(tag+"-control.json")
            trials=load(path)
            require(proof["results"][path.name]==sha(path) and
                    trials[1]["binary"]==proof["tools"]["serve"],"changed control")
            for row in controls(trials,gold(root,tag)):
                checked.append(dict(panel=arch+"."+tag,**row))
    write(out,"kernel.csv",checked)
    write(out,"fixtures.csv",fixtures)
    audit(root,[root/"auto-gnu",root/"auto-ms"],out/"auto.json")
    source=load(out/"auto.json")
    all_topics=accuracy(root)
    write(out,"envelope.csv",all_topics)
    write(out,"thresholds.csv",join(all_topics,source))
    write(out,"frontier.csv",frontier(all_topics,source))
    curves=[]
    startup=[]
    for panel,entries in source["panels"].items():
        for k,r in entries["start"].items():
            startup.append(dict(panel=panel,profile=k,**{x:r[x] for x in
                                ("open_us","load_us","checked","first_us","reverse")},
                                first_plan=json.dumps(r["first_plan"],sort_keys=True,separators=(",",":")),
                                file=r["initial"]["file"],active=r["initial"]["active"]))
        for size,v in entries["sizes"].items():
            for method,r in v.items():
                row=dict(panel=panel,eligible=int(size),method=method)
                row.update({k:z for k,z in r.items() if not isinstance(z,dict)})
                for key in ("fp","half","int8"):
                    if key in r:
                        row.update({key+"_"+k:x for k,x in r[key].items() if k!="failed"})
                for key,b in r.get("vs",{}).items():
                    row.update({key+"_"+k:b[k] for k in ("b_minus_a_us","lo","hi","win","p99_win")})
                curves.append(row)
    write(out,"auto.csv",curves)
    write(out,"startup.csv",startup)


PARTS=[fresh,historic,observed,transfers,source_fit,source_drift,source_blas,cuts,federation,geometry,banks,dispatch,resident,vm,lowram,auto]
if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("root",type=Path)
    p.add_argument("out",type=Path)
    p.add_argument("--parts",nargs="+",choices=[f.__name__ for f in PARTS])
    args=p.parse_args()
    args.out.mkdir()
    for part in PARTS:
        if not args.parts or part.__name__ in args.parts:
            print("Audit",part.__name__,flush=True)
            part(args.root,args.out)
    record(args.out/"tables.json",{p.name:sha(p) for p in args.out.iterdir()})
