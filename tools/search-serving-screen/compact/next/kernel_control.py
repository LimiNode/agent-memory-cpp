"""Cross the former 384-only L1 and optional #854 on the same live fixture."""
import numpy as np

from comparisons import paired, costs
from layout_lab import record, run
from metrics import WIDTHS
from prepare_nf import require,sha
from profile_lab import job


def probe(folder, tag, args, oracle, primary, control):
    jobs=[dict(job(w,1000000,32),ordinal_l1=True) for w in WIDTHS]
    # Process order ABBA. Reverse width order for the second half.
    exes=[control,primary,primary,control]
    trials=[]
    for i,exe in enumerate(exes):
        params=dict(args,jobs=jobs if i<2 else list(reversed(jobs)))
        stamp=sha(exe)
        result=run(exe,**params)
        require(sha(exe)==stamp and len(result["series"])==4, "incomplete ABBA")
        trials.append(dict(binary=stamp, args=params, receipt=result))
    audit(trials,oracle)
    record(folder/(tag+"-control.json"),trials)


def audit(trials,oracle):
    require(len(trials)==4 and trials[0]["binary"]==trials[3]["binary"]!=
            trials[1]["binary"]==trials[2]["binary"], "not two matched binaries")
    results={}
    for i,t in enumerate(trials):
        seq=t["receipt"]["series"]
        require(t["receipt"]["initial"]==trials[0]["receipt"]["initial"] and
                [s["params"]["limit"] for s in seq]==list(WIDTHS if i<2 else reversed(WIDTHS)),
                "wrong comparison")
        for s in seq:
            w=s["params"]["limit"]
            ref=[row["1000000"][f"l1.{w}.int8"] for row in oracle]
            require(s["params"]==dict(job(w,1000000,32),ordinal_l1=True) and
                    [v["top"] for v in s["samples"]]==ref and
                    all(not v["adc_tiles"] and not v["probes"] and v["us"]>0 for v in s["samples"]),
                    "wrong control result")
            results.setdefault(w,[]).append(costs(s))
    rows=[]
    for w,four in results.items():
        a,b=[np.vstack([four[i] for i in ids]) for ids in ((0,3),(1,2))]
        row=dict(width=w,**paired(a,b))
        for key,batch in (("local",a),("kernel",b)):
            for pct in (50,95,99):
                row[key+"_p"+str(pct)]=float(np.percentile(batch[:,1:],pct))
            row[key+"_first"]=float(batch[0,0])
        row["ratio"]=row["kernel_p50"]/row["local_p50"]
        rows.append(row)
    return rows
