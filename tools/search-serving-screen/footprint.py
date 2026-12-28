"""Audit only CLOSED screening fixtures using the matching package's mdbx_stat."""
import argparse
import json
from pathlib import Path
import re
import subprocess

from prepare_nf import require, sha


def footprint(stat, build):
    source = json.loads(build.read_bytes())
    p = source["parameters"]
    db = Path(p["database"]) / "data.mdb"
    require(p["action"] == "build" and db.exists(), "not a built fixture")
    cmd = [stat, "-nef", "-a", db]
    raw = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode("utf-8", errors="replace")
    chunks = raw.split("Status of ")
    report = dict(file_bytes=db.stat().st_size, build=sha(build), stat=sha(stat),
                  page=p["page"], tables={}, raw=raw)
    for section in chunks[1:]:
        name = section.splitlines()[0].strip()
        def metric(key):
            return int(re.search(r"(?m)^\s*" + key + r":\s*(\d+)", section)[1])
        page = metric("Pagesize")
        require(page == p["page"], "page mismatch")
        sizes = [metric(k) for k in ("Branch pages", "Leaf pages", "Large/Overflow pages")]
        report["tables"][name] = dict(rows=metric("Entries"), branch=sizes[0], leaves=sizes[1],
                                      overflow=sizes[2], active_bytes=page*sum(sizes))
    for j, entry in enumerate(source["columns"]):
        expected = (source["population"]+entry["block"]-1)//entry["block"]
        require(report["tables"][f"col{j}"]["rows"] == expected, "population")
    return report


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("stat", type=Path)
    p.add_argument("builds", nargs="+", type=Path)
    args = p.parse_args()
    for path in args.builds:
        result = footprint(args.stat, path)
        with path.with_suffix(".footprint.json").open("x", encoding="utf-8") as f:
            print(json.dumps(result, indent=2, allow_nan=False), file=f)
        print(path.name, result["page"], result["file_bytes"],
              [v["active_bytes"] for k, v in result["tables"].items() if k.startswith("col")])
