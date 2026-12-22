"""Run Kev's actual local System One. No service is needed by Agent Memory."""
import argparse
import json
import os
import socket
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

import psutil

from independent import questions, task, facts, LETTERS
from run_diagnostics import cpu, emit, plan


def heldout():
    for case, order, names in questions():
        options = dict(zip(LETTERS, names))
        options["unknown"] = "Нет единственного подтверждённого ответа из списка."
        rule = " Подпись и владение аккаунтом не доказывают авторство. Версия не равна подтверждению."
        query = {"who": {"type": "choice", "instructions": case["question"] + rule, "criteria": options},
                 "enough": {"type": "noul", "instructions": "Из списка " + ", ".join(names)
                            + " однозначно подтверждён ровно один ответ на вопрос «" + case["question"] + "»?" + rule}}
        yield task(case, order, {"state": facts(case), "model": "kev-latest", "questions": query},
                   "kev-confirm", names=names)


def inputs(opt):
    yield from plan(opt, "plan", "kev")
    yield from heldout()


def request(port, route, payload=None):
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    body = json.dumps(payload, ensure_ascii=False).encode("utf-8") if payload is not None else None
    r = urllib.request.Request(f"http://127.0.0.1:{port}/v1/{route}", data=body,
                               headers={"Content-Type": "application/json"})
    with opener.open(r, timeout=600) as response:
        return json.load(response)


def run(opt):
    out = Path(opt.output)
    out.mkdir(exist_ok=True, parents=True)
    hf = Path(opt.hf).resolve()
    env = dict(os.environ, HF_HOME=str(hf), HF_HUB_CACHE=str(hf / "hub"),
               HF_HUB_OFFLINE="1", TRANSFORMERS_OFFLINE="1",
               OMP_NUM_THREADS="6", MKL_NUM_THREADS="6", TOKENIZERS_PARALLELISM="false")
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    command = [sys.executable, "-B", "-m", "kev.serve", "--run", opt.adapter,
               "--fallback", opt.adapter, "--device", "cpu", "--host", "127.0.0.1",
               "--port", str(port)]
    started = time.monotonic()
    with (out / "systemone.log").open("x", encoding="utf-8") as log:
        proc = subprocess.Popen(command, cwd=opt.source, env=env, stdout=log, stderr=subprocess.STDOUT,
                                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        try:
            while time.monotonic() - started < 600 and proc.poll() is None:
                try:
                    metadata = request(port, "models")
                    break
                except OSError:
                    time.sleep(.25)
            else:
                raise RuntimeError(f"server not ready: {proc.poll()}")
            root = psutil.Process(proc.pid)
            # Windows venv python.exe may be a 5 MB launcher. Account for
            # its actual inference worker as well, not just the launcher.
            def sample():
                workers = [root, *root.children(recursive=True)]
                return sum(cpu(p) for p in workers), sum(p.memory_info().rss for p in workers)
            with (out / "configuration.json").open("x", encoding="utf-8") as f:
                emit(f, dict(models=metadata, startup_s=time.monotonic() - started, device="cpu", threads=6))
            with (out / "decisions.jsonl").open("x", encoding="utf-8") as f:
                for i, row in enumerate(inputs(opt), 1):
                    before, _ = sample()
                    start = time.perf_counter_ns()
                    row["response"] = request(port, "systemone", row["request"])
                    row["ms"] = (time.perf_counter_ns() - start) / 1e6
                    total, rss = sample()
                    row["cpu_s"] = total - before
                    row["rss"] = rss
                    if rss < 128 * 1024**2:
                        raise RuntimeError("model process accounting invalid")
                    emit(f, row)
                    if i % 24 == 0:
                        print(i, row["group"], flush=True)
                assert i == 144
        finally:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=30)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for arg in ("source", "adapter", "hf", "probe", "cases", "output"):
        parser.add_argument("--" + arg, required=True)
    parser.add_argument("--wsl", action="store_true")
    run(parser.parse_args())
