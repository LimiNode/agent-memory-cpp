# Compact continuity and held-out Search lab

[Premeasurement plan](PROTOCOL.md) · [Results and limitations](../../../../guides/experiments/2026-12-20-search-serving.md) · [Prerequisites](../README.md).

Private experiments, **not** library targets, public DTOs, installation
formats, release gates or policy defaults. No live database as input.
A fresh checkout alone is not the research data. The independent
receipt replay below does not need the corpora. Regenerating measurements
requires the frozen #818/#829 material, the #852 parent fixtures and
separate public inputs. Do not equate replaying captured ranks with a
fresh fit, new independent topics or reproduced timings.

## Build and environment

Use the [parent lab's](../README.md#builds-and-smoke-tests) exact toolchains,
paths, explicit tree heads and `$opts`. Keep the library and submodule
pins unchanged. This screen was stacked on #852 `644aacf47cbe57534c0eda7c4355a4cb3c62456d`.
Set `$Hamming` to #854 `aa8c885a3d9e36953c810c42708a72555bffef87`.
That is the measured implementation. The later #854 `315c39f2` only
reorders a CMake registration line to avoid a textual conflict with the
corrective ADC policy; it does not change the measured kernel source.
`HAMMING_TREE` adds a **private** copy of the #854 implementation using
the same #817 ADC header as the rest of the screen. The control builds
leave the option unset. Always use separate clean build directories.
This comparison requires AVX2 and F16C; it is not the scalar backend test.

Run from a new scratch directory on the data volume. Give all short-lived
files the same root. Check each return code and keep failed trials apart.
`../compact21` denotes the **previous** lab with its frozen input files,
including `de.json`, `sci.json`, `nf.json` (the resolved, unchanged
`bound/` configs), `layers/`, `de.int8`, `all-*/gnu.npz`,
`topic-ids.json`, `thermo2-*.json`, `federate1`, `federate-ms`,
`part-gnu` and `part-ms`. The binaries must use the matching 0.14.4
libmdbx packages and `mdbx_stat.exe`. No machine-wide setting changes.

```powershell
$N = "$C/next"
$Work = (Get-Location).Path
$env:PYTHONPATH = "$Src;$Bench;$C;$N"
$env:TEMP = $Work
$env:TMP = $Work
$env:TMPDIR = $Work
$env:OPENBLAS_NUM_THREADS = "1"
$env:OMP_NUM_THREADS = "1"
$env:HF_HUB_OFFLINE = "1"
foreach ($prefix in "n", "old") {
    $extra = if ($prefix -eq "n") { @("-DHAMMING_TREE=$Hamming") } else { @() }
    cmake -S $Src -B "$prefix-gnu" -G Ninja -DCMAKE_CXX_COMPILER=g++ -DCMAKE_BUILD_TYPE=Release "-DMDBX_DIR=$GProvider" @opts @extra
    cmake -S $Src -B "$prefix-ms" -G "Visual Studio 17 2022" -A x64 "-DMDBX_DIR=$MProvider" @opts @extra
    foreach ($arch in "gnu", "ms") {
        $build = "$prefix-$arch"
        if ($prefix -eq "old") {
            cmake --build $build --config Release -j 4 --target serve
        } else {
            cmake --build $build --config Release -j 4
            ctest --test-dir $build -C Release --output-on-failure --no-tests=error
        }
    }
}
```

## Frozen holdouts and quality

Use Python 3.11, NumPy, PyArrow, Faiss CPU, threadpoolctl, transformers,
PyTorch CPU and the E5 snapshot in the parent instructions. Download
the **four data files only** in [fresh.py](fresh.py) from the pinned HF
revisions to `input/`, using the map keys as filenames. The script
checks all six hashes (including both older topic lists) **before**
encoding. `$Dev` and `$TestB` are the original MIRACL DE dev and
test-b TSVs. Keep the saved arrays byte-for-byte; changing the encoder,
batching or platform may not regenerate their digests.

```powershell
python -B "$N/fresh.py" --model $E5 --data input --out . --dev $Dev --previous $TestB
foreach ($d in "german","fiqa") {
    python -B "$N/bind_fresh.py" $d ../compact21 . n-gnu/encode.exe
    ./n-gnu/holdout.exe "$d.json" "$d-gnu.txt" "$d-gnu.ranks"
    ./n-ms/Release/holdout.exe "$d.json" "$d-ms.txt" "$d-ms.ranks"
    python -B "$N/metrics.py" $d . "$d-quality.json"
    python -B "$N/boundary.py" $d . "$d-miss.json"
}
python -B "$N/empty.py" . n-gnu/holdout.exe n-ms/Release/holdout.exe nonempty
./n-gnu/holdout.exe ../compact21/de.json dev-gnu.txt dev-gnu.ranks
```

`holdout` emits source-row IDs, not corpus strings. The two flags
preceding each ordered ten are boundary ties of the filter and the
final score. The companion little-endian u32 trace is query × (L1,
ADC) × 2048. Widths are nested prefixes. `boundary.py` independently
orders the entire corpus for every L1-2048→INT8 order failure.
The extra check excluding blank texts is post hoc; it keeps every
original test topic and judgment, including unavailable positives.
It does not replace the full FiQA result.

## Continuity and fit controls

`$Repo` is a local repository containing the original v4 runner commit
`348efbd24e088e2e59728df622750f89fad7c8eb`. `$Legacy = "$Art/legacy"`
is the artifact tree, not the current source checkout. Keep #829 ahead
of other versions of the benchmark scripts. Use the same Faiss CPU
version (1.15.0 here; see fit receipts). Allow hours, particularly for
the full-dimensional LSQ fits. Do not mix training with serving times.

```powershell
python -B "$N/history.py" ../compact21 $Legacy dev-gnu.ranks continuity.json --witness history.npz
python -B "$N/witness.py" ../compact21 exposed-truth.json
python -B "$N/assignment.py" ../compact21 $Legacy assignment
python -B "$N/seed_v4.py" $Repo ../compact21 $Legacy seed-v4.json
python -B "$N/rslm_replay.py" ../compact21 $Legacy rslm-replay.json
python -B "$N/bridge.py" . $Legacy bridge
python -B "$N/exposed.py" ../compact21 n-gnu exposed
foreach ($fit in "fixed","joint") {
    python -B "$N/fit_target.py" $fit --books ../compact21/layers --input fiqa --out $fit
    python -B "$N/refit_v4.py" ../compact21/layers . $fit
}
foreach ($fit in "transport","fixed","base","joint","recenter") {
    foreach ($codec in "simple","lsq32","plsq4","plsq6") {
        python -B "$N/target_eval.py" . n-gnu/encode.exe $fit $codec
    }
}
python -B "$N/target_eval.py" . n-gnu/encode.exe fixed rotation
```

Additional post hoc controls on the original DE training vectors, not
reconstructed documents. Run after the preceding fits. These reuse the
same query/label split and the **same frozen** FiQA document row IDs.

```powershell
$Train = "$Art/legacy-tmp/native-ann-confirmation-v1/de-1m/e5/train-vectors.f32"
New-Item -ItemType Directory -Path source-fit
foreach ($codec in "pq","lsq32","plsq4","plsq6") {
    python -B "$N/source_fit.py" $Train ../compact21/layers $codec source-fit
}
foreach ($codec in "lsq32","plsq4","plsq6") {
    python -B "$N/source_drift.py" ../compact21 $Legacy source-fit $codec
}
python -B "$N/matched_cuts.py" . $Train n-gnu/encode.exe n-gnu/holdout.exe n-ms/Release/holdout.exe cuts
```

- `source_fit` checks the original training SHA, fits the source THQ
  centers with the archived cuts, reconstructs the residual training
  matrix and trains each residual book separately. Compare the raw
  float words and SHA, not just approximate scalar error. Preserve
  divergent fits in the local work area; do not overwrite the originals.
- The post hoc `plsq6_blas_control.py` checks the single diverged
  sixth split with eight Faiss threads and 1 vs 36 BLAS threads.
  Copy the script byte-for-byte into the new D: scratch directory
  before running it: outputs are intentionally local to the script,
  never the source checkout. Give `--train`, `--thresholds`, `--base`,
  `--historical`, `--reproduced` their frozen input paths; invoke
  separate processes with `--blas 1` and `--blas 36`. Do not run
  it concurrently with serving measurements. It is not a replay of
  all eight split allocations in the original wrapper.
- `source_drift` verifies the actual wordwise difference, then evaluates
  the old codes against the new book **for diagnosis only**, not as a
  supported cross-model decode. Separately reassign with that book at
  the original effort and effective seed. Check both against the saved
  152 query outputs on exactly the original pool. A matching Top-10
  does not imply matching code or model identity.
- `matched_cuts` verifies the 100k DE prefix for the original cuts.
  Then vary that sample (first 25k DE documents, separate DE train
  vectors, FiQA sample). Fit centers and PQ on the same separate DE
  train vectors for both DE alternatives. Reuse the earlier joint
  fit for FiQA. Rebuild the packed representation offline. Contrast
  the original selection IDs (reconstruction oracle) and native
  reselection (both compilers; persist one matching pair of output
  files). No adjusted result replaces the frozen-primary outcome.

- `history`: conditional old/new 128, post-ADC full eligible population
  and exhaustive controls. Score the actual saved codes before changing
  any assignment. Do not compare conditional agreement to FP32 recall.
- `assignment` and `seed_v4`: use the sorted unique 18,362 old documents.
  Check v4 source bytes, not just its JSON seed. `bridge` instead encodes
  the *joint* ordered union once, then holds assignments constant when
  changing pools. Union shape itself may affect stochastic assignment.
- `exposed`: original small corpora; deterministic half-document fit,
  old DE residual books. Keep original IDs first, then rebuild ADC.
- FiQA: frozen DE (`transport`), centers only (`recenter`), new base
  with old residual book (`base`), old base with new book (`fixed`),
  both new (`joint`). The 25,000 training rows are identical in all
  target fits. This is transductive: report overlap with teacher rows
  in and out of the fit separately. Reuse fixed selection IDs at 128
  and 2048 to isolate final quality. `*.cos` uses reconstructed norms,
  `*.dot` does not, `*.packed` uses available sidecars. Do not call
  the NumPy reconstruction a native kernel. `rotation` is a separate
  controlled fit, not a byte-parity assertion. RSLM1 has no independent
  residual dictionary. The effective-seed LSQ32 refit is a post-replay
  control alongside (not instead of) the nominal-seed run.

## Routing, resident controls and federation

```powershell
python -B "$N/restore_fine.py" ../compact21 reps
python -B "$N/scales.py" .
python -B "$N/column.py" . lists
python -B "$N/replicas.py" ../compact21 replica3.json
python -B "$N/geometry.py" ../compact21 geometry
@'
import subprocess
from pathlib import Path
from banks import QUALITY, SUBSET, LISTS, fname
out = Path("r4")
out.mkdir()
for arch, exe, runs in (("gnu", "n-gnu/narrow.exe", QUALITY),
                         ("ms", "n-ms/Release/narrow.exe", SUBSET)):
    for mode, width in runs + LISTS:
        subprocess.run([exe, "german.json", "reps", mode, str(width), "256",
                        fname(out, arch, mode, width)], check=True)
    dest=Path("scale-reference")
    dest.mkdir(exist_ok=True)
    subprocess.run([exe,"german.json","reps","native","32","256",
                    fname(dest,arch,"native",32)],check=True)
'@ | python -B -
python -B "$N/banks.py" quality .
python -B "$N/banks.py" run .
python -B "$N/banks.py" times .
```

Use the 256-topic runs for **quality**, not latency. The separate
64-topic resident runs use forward/reverse order and two compilers.
For R4, FF is a *count* of available fine exemplars per posting list.
Depth A is the coarse shortlist. Neither is a bit width. `native`
materializes each occurrence; `serial` deduplicates and preserves the
reduction order; `q8`/ `q4` use a shared bank; `reuse` reads the
document INT8 column directly. Distinguish shared document scores from
physically resident router data. R4 and plain IVF use 5,000 **unique**
finalists, a hard cap, not the historical complete-last-posting rule.
`lists` walks physically IVF-ordered THQ4 with fixed visit limits,
then L1-2048 and the same INT8 final. The all-lists control must agree
with the unindexed scan.

The supplemental `order` and `order4` controls first take all three
coarse prefixes, mark the union of their fine representatives in a
bitmap, then score each exactly once in ascending document/address
order. Use the same heap comparator and merge routine as for the other
banks. Compare sorted pool SHA-256, ordered top ten, evaluation, posting
and probe counts, and allocated score/bitmap payloads against on-demand
`memo` / `memo4`. Include the extra passes and heap work in total time.
Do not treat the shared INT8 column as free in a profile without one.

Additional step controls: `scales.py` rejects any mismatch between all
384 centered bytes of **every** archived representative and the current
document column. For a matching column only, export a four-byte routing
multiplier per document, zero for non-representatives. It is not the
inverse norm stored with a document. `step8` retains this multiplier
but reduces eight-coordinate partial sums first. `step` transposes the
selected documents eight at a time and preserves coordinate order and
the placement of both multiplications. Require the exact native pool
SHA and result IDs in `scale-reference`. `narrow --check-step` checks
independently generated rows, all partial widths and untouched lanes.
These experiments do not establish that other encoders, versions or
profiles can share the same column.

The federation control duplicates one of three independent physical
source results at a time; it does not pretend a fourth live database
was queried. Preserve original logical group, generation, space and
document identity. Reverse fan-out order, reconstruct both full common
rankings from the union and compare with native workspace IDs. The
64-row cap after raw votes is a separate negative control. Calibrate on
every fifth topic (65), evaluate only the other 258. A best-document
vote is not the same operation as one vote per logical replica group.

The post hoc geometry control uses NumPy 2 (bitwise count). Only the
already exposed DE, SciFact and NFCorpus topics participate. Fit the
three/four/five-level marginal quantiles on the same first 100k DE
documents as the earlier lab. Verify the three- and four-level
128-prefix IDs, then score all four widths with one INT8 reference.
Only transient unary bits in memory, no new storage layout or timings.

### Baseline ISA dispatch (separate, untimed)

With the same QEMU and Alpine inputs as below, build the exact #854
kernel and test from its tree (`K`), not the AVX2-only resident screen.
Use Linux GNU on the output volume, e.g. WSL:

```sh
g++ -std=c++17 -O3 -march=x86-64 -ffp-contract=off -fno-fast-math \
  -static -I "$K/src" "$K/tests/index/thq4_ordinal_hamming_test.cpp" \
  "$K/src/agent_memory/index/BinarySignature.cpp" \
  "$K/src/agent_memory/index/Thq4IntervalAdcInternal.cpp" \
  "$K/src/agent_memory/index/Thq4OrdinalHammingInternal.cpp" \
  "$K/src/agent_memory/domain/Sha256.cpp" -o guest/test854
```

Then `python -B "$N/dispatch_guest.py" . dispatch`. Three diskless TCG
boots, one unchanged binary. Check the actual guest flags and the
backend chosen by the test. This verifies fallbacks under emulation,
not latency or execution on physical vintage CPUs. No guest files are
installed. This is separate from the WHPX memory screen.

### Whole guest (separate raw-column pressure test)

The optional guest is **not** an MDBX timing. Use the same frozen files
on one private volume, a WHPX-capable Windows x64 host, and no paging
file **inside the guest**. The host need not disable its own cache or
swap. Use verified local packages, not binaries from an audit archive.
The tested QEMU Windows distribution is
[qemu-w64-setup-20261218.exe](https://qemu.weilnetz.de/w64/qemu-w64-setup-20261218.exe)
(SHA-512 `ce9e978ccf715a9cb987c7097ce7e99eb60567af771672eb215895943e89e3e0fa86dafa21394cd4dcfcb9b3f796515c43daa3dd1bef8983917bcc0466a6d2c8`).
Extract the x86-64 system executable, companion DLLs and BIOS/share
tree under `qemu/`. From the
[Alpine virt 3.22.8 image](https://dl-cdn.alpinelinux.org/alpine/v3.22/releases/x86_64/alpine-virt-3.22.8-x86_64.iso)
(SHA-256 `93ccf2243ee4fc19c78063774f92ff3d328390bae76bda5bfeaf42db46ce5059`) extract only
`boot/vmlinuz-virt` and `boot/initramfs-virt` to `guest/boot/`.
`whole.py` checks the executable, kernel, initramfs and every attached
column. No device passthrough, persistent guest installation or network.

Build the static guest with Linux g++ in this same scratch directory
(e.g. via WSL). Set POSIX absolute paths for `SRC` (screen), `CORE`
(checkout's `src`), `ADC` (#817 root), `BENCH` (#829 benchmark sources)
and `JSON` (single include directory). The GNU host build above must
have populated `n-gnu/private` first.

```bash
export TMPDIR="$PWD"
g++ -std=c++17 -O3 -mavx2 -mf16c -ffp-contract=off -fno-fast-math \
  -ffunction-sections -fdata-sections -static -Wl,--gc-sections \
  -DAGENT_MEMORY_NATIVE_FULL_CORPUS_HAS_AVX2=1 -DAGENT_MEMORY_SCREEN_CENTERED=1 \
  -DAGENT_MEMORY_SCREEN_STRICT=1 -DAGENT_MEMORY_SCREEN_BORROWED=1 \
  -I "$SRC" -I "$SRC/compact" -In-gnu/private -I "$CORE" -I "$BENCH" -I "$JSON" \
  "$SRC/compact/next/guest.cpp" "$SRC/compact/final.cpp" "$SRC/routed.cpp" "$SRC/kernels.cpp" \
  "$CORE/agent_memory/index/VectorSimilarityComputer.cpp" "$CORE/agent_memory/index/BinarySignature.cpp" \
  n-gnu/private/agent_memory/index/Thq4OrdinalHammingInternal.cpp \
  "$ADC/src/agent_memory/index/Thq4IntervalAdcInternal.cpp" "$CORE/agent_memory/domain/Sha256.cpp" \
  -o guest/probe12
```

```powershell
./n-gnu/narrow.exe german.json reps q4 32 2 guest/gnu-q432.json guest/q432.bin
./n-gnu/narrow.exe german.json reps step 32 2 guest/gnu-step32.json guest/step32.bin
./n-gnu/narrow.exe german.json reps ivf 0 2 guest/gnu-ivf0.json guest/ivf0.bin
python -B "$N/column.py" . adc
foreach ($policy in "writeback","none") {
    $count = if ($policy -eq "none") { 8 } else { 32 }
    foreach ($case in "int8","l512","l1024","l2048","ivf","a8192","a16384","s8192","s16384","i196","i393") {
        python -B "$N/whole.py" . $case $policy $count --disk $Disk
    }
}
python -B "$N/column.py" . fp
python -B "$N/whole.py" . fp writeback 32 --disk $Disk
python -B "$N/whole.py" . fp none 8 --disk $Disk
foreach ($case in "l512","l2048","a8192","i393") {
    python -B "$N/whole.py" . $case none 8 --disk $Disk --pages
}
python -B "$N/vm_audit.py" . vm.json
```

Each boot uses one vCPU, 368 MiB for **the entire machine** including
kernel and file cache, no swap, and only read-only virtio files. An
unrounded final partial page is supplied by the initramfs; the guest
maps full pages only. The thin initramfs keeps busybox, loader and
required device support. A larger pilot initramfs ran out of memory;
it is not a successful observation. `writeback` follows a full host
digest pass, i.e. *host-cache-eligible*. `none` requests unbuffered
host disk I/O. Use the actual whole-drive counters to corroborate
traffic, never equate guest sectors with physical reads. Firmware,
concurrent host reads, seeks and readahead are not controlled. The
recorded instance was `1 D:`; match it to your device. Compare the
first query apart from the remaining 31 or 7. A small screen is not a
p99 claim. Verify every guest ranking against its resident counterpart.
The `a` pair uses the shared Q4 bank. The `s` pair uses the exact-order
shared-document `step` control: advise sequential reads for the sorted
representatives, then random access for the sorted INT8 rerank. Include
the hint changes in query time. Use the same RAM cap regardless of bank.

The supplemental `--pages` screen reacts to the sector splitting seen
in a pilot. Keep the route and sorted candidate digest fixed and read
each needed final-column page once via aligned O_DIRECT pread, retaining
only one page and one split-row buffer, instead of mapped random reads.
This changes *both* request size and guest cache reuse; it is not an
estimate of seek cost alone. A two-topic pilot additionally checks all
1,024 possible row alignments and the last 16 documents after timing.
These pilots use separate folders and are never included in the 8/32
series. The reference set digests come from the resident runs.
An additional **post hoc** screen in `lowram.py` freezes just
direct INT8, Hamming-2048 and IVF393216, eight of those same topics,
both cache policies and a whole-guest limit of 120 MiB. It requires
measured MemTotal **below the 96 MB THQ column**, checks the exact
resident pools and top tens and stays separate from the primary
28 cells. Use new verified ADC, list-order and IVF copies after the
large FP32 copy is no longer needed; regeneration can change host
allocation extents. Run `lowram.py run <absolute-run-root>`, then
`lowram.py audit <absolute-run-root> --out lowram.json`. This is a
sensitivity check, not an independent panel or a controlled physical
placement comparison across RAM caps.
The preceding 128 MiB qualification attempt is preserved verbatim in
`lowram128.py`, its six raw cases and protocol. MemTotal was just
larger than the 96,000,000-byte column; the strict audit failed with
`THQ still fits: do not claim the intended pressure`. It is a
negative control for achieving the intended memory condition, not a
failed search algorithm. Do not mix its timings into the qualified
120 MiB series or weaken the condition to turn it into a pass.
If validating a checkpoint before generating the large FP32 copy,
`vm_audit.py <run-root> vm-partial.json --partial` lists the missing
cells but fully checks every present receipt against the canonical
workload. Do not include an incomplete matrix as a full replay.
The primary report also publishes the same eight query IDs for each
policy (including first-use separately). Do not divide whole-boot
counts across cache policies with different query counts.

## Physical Auto diagnostic

Use a fresh folder per compiler. The controls pass only if the
holdout, separate range oracle, native MDBX results and inline/kernel
orders agree. The inline control is process ABBA with reversed width
order in the second half; the two compilers reverse the main workload
and panel order. Only the optional packed-ordinal kernel is changed.
Do not start concurrent heavy runs or combine these times with the VM.

```powershell
./n-gnu/thermometer.exe ../compact21/de.json --ranges dev-oracle.json
./n-gnu/thermometer.exe german.json --ranges german-oracle.json
./n-gnu/thermometer.exe ../compact21/de.json --all-ranges dev-full-oracle.json
./n-gnu/thermometer.exe german.json --all-ranges german-full-oracle.json
python -B "$N/auto_panel.py" n-gnu $Stat ../compact21/de.json auto-gnu --disk $Disk --reps 5 --edits 4 --inputs . --control old-gnu/serve.exe
python -B "$N/auto_panel.py" n-ms/Release $Stat ../compact21/de.json auto-ms --disk $Disk --reps 5 --edits 4 --inputs . --control old-ms/Release/serve.exe --reverse
```

The parent fixture deletes only its two disposable DB files after
verification. The command-line repetitions control physical probes;
timed jobs use four passes through 50,000 rows and one above that.
Drop the first topic on **every** timing pass, but keep all 32 for
quality. Report the first observed pass and the first uninterrupted
suffix over the tested grid, even when they disagree. No interpolation.
`speed` requires lower p50 and p95 plus negative paired upper bound
versus **all three** controls: optimized FP32 ×21, FP32 ×128 and
direct INT8 ×21. The paired statistic is over 31 topic medians with
2,000 bootstrap resamples, not a simultaneous significance test. Report
p99 separately. See [the plan](PROTOCOL.md) for the two overlap gates.
The grid covers **directly accessible prefixes** of one fixed database,
not arbitrarily filtered populations of the same size.

Separate post hoc sensitivity: the first 32 GermanQuAD queries miss
the observed failure at topic index 195. `--all-ranges` checks the same
20 prefixes on all 152 + 256 topics. Its first 32 must agree with the
predeclared panel and every full-population result with `holdout`.
The secondary screen can only remove passes of the original speed and
accuracy gates. It does not add timings or choose new budgets.
The additional `frontier.csv` is descriptive: compare every cascade
to FP32 on **all** topics, and the half / INT8 cascades also to their
respective direct scorers. Require the speed gate against both FP32
widths and INT8, and additionally direct FP16 when comparing to FP16.
No prefix-by-prefix exhaustive PQ reference is assumed. The secondary
frontier cannot promote a configuration into the primary panel.

## Audit captured ranks and receipts

The private review bundle contains no document/query text, model,
embedded columns, database or executable. The reference replay uses
Python 3.11.9, NumPy 2.4.6 and threadpoolctl 3.6.0 with the three screen
directories on the module path. For isolated mode, install dependencies
in the invoked interpreter or its virtual environment, not the user site.
Invoke this
from the receipt root in a clean directory, with a new output name:

```powershell
$env:PYTHONPATH = "$Src;$C;$N"
python -B "$N/study.py" "$Work" tables
```

`--parts fresh historic observed transfers source_fit source_drift source_blas cuts federation geometry banks dispatch resident vm lowram auto`
can select subsets. The receipt replay recomputes overlap, judgments and
paired controls from stored row IDs where available, checks cross-build
ranks and labeled per-query deltas, and binds raw series/logs to the
run receipts. The historical assignment counts, RSLM bytes, source reads
and CPU times require the original experiments for
independent measurement; the tables are **not** a substitute. Times
and executable hashes can vary across machines. The two compiled kernels
do not establish model identity from raw bytes: use previously validated
descriptors, not a byte view as an origin proof.
