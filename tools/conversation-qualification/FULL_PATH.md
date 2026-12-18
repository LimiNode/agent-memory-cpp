# Current: reproduce the full read comparison

Research only, Linux C++17. Use **new private directories and synthetic
inputs**. Fixtures and controls write databases, damage or remove selected
fixture rows, stop processes abruptly and create private copies. Never point
the probes at user storage, live backups or an existing deployment. No root
access, cache drop or installation is required.

## Inputs

Use this directory from the research patch over #847
(`aed19ff6d7e0851e81eef1c6fcee7a949c9249f5`). Set `Q` to its absolute
path. Set `S` to an unmodified Agent Memory #831 checkout at
`906923e8870083828b3739e4f6640633530f7d3e` with its exact flat submodules
(libmdbx `a032e40c`, containers `b28ce3a9`). The standalone project also
requires the sibling bench and regression sources. Work in a new directory
outside both trees. Use CMake, GCC, Python 3 and a writable local filesystem.

```bash
set -eu
build_probe() {
  cmake -S "$Q" -B "$1" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_STANDARD=17 -DCMAKE_CXX_EXTENSIONS=OFF \
    -DAGENT_MEMORY_QUALIFICATION_SOURCE_DIR="$S" \
    -DAGENT_MEMORY_QUALIFICATION_LIBMDBX_DIR="$S/external/libmdbx" \
    -DAGENT_MEMORY_MDBX_CONTAINERS_SOURCE_DIR="$S/external/mdbx-containers" \
    -DAGENT_MEMORY_MDBX_DEPS_MODE=BUNDLED -DAGENT_MEMORY_ENABLE_ZSTD=OFF \
    -DAGENT_MEMORY_QUALIFICATION_READ_METRICS=ON \
    -DAGENT_MEMORY_QUALIFICATION_CURRENT_CACHE=ON \
    -DAGENT_MEMORY_QUALIFICATION_CURRENT_PHASES=ON \
    -DAGENT_MEMORY_QUALIFICATION_CURRENT_LANES=ON \
    -DAGENT_MEMORY_QUALIFICATION_AMCE_LANES="$2"
  cmake --build "$1" --parallel 4 --target current-control current-experiment \
    current-state-controls current-large conversation-current-screen \
    conversation-current-interval conversation-current-phase-probe parallel-audit
  ctest --test-dir "$1" --output-on-failure
}
build_probe auth OFF
build_probe amce ON
```

The opt-in build generates a hash-pinned, private copy of the exact
reader in the build tree. No production object, option default, package
export or schema is replaced. `current-control` links the unmodified
library. `current-experiment` links the private reader before that same
static archive. The owner thread alone uses MDBX. Validation uses two
ordered cursors and one bounded batch; lane count **includes** the caller.
All workers join before leaving the transaction, even on failure. Only
single-stream, uncorrected, present-frontier, sufficiently provisioned
requests are eligible. A historical pin, corrected stream or small budget
takes the serial path. See `current_batch.ipp` for the exact guard.
The auth variant batches 1,024 borrowed frames. AMCE also decodes up to
512 small frames (at most 1,024 bytes each and 64 objects or the lower
profile limit). Larger frames or a small-profile exhaustion still go
through the ordered original codec. This is a bounded laboratory shape,
not a new public reader. Do not infer the AMCE effect alone: batch size,
extra charging and code layout also differ.

## Full paths

For each arm keep the **same control**, screen, interval and large builder
binaries. Only the experiment binary differs. Use completed, closed
fixtures. All logs are created exclusively, not overwritten. The commands
below include both scales; omit both large seed/verification/measurement
steps and the two large copy names for a normal-only run. The large seed
can take tens of minutes (one synchronous admission per entry).

```bash
mkdir -p a/bin b/bin
for dir in a b; do
  cp -n auth/bin/current-control auth/bin/current-large \
    auth/bin/conversation-current-screen auth/bin/conversation-current-interval "$dir/bin/"
done
cp -n auth/bin/current-experiment a/bin/
cp -n amce/bin/current-experiment b/bin/
(
  cd a
  python3 -B "$Q/run_current_full.py" bin seed
  python3 -B "$Q/run_current_full.py" bin seed --large
)
cp -n a/edit82048.mdbx a/plain32768.mdbx a/plain65536.mdbx a/plain131072.mdbx b/
for dir in a b; do
  (
    cd "$dir"
    python3 -B "$Q/run_current_full.py" bin controls
    for op in limits verify; do
      python3 -B "$Q/run_current_full.py" bin "$op"
      python3 -B "$Q/run_current_full.py" bin "$op" --large
    done
    python3 -B "$Q/analyze_current_full.py" controls.jsonl limits.jsonl \
      verify.jsonl limits-large.jsonl verify-large.jsonl
  )
done
python3 -B "$Q/pair_current_full.py" a b
python3 -B "$Q/pair_current_full.py" a b --large
for dir in a b; do
  (
    cd "$dir"
    python3 -B "$Q/run_current_full.py" bin races
    python3 -B "$Q/analyze_current_full.py" time.jsonl time-large.jsonl races.jsonl
  )
done
(
  cd a
  python3 -B "$Q/run_current_full.py" bin maintain
  python3 -B "$Q/analyze_current_full.py" maintain.jsonl
)
```

The paired runner checks preflight hashes, alternates sides and rotates
fixtures/lanes. Standalone `time` and `time --large` use the same walks
without the paired schedule. `0` means unmodified control **except** for
the explicit large scale, where it means serial fold with the two
qualification-only validator ceilings. See the [experiment log](../../guides/experiments/2026-11-24-conversation-durable-current-plan.md)
for budget definitions, integrity limits, results, open issues and
reproduction scope.

## Previous journal-only experiment

Run separately in another new working directory. Here `B` is the absolute
path to `auth/bin` above. The probe scans generation and revision rows,
checks the journal and builds a compact first-page answer. It is not the
full Current path. Recompute the comparison from raw measurements instead
of comparing the p95 of individual stages. The three historical timing
programs may take substantially longer than the small controls.

```bash
ln -s "$B/conversation-current-screen" screen
ln -s "$B/conversation-current-interval" interval
ln -s "$B/conversation-current-phase-probe" phases
ln -s "$B/parallel-audit" parallel-audit
python3 -B "$Q/measure_current.py" --build --trials 30
python3 -B "$Q/run_interval.py" --trials 30 --history 10
python3 -B "$Q/parallel.py"
python3 -B "$Q/confirm.py"
python3 -B "$Q/analyze_parallel.py"
python3 -B "$Q/analyze_confirmation.py"
```
