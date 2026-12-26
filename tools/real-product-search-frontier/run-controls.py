"""Replay deterministic controls with a separate MDBX writer process."""

import argparse
import subprocess
import time
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("new_fixture_directory", type=Path)
    args = parser.parse_args()
    exe = str(args.executable.resolve(strict=True))
    root = args.new_fixture_directory.resolve()
    root.mkdir()
    subprocess.run([exe, str(root / "local")], check=True, timeout=60)
    external = root / "external"
    with subprocess.Popen([exe, "--reader", str(external)], stdin=subprocess.PIPE, text=True) as reader:
        try:
            deadline = time.monotonic() + 30
            while not (external / "private-hit-ready").is_file():
                if reader.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError("reader never reached private hydration")
                time.sleep(0.02)
            # The reader is active and waiting for input; only this child can
            # publish the new resource and then acknowledge the durable write.
            subprocess.run([exe, "--writer", str(external)], check=True, timeout=30)
            reader.communicate("validate\n", timeout=30)
            if reader.returncode:
                raise subprocess.CalledProcessError(reader.returncode, reader.args)
        finally:
            if reader.poll() is None:
                reader.kill()


if __name__ == "__main__":
    main()
