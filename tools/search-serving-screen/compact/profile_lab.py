"""Cross-check every measured ranking against the frozen resident experiment."""
import hashlib
import json
from pathlib import Path
import subprocess

import numpy as np
from binding import check, LOCKS
from layout_lab import Lab, fingerprint, options, record, run
from prepare_nf import require, sha


def paths(source, route):
    if route.startswith("ivf"):
        return dict(ivf={k: source["ivf"][k] for k in ("cells", "counts", "order", "mean")})
    if route.startswith("ff"):
        return dict(seeds=[{k: row[k] for k in ("cells", "counts", "order", "coarse", "scale", "fine")}
                           for row in source["seeds"]])
    require(route == "none", "unsupported route")
    return {}


def job(limit, n, count=152, reps=1, sweep=False):
    return dict(limit=limit, eligible=n, count=count, reps=reps, sweep=sweep)


def expected(spec, route, limit):
    if route == "none":
        route = "all" if not limit else ("scan" if spec["first"] == "adc" else "int8")
    return f"{route}_{limit}_{spec['last']}"


def reject(exe, parameters, why):
    result = subprocess.run([exe], input=json.dumps(parameters), text=True, capture_output=True,
                            encoding="utf-8", errors="replace", timeout=60)
    require(result.returncode == 1 and not result.stdout and
            "serve: "+why in result.stderr, (why, result.stderr[-300:]))

class Sessions:
    def __init__(self, lab):
        cfg = lab.cfg
        self.cfg = cfg
        self.source = lab.source
        self.name = cfg.cfg.stem
        require(self.name in ("de", "sci", "nf"), "dataset")
        signatures = check(self.source, self.name, LOCKS, lab.digest)
        self.lock = fingerprint(signatures)
        self.inputs = self.source["n"]
        self.oracle = np.load(cfg.oracle)
        self.oracle_sha = sha(cfg.oracle)
        self.exe = lab.exe["serve"]
        self.token = lab.record["tools"]["serve"]
        self.negatives = False
        self.inspect_drift(lab)

    def inspect_drift(self, lab):
        base = Path(self.source["books"])/"base"

        # A different valid-size table, not a short read or missing file.
        original = base.read_bytes()
        require(len(original) == 6144, "base extent")
        altered = bytes([original[0] ^ 1])+original[1:]
        foreign = hashlib.sha256(altered).hexdigest()

        def drift(path):
            return foreign if path == base else lab.digest(path)

        try:
            check(self.source, self.name, LOCKS, drift)
        except ValueError as exc:
            require("foreign payload" in str(exc), "unexpected drift error")
        else:
            raise ValueError("unapproved model")

    def verify(self, folder, req, route, jobs, pressure=0, suffix=""):
        spec = req["spec"]
        source = self.source
        require(spec["rows"] == self.inputs, "use a qualified fixture")
        args = dict(req, index=paths(source, route), q=source["q"], route=route, jobs=jobs,
                    queries=source["queries"], books=source["books"], pressure=pressure, disk=self.cfg.disk)
        if not self.negatives:
            reject(self.exe, dict(args, spec=dict(spec, identity="f"*64)), "stale fixture")
            reject(self.exe, dict(args, input="disabled"), "unexpected serving input")
            reject(self.exe, dict(args, index={}, route="ivf5k"), "unexpected index")
            reject(self.exe, dict(args, jobs=[job(0, 9)]), "unsupported query shape")
            self.negatives = True
        result = run(self.exe, **args)
        require(len(result["series"]) == len(jobs), "missing timing")
        for request, series in zip(jobs, result["series"], strict=True):
            require(request == series["params"], "incorrect timing job")
            limit, eligible = request["limit"], request["eligible"]
            actual = np.array([s["top"] for s in series["samples"]])
            count, reps = request["count"], request["reps"]
            require(actual.shape == (count*reps, 10) and np.all(actual >= 0) and
                    np.all(actual < eligible) and np.all(np.diff(np.sort(actual, axis=1), axis=1) > 0) and
                    np.array_equal(actual, np.tile(actual[:count], (reps, 1))), "nondeterministic")
            if eligible == self.inputs:
                label = expected(spec, route, limit)
                require(np.array_equal(actual[:count], self.oracle[label][:count, 5:15]), label)
                series["oracle"] = label
        require(sha(self.exe) == self.token, "binary changed")
        record(folder/(route+suffix+".series.json"),
               dict(args=args, receipt=result, oracle=self.oracle_sha, inputs=self.lock))

    def measure(self, lab, folder, req):
        spec, n = req["spec"], self.inputs
        both = spec["first"] != spec["last"]
        solo = not both
        quant = both and spec["first"] == "int8"
        profile = self.cfg.plan
        count = self.cfg.count
        quick = self.name != "de"
        limits = [0] if solo else [128] if quant else [128, 256, 512]
        # Distinguish the very first call from the first of a later job.
        base = [job(k, n, count) for k in limits]
        if profile == "direct":
            require(spec["first"] == "adc" and not spec["split"] and
                    spec["last"] in ("tq", "pq", "lsq32", "plsq4", "plsq6", "rslm1"),
                    "co-located residuals only")
            self.verify(folder, req, "none", [job(0, n, count)], suffix="-direct")
            return
        if profile == "confirm":
            # One long-lived handle per sequence. Paired ABBA, including
            # first/last partial tiles. No other local experiments scheduled.
            require(not quick and count >= 32, "confirm on DE")
            k = limits[0]
            sizes = (100, 300, 500, 1000, 1250, 2000, 5000, 7500, 10000, 12500, 15000, 17500,
                     20000, 25000, 50000, 100000, 250000, 500000, 750000, n)
            self.verify(folder, req, "none",
                        [job(k, size, 32, 4 if size <= 50000 else 1) for size in sizes],
                        suffix="-ranges")
            abba = (False, True, True, False)
            if solo or quant:
                self.verify(folder, req, "none", [job(k, n, count, 3)])
            else:
                self.verify(folder, req, "none", [dict(job(k, n, count), stage=s) for s in abba])
                self.verify(folder, req, "ivf393", [job(k, n, count, sweep=s) for s in abba])
                if spec["last"] in ("pq", "int8", "fp"):
                    self.verify(folder, req, "ff8192", [job(k, n, count), job(0, n, count)])
            return
        if profile == "depth":
            require(not quick and both and not quant, "ADC required")
            for tag in ("none", "ivf393", "ff8192"):
                jobs = [job(k, n, count, sweep=tag == "ivf393") for k in
                        (32, 64, 128, 256, 512, 1024, 2048, 5000)]
                self.verify(folder, req, tag, jobs, suffix="-depth")
            return
        if profile == "combined":
            # Single import. Each session below still owns a new process and
            # its own environment, bindings, model load and first request.
            if spec["last"] in ("fp", "half", "int8", "pq"):
                sizes = (100, 300, 500, 1000, 1250, 2000, 5000, 10000, 20000, 50000, 100000,
                         250000, 500000, 750000, n)
                self.verify(folder, req, "none",
                            [job(limits[0], size, min(32, count), 4 if size <= 50000 else 1)
                             for size in sizes], suffix="-ranges")
            warm = [job(k, n, count, 3 if k == limits[0] and spec["last"] in
                        ("fp", "int8", "pq", "half") else 1) for k in limits]
            self.verify(folder, req, "none", warm)
            self.verify(folder, req, "none", [job(limits[0], n, 32)], 64 << 20, "-limited")
            if both and not quant:
                # Direct much larger pools are timed for the paired PQ case.
                for tag in ("ff8192", "ivf393"):
                    ann = [job(0, n, count)] if tag == "ff8192" else []
                    if tag == "ivf393" and spec["last"] == "pq":
                        ann.append(job(0, n, 32))
                    ann.append(job(128, n, count))
                    if tag == "ivf393":
                        ann.append(job(128, n, count, sweep=True))
                    if spec["last"] in ("fp", "pq", "int8"):
                        ann.append(job(512, n, 32, sweep=tag == "ivf393"))
                    self.verify(folder, req, tag, ann)
                if spec["last"] in ("fp", "pq", "int8"):
                    self.verify(folder, req, "ff16384", [job(0, n, count), job(128, n, count)])
                    self.verify(folder, req, "ff16", [job(0, n, count), job(128, n, count)])
                    jobs = [job(0, n, 32), job(128, n, 32)]
                    self.verify(folder, req, "ivf5k", jobs)
                    self.verify(folder, req, "ivf5k", jobs, 64 << 20, "-limited")
                    self.verify(folder, req, "ivf393", [job(128, n, 32, sweep=True)], 64 << 20, "-limited")
            return
        if profile == "grid":
            self.verify(folder, req, "none", base)
            return
        if profile == "ann":
            require(both and not quant, "shape")
            for tag in ("ff8192", "ff16384", "ff16", "ivf5k", "ivf393"):
                jobs = [job(0, n, count), *base]
                if tag == "ivf393":
                    jobs.append(job(128, n, count, sweep=True))
                self.verify(folder, req, tag, jobs)
            return
        if profile == "scale":
            # Prefix only; not a claim for sparse eligibility.
            for k in limits[:1]:
                sizes = (100, 300, 500, 1000, 1250, 2000, 5000, 10000, 20000, 50000, 100000,
                         250000, 500000, 750000, n)
                cases = [job(k, size, min(32, count), 4 if size <= 50000 else 1) for size in sizes]
                self.verify(folder, req, "none", cases, suffix="-ranges")
            return
        self.verify(folder, req, "none", base)
        if profile == "smoke":
            if both and not quant:
                self.verify(folder, req, "ivf1k", [job(0, n, count), *base])
            return
        require(not quick, "need DE-1M")
        if profile == "full":
            if both and not quant:
                self.verify(folder, req, "ivf393", [job(128, n, count), job(128, n, count, sweep=True)])
                self.verify(folder, req, "ff8192", [job(0, n, count), job(128, n, count)])
            return
        if profile == "pressure":
            self.verify(folder, req, "none", [job(limits[0], n, count)], 64 << 20, "-limited")
            if both and not quant:
                for tag, jobs, pressure in (
                        ("ivf5k", [job(0, n, count), job(128, n, count)], 64 << 20),
                        ("ivf393", [job(128, n, count, sweep=True)], 64 << 20)):
                    self.verify(folder, req, tag, jobs)
                    self.verify(folder, req, tag, jobs, pressure, "-limited")
            return
        if profile == "long":
            self.verify(folder, req, "none", [job(limits[0], n, count, 4)], suffix="-long")
            return
        raise ValueError(profile)

# Heterogeneous widths, no duplicate base: the final byte code is a
# separate plane only if there really is a second representation.
SHAPES = {"fp": ("fp", "fp", 21, None), "half": ("half", "half", 21, None),
          "fp128": ("fp", "fp", 128, None), "exact128": ("adc", "fp", 128, 21),
          "base128": ("adc", "pq", 128, 63), "small": ("adc", "pq", 42, 4),
          "adc-wide-int8": ("adc", "int8", 128, 21),
          "int8": ("int8", "int8", 21, None), "exact": ("adc", "fp", 42, 21),
          "int128": ("int8", "fp", 21, 21), "adc-int8": ("adc", "int8", 42, 21),
          "adc-half": ("adc", "half", 42, 21), "pair": ("adc", "pq", 25, None),
          "split": ("adc", "pq", 42, 63), "wide": ("adc", "pq", 128, None),
          "tq": ("adc", "tq", 26, None), "lsq32": ("adc", "lsq32", 30, None),
          "plsq4": ("adc", "plsq4", 30, None), "plsq6": ("adc", "plsq6", 27, None),
          "rslm1": ("adc", "rslm1", 27, None)}


if __name__ == "__main__":
    p = options()
    p.add_argument("--oracle", type=Path, required=True)
    p.add_argument("--plan", choices=("smoke", "grid", "scale", "ann", "full", "pressure", "long", "combined",
                                     "confirm", "depth", "direct"),
                   required=True)
    p.add_argument("--count", type=int, default=152)
    p.add_argument("--page", type=int, default=4096)
    p.add_argument("--shapes", choices=SHAPES, nargs="+", required=True)
    args = p.parse_args()
    lab = Lab(args, ("serve",))
    lab.record.update(profile_driver=sha(Path(__file__)))
    s = Sessions(lab)
    for name in args.shapes:
        lab.case(s.inputs, args.page, *SHAPES[name], callback=s.measure)
    check(lab.source, s.name, LOCKS)  # bypass the cache after all reads
    require(sha(args.oracle)==s.oracle_sha, "changed oracle")
