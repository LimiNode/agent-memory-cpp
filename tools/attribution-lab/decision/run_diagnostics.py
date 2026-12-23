"""Synthetic diagnostics; plan/replay come from the supplied C++17 kit. No product dependency."""
import argparse
import hashlib
import json
import platform
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).parent
HOLDOUT = "6434f9df47f0e6c2c6209e05d94c5ec6e028b723def859cc7de27d9882fdb509"


def plan(options, *args):
    cmd = [options.probe, options.cases, *args]
    if options.wsl:
        cmd = ["wsl.exe", "-e", *cmd]
    p = subprocess.run(cmd, capture_output=True, check=True, encoding="utf-8")
    print(p.stderr.strip(), flush=True)
    for line in p.stdout.splitlines():
        yield json.loads(line)


def traces(options):
    yield from plan(options, "plan", "full")
    for seed in [2147, 73, 606]:
        for row in plan(options, "plan", "sample"):
            row["request"]["seed"] = seed
            row["group"] += str(seed)
            yield row


def cpu(p):
    t = p.cpu_times()
    return t.user + t.system


def infer(llm, row, encode):
    body = encode(row["request"])
    row["sha256"] = hashlib.sha256(body).hexdigest()
    before = cpu(llm.process)
    start = time.perf_counter_ns()
    resp = llm.request("/v1/chat/completions", body)
    row["ms"] = (time.perf_counter_ns() - start) / 1e6
    row["cpu_s"] = cpu(llm.process) - before
    row["rss"] = llm.process.memory_info().rss
    row["response"] = resp
    return row


def emit(f, row):
    print(json.dumps(row, ensure_ascii=False, separators=(",", ":")), file=f, flush=True)


def run(opt):
    sys.path.insert(0, opt.pm1)
    import local_model as pm
    assert hashlib.sha256((HERE / "holdout.json").read_bytes().replace(b"\r\n", b"\n")).hexdigest() == HOLDOUT
    out = Path(opt.output)
    out.mkdir(exist_ok=True, parents=True)
    with (out / "replay.jsonl").open("x", encoding="utf-8") as f:
        for row in plan(opt, "replay"):
            emit(f, row)
    with (out / "fresh.jsonl").open("x", encoding="utf-8") as f, pm.serve(opt.server, opt.model, 1) as llm:
        info = dict(llm.info, processor=platform.processor(), platform=platform.platform(), holdout=HOLDOUT)
        props = llm.request("/props")
        info.update({k: props.get(k) for k in ("chat_template", "default_generation_settings", "build_info")})
        with (out / "configuration.json").open("x", encoding="utf-8") as meta:
            emit(meta, info)
        for i, row in enumerate(traces(opt), 1):
            emit(f, infer(llm, row, pm.encode))
            if i % 24 == 0:
                print(i, row["group"], flush=True)
        assert i == 744


def arguments():
    p = argparse.ArgumentParser()
    for arg in ("server", "model", "pm1", "probe", "cases", "output"):
        p.add_argument("--" + arg, required=True)
    p.add_argument("--wsl", action="store_true")
    return p.parse_args()


if __name__ == "__main__":
    run(arguments())
