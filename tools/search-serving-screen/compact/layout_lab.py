"""Run one-shot disposable MDBX fixtures. No input database is accepted."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import stat
import subprocess
from prepare_nf import require, sha


def record(path, value):
    with path.open("x", encoding="utf-8", newline="\n") as out:
        print(json.dumps(value, sort_keys=True, allow_nan=False, separators=(",", ":")), file=out)


def fingerprint(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


def validate_stat(tool, directory, stats, size):
    raw = subprocess.check_output([tool, "-nef", "-a", directory/"data.mdb"],
                                  stderr=subprocess.STDOUT).decode("utf-8", "replace")
    require("v0.14.4" in raw and int(re.search("Last transaction ID: ([0-9]+)", raw)[1]) == stats["txn"],
            "DB version or transaction mismatch")
    seen = set()
    for section in raw.split("Status of ")[1:]:
        key = section.splitlines()[0]
        if key in ("col0", "col1", "fixture"):
            seen.add(key)
            for field, attr in (("Pagesize", None), ("Branch pages", "branch"),
                                ("Leaf pages", "leaf"), ("Large/Overflow pages", "overflow"),
                                ("Entries", "entries")):
                value = int(re.search(field+": ([0-9]+)", section)[1])
                require(value == (size if attr is None else stats[key][attr]), "descriptor mismatch")
    require(seen == set(stats)-{"txn", "file", "active"}, "missing DBI")


def run(exe, **request):
    result = subprocess.run([exe], input=json.dumps(request), text=True, capture_output=True,
                            encoding="utf-8", errors="replace", timeout=1800)
    require(result.returncode == 0, (str(exe), result.returncode, result.stderr[-900:]))
    return json.loads(result.stdout)


def dispose(folder, expected):
    # Only the two regular files created in this invocation's new subdirectory.
    # Preserve failures for diagnosis. Never walk or recursively remove a tree.
    require(folder.resolve() == folder and folder.name == "fresh.mdbx" and
            folder.parent.is_dir() and folder.parent != folder.parent.parent, "unsafe disposable path")
    data, lock = folder/"data.mdb", folder/"data.mdb-lck"
    require(set(folder.iterdir()) == {data, lock}, "unexpected file")
    for p in (data, lock):
        info = p.lstat()
        require(stat.S_ISREG(info.st_mode) and info.st_nlink == 1 and p.resolve() == p,
                "unexpected link")
    require(sha(data) == expected, "database changed under cleanup")
    lock.unlink()
    data.unlink()
    folder.rmdir()

class Lab:
    def __init__(self, cfg, tools=()):
        self.source = json.loads(cfg.cfg.read_bytes())
        self.root = cfg.out.resolve()
        self.root.mkdir(exist_ok=False)
        self.cfg = cfg
        self.exe = {k: cfg.build/(k+".exe") for k in ("physical", "fixture", *tools)}
        self.paths = {}
        self.record = dict(script=sha(Path(__file__)), config=sha(cfg.cfg), stat=sha(cfg.stat),
                           tools={k: sha(v) for k, v in self.exe.items()})

    def digest(self, path):
        p = Path(path)
        if p not in self.paths:
            self.paths[p] = sha(p)
        return self.paths[p]

    def case(self, rows, page, first, last, a, b=None, callback=None):
        label = f"{rows}-{page}-{first}-{last}-{a}-" + (str(b) if b else "together")
        directory = self.root/label
        db = directory/"fresh.mdbx"
        spec = dict(rows=rows, page=page, first=first, last=last, a=a, b=b or a, split=b is not None)
        source = self.source
        inputs = {k: self.digest(source[k]) for k in ("fp" if s == "half" else s for s in (first, last))}
        # Hash the actual producer inputs once for the locked run. The serving
        # process receives only the resulting opaque binding and model IDs.
        inputs["books"] = {p.name: self.digest(p) for p in Path(source["books"]).iterdir()
                           if p.name in ("base", "thresholds") or p.suffix == ".book"}
        spec["identity"] = fingerprint(inputs)
        req = dict(spec=spec, dir=db.as_posix())
        # Refuse before creating the database. Per-group rounding is an
        # estimate, not a promise of peak space on an arbitrary filesystem.
        widths = dict(fp=1536, half=768, int8=388, adc=96, pq=64, tq=60, lsq32=36,
                      plsq4=36, plsq6=52, rslm1=52)
        logical = widths[first]+(widths[last] if first != last else 0)
        blocks = (rows+a-1)//a + ((rows+b-1)//b if b else 0)
        estimate = rows*(logical+2) + blocks*(page+32)
        require(shutil.disk_usage(self.root).free > estimate + (256 << 20), "check free space")
        directory.mkdir(exist_ok=False)
        print(label, flush=True)
        create = run(self.exe["fixture"], action="create", input=source, **req)
        path = db/"data.mdb"
        initial = sha(path)
        widths = [v for v in (128, 512, 2048, 5000) if v <= rows]
        r = run(self.exe["physical"], reps=self.cfg.reps, widths=widths, disk=self.cfg.disk, **req)
        validate_stat(self.cfg.stat, db, r["initial"], page)
        require(create["initial"] == r["initial"] and sha(path) == initial, "read-only first open")
        record(directory/"read.json", r)
        if callback is not None:
            callback(self, directory, req)
            require(sha(path) == initial, "serving changed file")
        m = run(self.exe["fixture"], action="mutate", reps=self.cfg.edits, **req)
        final = sha(path)
        v = run(self.exe["physical"], reps=1, widths=widths, **req)
        require(m["after"] == v["initial"] and all(v["runs"][k][0]["checksum"] == series[0]["checksum"]
                for k, series in r["runs"].items() if isinstance(series, list)), "changed after reopen")
        record(directory/"writes.json", m)
        record(directory/"evidence.json", dict(self.record, inputs=inputs, spec=spec,
               initial=initial, final=final, create=create, reopen=v,
               results={p.name: sha(p) for p in directory.glob("*.json")}))
        dispose(db, final)

def options():
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("build", "stat", "cfg", "out"):
        p.add_argument(key, type=Path)
    p.add_argument("--disk", default="")
    p.add_argument("--reps", type=int, default=101)
    p.add_argument("--edits", type=int, default=12)
    return p


def screen(lab, rows):
    for page in (4096, 256):
        for size in (1, 4, 8, 16, 21, 32, 64, 128):
            lab.case(rows, page, "fp", "fp", size)
        for size in (1, 4, 8, 16, 25, 32, 64, 128):
            lab.case(rows, page, "adc", "pq", size)
        for a, b in [(g, g) for g in (1, 4, 8, 16, 32, 64, 128)] + [(42, 63), (128, 16), (42, 4)]:
            lab.case(rows, page, "adc", "pq", a, b)


if __name__ == "__main__":
    parser = options()
    parser.add_argument("--rows", type=int, default=65537)
    parser.add_argument("--smoke", action="store_true")
    args = parser.parse_args()
    l = Lab(args)
    if args.smoke:
        l.case(args.rows, 256, "adc", "pq", 42, 63)
        l.case(args.rows, 4096, "fp", "fp", 21)
    else:
        screen(l, args.rows)
