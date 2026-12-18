#!/usr/bin/env python3
"""Small, untimed controls for the opt-in CMake tree."""
from pathlib import Path
import sys
import tempfile

from analyze_current_full import summary, success
from run_current_full import WIDTHS, execute, require


def rejected(function, *args):
    try:
        function(*args)
    except RuntimeError:
        return
    raise RuntimeError("negative control passed")


def main():
    directory, scratch = map(Path, sys.argv[1:])
    stats = summary([100, 1, 2, 3])
    require(stats["p95"] == 3 and stats["median"] == 2.5, "percentile convention")
    rejected(summary, [])
    rejected(summary, [1, float("nan")])
    sample = dict(status="Partial", generation=18433, messages=32, continuation=1, attempts=1, pages=64,
                  seen=2048, page_ns=[123] * 64, cache_bytes=123, hits=63, max_next_rows=2,
                  walk_rows=36992, walk_decoded=18432, walk_batch_verified=18432)
    success(sample, 2048, 8, 4, True)
    for field in ("hits", "walk_rows", "walk_batch_verified", "walk_decoded", "attempts", "seen"):
        rejected(success, {**sample, field: 0}, 2048, 8, 4, True)
    with tempfile.TemporaryDirectory(dir=scratch) as root:
        for width in WIDTHS[1:]:
            db = Path(root) / f"state-{width}.mdbx"
            cmd = [directory / "current-state-controls", db, width]
            result, = execute(cmd)["data"]
            require(result["lanes"] == width and result["ambiguous"] == 2 and
                    result["restored_revision"] == 1 and result["pinned"] and result["correction_fallback"],
                    result)
            execute(cmd, expected=1)  # Existing fixture must not be overwritten.
            print(result, flush=True)


if __name__ == "__main__":
    main()
