# Attribution experiment (offline; no library API)

Research-only companion to the [note](../../guides/experiments/2026-12-22-attribution.md).
Base 1682c0be, PM1 296e4d8a, containers b28ce3a9, libmdbx a032e40c.
Use synthetic examples only. Do not use any existing database. Nothing in
this directory is part of the production build.

## Replay

For the **23 December R1 review package**, run `python3 -B verify.py` from
the unpacked root. This checks the inventory and replays saved evidence;
it does not rebuild C++, infer with a model or change the project. See the
package instructions for the separate build and installed-package checks.

In the **original 22 December attribution archive** run `python3 -B replay.py --native`
from its root on Linux. It needs Python 3.11+, CMake 3.20+, a C/C++17 GCC
toolchain and make. No network, Git, GGUF, external data or production
database is required. Omit --native for the Python-only checks. The manifest
covers every archived file except itself. Write new reports outside the
archive. Raw input and output are in raw/. The archive contains only a subset
of the original trees; apply attribution.patch separately to a clean base.

From an Agent Memory checkout with this lab, run from tools/attribution-lab:

```bash
python3 -B matrix.py
python3 -B controls.py
python3 -B review_cases.py
python3 -B bench.py
python3 -B fanout.py
python3 -B affected.py
build=$(mktemp -d)
cmake -S . -B "$build"
cmake --build "$build" -j 4
ctest --test-dir "$build" -V
g++ -std=c++17 -O2 -pthread -DMDBXC_SYNC_ENABLED=0 -I "$CONTAINERS/include" -I "$MDBX/include" reopen.cpp "$MDBX_ARCHIVE" -o "$build/reopen"
python3 -B restart.py "$build/reopen"
lab="$PWD"
(cd "$PM1" && python3 -B "$lab/pm1.py")
```

CONTAINERS points to the pinned source, MDBX to the v0.14.4 installed
provider and MDBX_ARCHIVE to that provider's static library. PM1 points
to tools/personal-memory-lab at the separate PM1 commit. The positive C++
probe imports test helpers; PM1 mutates its dictionary in-process only and
restores it in finally. Numeric clocks are local to each fixture, not wall
times. Before policy changes drop the audience-specific derived state, or
use the authoritative scan. Cursors here are private host objects.

## Optional model arm

For saved transcripts use `python3 -B pilot.py --replay /path/to/raw/q3.jsonl`
and `python3 -B pilot.py --unknown N --replay /path/to/raw/q3-n.jsonl`.
These commands rescore saved trials, not regeneration. To run new calls
use a fresh output and the PM1 local_model.py helper with psutil:

```bash
python -B pilot.py --pm1 "$PM1" --model "$GGUF" --server "$LLAMA_SERVER" --output "$OUT/q3.jsonl"
python -B pilot.py --pm1 "$PM1" --model "$GGUF" --server "$LLAMA_SERVER" --unknown N --output "$OUT/q3-n.jsonl"
```

Windows x64 CPU llama.cpp b13581, Qwen/Qwen3-0.6B-GGUF revision
23749fefcc72300e3a2ad315e1317431b06b590a, Qwen3-0.6B-Q8_0.gguf.
Exact executable and weight checksums are in the first transcript line.
Offline loopback, one slot, greedy, seed 2147, cap 64, constrained JSON.
No inferred result mutates any assertion. The original arms changed the
abstention symbol in both the prompt and the schema. See the [paired
controls](decision/README.md) to separate these variables. Neither arm
estimates quality on real personal data.
