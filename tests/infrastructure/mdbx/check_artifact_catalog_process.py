"""Verify exact Catalog reservation, restart and competing recovery in separate processes."""

from pathlib import Path
import subprocess
import sys
import tempfile
import time


def collect(child, expected, label):
    out, err = child.communicate(timeout=12)
    if child.returncode != expected:
        raise RuntimeError(f"{label}: expected exit {expected}, got {child.returncode}\n{out}{err}")
    return out


def await_marker(root, name, child):
    deadline = time.monotonic() + 10
    while not (root / name).is_file():
        if child.poll() is not None:
            out, err = child.communicate()
            raise RuntimeError(f"child exited before {name}: {child.returncode}\n{out}{err}")
        if time.monotonic() >= deadline:
            raise RuntimeError(f"missing phase marker {name}")
        time.sleep(0.005)


def check(exe, scenario, owner):
    with tempfile.TemporaryDirectory(prefix="am-catalog-process-") as directory:
        root = Path(directory)
        children = []

        def start(mode, process_owner=owner):
            child = subprocess.Popen(
                [exe, mode, scenario, process_owner, directory],
                text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            )
            children.append(child)
            return child

        def inventory():
            return collect(start("inventory"), 0, "inventory")

        def cas_inventory():
            return [(str(file.relative_to(root)), file.read_bytes())
                    for file in sorted((root / "cas").rglob("*")) if file.is_file()]

        try:
            # Opening the contender first ensures its constructor does not
            # run recovery after the winner has partially published.
            contender = start("contender")
            await_marker(root, "contender-ready", contender)
            winner = start("winner")
            await_marker(root, "writer-locked", winner)
            await_marker(root, "contention-observed", contender)
            (root / "commit-winner").touch()
            collect(winner, 91, "winner")

            before, cas_before = inventory(), cas_inventory()
            tables = sorted(line.split(" ", 1)[0] for line in before.splitlines())
            expected = (["artifacts", "bindings", "intents", "revisions"]
                        if scenario == "published" else ["intents"])
            if tables != expected or len(cas_before) != (scenario != "reserved"):
                raise RuntimeError(f"unexpected durable state before contender: {scenario}")
            (root / "run-contender").touch()
            collect(contender, 0, f"{scenario}/{owner} contender")
            if inventory() != before or cas_inventory() != cas_before:
                raise RuntimeError("refused contender changed Catalog metadata or CAS")

            if scenario == "recovery":
                first, second = start("recovery", "one"), start("recovery", "two")
                await_marker(root, "recovery-ready-one", first)
                await_marker(root, "recovery-ready-two", second)
                (root / "recover-two").touch()
                collect(second, 0, "first recovery to commit")
                finalized = inventory()
                (root / "recover-one").touch()
                collect(first, 0, "stale recovery snapshot")
                if inventory() != finalized or cas_inventory() != cas_before:
                    raise RuntimeError("stale recovery worker changed the finalized publication")

            collect(start("replay"), 0, "original after reopen")
            final = inventory()
            if sorted(line.split(" ", 1)[0] for line in final.splitlines()) != [
                "artifacts", "bindings", "receipts", "revisions",
            ]:
                raise RuntimeError("the exact original proposal did not close its intent")
            final_cas = cas_inventory()
            collect(start("replay"), 0, "finalized replay")
            if inventory() != final or cas_inventory() != final_cas:
                raise RuntimeError("finalized replay changed the stored publication")
        finally:
            for child in children:
                if child.poll() is None:
                    child.kill()
                child.communicate(timeout=5)


if __name__ == "__main__":
    for first_owner in ("a", "b"):
        for stage in ("reserved", "published", "recovery"):
            check(sys.argv[1], stage, first_owner)
