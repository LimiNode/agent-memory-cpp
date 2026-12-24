"""Loopback-only llama.cpp pilot and inference. No provider credentials."""

import hashlib
import json
import socket
import subprocess
import time
import urllib.request
from contextlib import contextmanager
from pathlib import Path

import psutil

MODELS = {
    # These are file checksums, not a way to resolve mutable model names.
    "9465e63a22add5354d9bb4b99e90117043c7124007664907259bd16d043bb031": "q3-06-q8",
    "58cb5c05ecef48e82961f1a2be6544145ea26136f69dddda4bbbd092f0e4b993": "q25-15-q3",
    "041474553fcabfc2a2d67903f9d2c2e50bd92528e670da4f33b5d0ce6e59fd55": "q25-05-q5",
}
SCHEMA = {
    "type": "object",
    "properties": {
        "answer": {"type": "string"},
        "refs": {"type": "array", "items": {"type": "integer"}, "maxItems": 4},
    },
    "required": ["answer", "refs"],
    "additionalProperties": False,
}


def digest(path):
    with open(path, "rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def encode(request):
    return json.dumps(request, ensure_ascii=False, sort_keys=True).encode("utf-8")


class Local:
    def __init__(self, base, pid):
        self.base = base
        self.process = psutil.Process(pid)
        self.peak = 0

    def request(self, path, body=None):
        opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
        req = urllib.request.Request(self.base + path, data=body,
                                     headers={"Content-Type": "application/json"})
        with opener.open(req, timeout=1200) as resp:
            return json.load(resp)

    def complete(self, prompt, mode="C", schema=SCHEMA):
        request = {
            "messages": [{"role": "user", "content": prompt}],
            "temperature": 0.0, "seed": 2147, "max_tokens": 64,
            "cache_prompt": False, "stream": False,
            "chat_template_kwargs": {"enable_thinking": False},
        }
        if mode == "C":
            request["response_format"] = {"type": "json_object", "schema": schema}
        body = encode(request)
        start = time.perf_counter_ns()
        data = self.request("/v1/chat/completions", body)
        elapsed = (time.perf_counter_ns() - start) / 1e6
        self.peak = max(self.peak, self.process.memory_info().rss)
        choice = data["choices"][0]
        return dict(prompt=prompt, request_sha256=hashlib.sha256(body).hexdigest(),
                    output=choice["message"]["content"], finish=choice["finish_reason"],
                    cost=data["usage"], timings=data.get("timings"), ms=elapsed)


@contextmanager
def serve(server, model, slots=4):
    sha = digest(model)
    if sha not in MODELS:
        raise ValueError("unrecognized GGUF; pin its identity first")
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    command = [str(server), "--offline", "--no-webui", "--host", "127.0.0.1",
               "--port", str(port), "--model", str(model), "-t", "8", "-tb", "12",
               "-np", str(slots), "-c", str(2048 * slots), "--jinja",
               "--chat-template-kwargs", '{"enable_thinking":false}',
               "--reasoning-budget", "0", "--cache-ram", "0", "--log-disable"]
    start = time.perf_counter()
    proc = subprocess.Popen(command, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    try:
        llm = Local(f"http://127.0.0.1:{port}", proc.pid)
        while time.perf_counter() - start < 600 and proc.poll() is None:
            try:
                if llm.request("/health").get("status") == "ok":
                    break
            except OSError:
                time.sleep(0.1)
        else:
            raise RuntimeError(f"server not ready: {proc.poll()}")
        llm.info = dict(model=MODELS[sha], model_sha256=sha, server_sha256=digest(server),
                        slots=slots, startup_s=time.perf_counter() - start)
        yield llm
    finally:
        if proc.poll() is None:
            proc.terminate()
            proc.wait(timeout=15)


if __name__ == "__main__":
    import sys

    with serve(Path(sys.argv[1]), Path(sys.argv[2])) as llm:
        print(llm.info)
        print(llm.complete("Ответь одним словом в answer, в refs дай номер источника.\n"
                           "[1] У Феди синий мяч. Какого цвета мяч Феди?"))
