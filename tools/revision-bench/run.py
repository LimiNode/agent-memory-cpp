"""Run one experiment under a fresh directory, retain every native observation."""
import argparse
import csv
import json
import math
import os
import platform
import subprocess
import time
import tempfile
from collections import defaultdict
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("binary", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--repeats", type=int, default=30)
    parser.add_argument("--sizes", nargs="+", type=int, default=[64, 256, 1024])
    parser.add_argument("--work", type=Path, default=Path.cwd(),
                        help="Directory for private DBs (independent of TMPDIR and the output path)")
    parser.add_argument("--scans", type=int, help="Limit quadratic oracle passes; always at least one")
    parser.add_argument("--advise", action="store_true", help="Also request file-local cache eviction on Linux")
    opt = parser.parse_args()
    if not opt.work.is_dir() or (opt.scans is not None and not 1 <= opt.scans <= opt.repeats):
        parser.error("existing work directory and 1 <= scans <= repeats required")
    if opt.advise and (platform.system() != "Linux" or not hasattr(os, "posix_fadvise")):
        parser.error("--advise requires POSIX file advice on Linux")
    if opt.repeats <= 0 or min(opt.sizes) < 4:
        parser.error("positive repeats and sizes >= 4 required")
    opt.out.mkdir(exist_ok=False)
    groups = defaultdict(list)
    for size, fan in [(n, f) for n in opt.sizes for f in (1, n // 2)]:
        path = opt.out / f"{size}-{fan}.csv"
        with tempfile.TemporaryDirectory(prefix="am-r1-bench-", dir=opt.work.resolve()) as root, \
                path.open("x", encoding="utf-8", newline="") as f:
            database = Path(root) / "data.mdbx"
            command = [str(opt.binary.resolve()), str(database), str(size), str(fan)]

            def run(repeats):
                extra = [str(opt.scans)] if repeats and opt.scans else []
                p = subprocess.run([*command, str(repeats), *extra], capture_output=True, encoding="utf-8")
                if p.returncode:
                    raise RuntimeError(p.stderr[-1024:])
                return p.stdout

            f.write(run(opt.repeats))
            def sample_process(sample, evict):
                if evict:
                    # Only the closed, private fixture. No system-wide cache operation.
                    with database.open("rb") as src:
                        os.fsync(src.fileno())
                        os.posix_fadvise(src.fileno(), 0, 0, os.POSIX_FADV_DONTNEED)
                start = time.perf_counter_ns()
                rows = list(csv.DictReader(run(0).splitlines()))
                elapsed = (time.perf_counter_ns() - start) / 1000
                labels = [r["op"] for r in rows]
                required = ["process-open", "process-first-current", "process-first-history"]
                if labels not in (required, required + ["process-read-bytes"]):
                    raise ValueError(f"unexpected fresh-process output: {labels}")
                prefix = "advised-" if evict else ""
                for row in rows:
                    row["sample"] = sample
                    row["op"] = prefix + row["op"]
                    f.write(",".join(map(str, row.values())) + "\n")
                info = database.stat()
                f.write(f"{size},{fan},{prefix}process-total,{sample},{elapsed:.3f},3,{info.st_size}\n")
                blocks = getattr(info, "st_blocks", None)
                if blocks is not None and not evict:
                    f.write(f"{size},{fan},allocated-bytes,{sample},0,{blocks * 512},{info.st_size}\n")

            for sample in range(opt.repeats):
                # Each fresh process reopens the same closed, unmodified profile.
                sample_process(sample, False)
                if opt.advise:
                    sample_process(sample, True)
        with path.open(encoding="utf-8") as f:
            for row in csv.DictReader(f):
                groups[(size, fan, row["op"])].append(row)
        print(size, fan, "PASS", flush=True)
    stats = []
    for (n, fan, label), rows in groups.items():
        t = sorted(float(r["us"]) for r in rows)
        counts = sorted(int(r["count"]) for r in rows)
        files = sorted(int(r["file_bytes"]) for r in rows)
        stats.append(dict(n=n, fanout=fan, operation=label, samples=len(t),
                          p50_us=t[math.ceil(.5*len(t))-1], p95_us=t[math.ceil(.95*len(t))-1],
                          min_count=counts[0], max_count=counts[-1], peak_bytes=files[-1]))
    with (opt.out / "summary.json").open("x", encoding="utf-8") as f:
        filesystem = None
        if platform.system() == "Linux":
            filesystem = subprocess.check_output(["df", "-T", "-P", str(opt.work.resolve())],
                                                 encoding="utf-8").splitlines()[-1].split()[1]
        json.dump({"platform": platform.platform(), "work": str(opt.work.resolve()),
                   "filesystem": filesystem, "advice_requested": opt.advise, "repeats": opt.repeats,
                   "scans": opt.scans or opt.repeats, "groups": stats}, f, indent=2)


if __name__ == "__main__":
    main()
