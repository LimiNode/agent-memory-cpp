"""Characterize two independent catalog processes at the pending-intent boundary."""

from pathlib import Path
import subprocess
import sys
import tempfile
import time


def wait_for(path):
    deadline = time.monotonic() + 8
    while not path.is_file():
        if time.monotonic() >= deadline:
            raise RuntimeError(f"missing process marker {path.name}")
        time.sleep(0.005)


def collect(child, expected, label):
    out, err = child.communicate(timeout=10)
    if child.returncode != expected:
        raise RuntimeError(f"{label}: expected {expected}, got {child.returncode}\n{out}{err}")
    print(out, end="")


def pending_digest(exe, scenario, temp):
    return subprocess.check_output([exe, "pending", scenario, temp], text=True, timeout=10).strip()


exe = sys.argv[1]
for scenario in ("same", "different", "different-pending"):
    with tempfile.TemporaryDirectory(prefix="am-catalog-receipt-") as temp:
        root = Path(temp)
        children = []
        try:
            for mode in ("winner", "loser"):
                child = subprocess.Popen([exe, mode, scenario, temp], text=True,
                                         stdout=subprocess.PIPE, stderr=subprocess.PIPE)
                children.append(child)
                wait_for(root / f"{mode}-before-intent")
            collect(children[0], 91, f"{scenario}/winner")
            original_intent = pending_digest(exe, scenario, temp)
            if not original_intent.startswith("sha256:"):
                raise RuntimeError(f"{scenario}: missing first committed intent")
            (root / "winner-terminated").touch()
            collect(children[1], 92 if scenario == "different" else 0, f"{scenario}/contender")
            after = pending_digest(exe, scenario, temp)
            if scenario != "different" and after != "absent":
                raise RuntimeError("proposal did not close the intent")
            if scenario == "different" and (after == original_intent or not after.startswith("sha256:")):
                raise RuntimeError("differing stale writer did not replace the first pending intent")
            with subprocess.Popen([exe, "verify", scenario, temp], text=True,
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE) as verifier:
                children.append(verifier)
                collect(verifier, 0, f"{scenario}/reopen")
            if scenario == "different-pending":
                print("different-pending: stale contender displaced the first durable reservation")
            else:
                print(f"{scenario}: recovered first exact catalog binding")
        finally:
            for child in children:
                if child.poll() is None:
                    child.kill()
                child.wait(timeout=5)
