"""Separate local controls. A different checkpoint is not a prompt-only contrast."""
import argparse
import hashlib
import json
import socket
import subprocess
import sys
import time
from pathlib import Path

from independent import confirmation
from run_diagnostics import infer, emit, plan

QWEN = "9465e63a22add5354d9bb4b99e90117043c7124007664907259bd16d043bb031"


def data(opt):
    base = list(plan(opt, "plan", "quick"))
    holdout = [r for r in confirmation(base[0]["request"]) if r["group"] == "confirm-?"]
    if opt.think:
        base = [r for r in base if r["group"] == "base?"]
    for row in [*base, *holdout]:
        request = row["request"]
        if opt.think:
            request.update(temperature=0.6, top_p=0.95, top_k=20, min_p=0.0, max_tokens=448,
                           chat_template_kwargs={"enable_thinking": True})
        yield row


def run(opt):
    sys.path.insert(0, opt.pm1)
    import local_model as pm
    out = Path(opt.output)
    out.mkdir(exist_ok=False, parents=True)
    checksum = pm.digest(opt.model)
    if checksum != opt.sha256.lower() or (opt.think and checksum != QWEN):
        raise ValueError("unexpected GGUF")
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    command = [opt.server, "--offline", "--no-webui", "--host", "127.0.0.1",
               "--port", str(port), "--model", opt.model, "-t", "8", "-tb", "12",
               "-np", "1", "-c", "2048", "--jinja", "--chat-template-kwargs",
               json.dumps({"enable_thinking": opt.think}), "--reasoning-budget",
               "384" if opt.think else "0", "--cache-ram", "0", "--log-disable"]
    start = time.monotonic()
    proc = subprocess.Popen(command, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    try:
        llm = pm.Local(f"http://127.0.0.1:{port}", proc.pid)
        while time.monotonic() - start < 600 and proc.poll() is None:
            try:
                if llm.request("/health").get("status") == "ok":
                    break
            except OSError:
                time.sleep(.25)
        else:
            raise RuntimeError(f"server not ready: {proc.poll()}")
        with (out / "configuration.json").open("x", encoding="utf-8") as file:
            emit(file, dict(model_sha256=checksum, server_sha256=pm.digest(opt.server),
                            startup_s=time.monotonic()-start, thinking=opt.think,
                            template=llm.request("/props").get("chat_template")))
        with (out / "decisions.jsonl").open("x", encoding="utf-8") as file:
            for i, row in enumerate(data(opt), 1):
                infer(llm, row, pm.encode)
                message = row["response"]["choices"][0]["message"]
                row["reasoning_chars"] = len(message.pop("reasoning_content", "") or "")
                emit(file, row)
                if i % 12 == 0:
                    print(i, row["group"], flush=True)
            assert i == (96 if opt.think else 144)
    finally:
        if proc.poll() is None:
            proc.terminate()
            proc.wait(timeout=30)


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    for arg in ("server", "model", "pm1", "probe", "cases", "output", "sha256"):
        p.add_argument("--" + arg, required=True)
    p.add_argument("--wsl", action="store_true")
    p.add_argument("--think", action="store_true")
    run(p.parse_args())
