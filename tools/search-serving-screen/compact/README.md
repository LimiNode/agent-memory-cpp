# Compact Search lab (standalone, Windows x64)

[Protocol](PROTOCOL.md) · [Results](../../../guides/experiments/2026-12-20-search-serving.md) ·
[Owner matrix](../../../guides/experiments/2026-12-20-search-profile-proposal.md#algorithm-inventory-for-the-configuration-owner).
Not a library target, public API, installed format, release candidate or migration tool.
Use **only** private, immutable, local inputs and new empty work areas. Never
open a user DB. The drivers read a closed experiment; their SHA-256 checks
are reproducibility checks, not protections against a concurrent file writer.

## Builds and smoke tests

Use [the parent instructions](../README.md) for the original releases of
the lab. `ab877bb2` is the earlier screen, `ecca052d` the port of the
optimized chain359 controls. They are separate baselines. This directory
uses explicit extra paths; leave them unset to build the original runner.

- Set `$Src` to this checkout's `tools/search-serving-screen` and
  `$Lab` to a new scratch directory on a data disk (allow tens of GB
  for a clean run including the inputs). Run the examples from `$Lab`.
  Preserve source checkouts and inputs until verification is complete.
- Set `$Adc` to [#817](https://github.com/LimiNode/agent-memory-cpp/pull/817)
  `34d39cb21973181edaa747281d8c526144afc5c7`, `$Packed` to
  [#827](https://github.com/LimiNode/agent-memory-cpp/pull/827)
  `e715b7279a5713ed21c9c4fbe59e588ce3c8cb21`, and `$Replay` to
  [#829](https://github.com/LimiNode/agent-memory-cpp/pull/829)
  `a45bb1188162a08e8cc2888652cef2eb403f6626`. The two ADC headers
  must match. Only these private math headers override this checkout.
- `$Headers`: include directory of the independently reconstructed
  mdbx-containers #353–359 tree `f0bb32a2a3a191baa023e3fc4eecdaf744bcc5f5`
  (checkout used here: `4919b97537c98a1a6f882ac1b145cd05219a86d5`).
  **Not** the parent README's earlier view API or a requested pin.
  `$GProvider` and `$MProvider`: corresponding **libmdbx** 0.14.4
  installed CMake package directories for GNU and MSVC. `$Stat`:
  matching `mdbx_stat.exe`. `$Json`: directory containing
  `nlohmann/json.hpp`. AVX2 and F16C are required.
- Python 3.11 (uses `hashlib.file_digest`), NumPy, threadpoolctl,
  Faiss CPU, PyArrow; PyTorch and transformers for new embeddings.
  CTest needs only Python stdlib. Use a matching English Windows PDH
  PhysicalDisk instance for the **data** volume, e.g. `1 D:` where
  appropriate, or leave it empty (disk columns then have **no** signal).

```powershell
$C = "$Src/compact"
$Bench = "$Replay/tools/agent-memory-bench"
$env:PYTHONPATH = "$Src;$Bench;$C"
$env:OMP_NUM_THREADS = "1"
$env:OPENBLAS_NUM_THREADS = "1"
$env:TEMP = $Lab
$env:TMP = $Lab
$env:TMPDIR = $Lab
$opts = @("-DSTRICT_TABLES=ON","-DCENTERED_FINE=ON","-DADC_TREE=$Adc",
          "-DREPLAY_TREE=$Replay","-DPACKED_TREE=$Packed","-DJSON_HEADERS=$Json",
          "-DMANAGED_HEADERS=$Headers","-DSCREEN_PDH_INSTANCE=$Disk")
cmake -S $Src -B gnu -G Ninja -DCMAKE_CXX_COMPILER=g++ -DCMAKE_BUILD_TYPE=Release "-DMDBX_DIR=$GProvider" @opts
cmake -S $Src -B ms -G "Visual Studio 17 2022" -A x64 "-DMDBX_DIR=$MProvider" @opts
cmake --build gnu -j 2
cmake --build ms --config Release -j 2
ctest --test-dir gnu --output-on-failure --no-tests=error
ctest --test-dir ms -C Release --output-on-failure --no-tests=error
```

Check each exit code. The optional PDH CTest also makes sure the buffered
JSON tail survives MSVC process teardown. Times inside CTest are not
evidence of serving speed. All scripts refuse reused output files/directories
where indicated. Failed runs are diagnostic evidence; keep them separate.

## Immutable inputs and resident oracle

`$Art` is the prior #829 artifact tree (including the original *flat*
LSQ/PLSQ tables and book bytes, canonical THQ4 and E5 paths).
`$Live` and `$Matched` are the pinned #818 live replay directory and
#829 matched GNU output. `$Prior` is the previous #852 data directory
including the old `deN/manifest.json`, lists, NFCorpus source `nf` and
`nf-e5`. See [the screen protocol](../PROTOCOL.md). Do not point a
manifest with absolute paths at a different model. If relocated, resolve
the input paths first; content digests, not original workstation drive
letters, are the constraints. The review archive **does not** include
the corpora, encoders or complete large fitted files.

Download the [pinned SciFact](PROTOCOL.md#input-separation) corpus and
queries Parquet shards (respectively `corpus/corpus-00000-of-00001.parquet`
and `queries/queries-00000-of-00001.parquet`) as `scifact/corpus.parquet`
and `scifact/queries.parquet`; save the qrels split as `scifact/test.tsv`.
`$E5` is a local snapshot of `intfloat/multilingual-e5-small`
`614241f622f53c4eeff9890bdc4f31cfecc418b3`.

```powershell
$De = "$Art/legacy-tmp/native-ann-confirmation-v1/de-1m/e5"
$Docs = "$De/evaluation-document-vectors.f32"
$Codes = "$Art/legacy/canonical-thq4-table-v1/thq4-document-codes.u8"
$Manifest = "$Prior/de1000000/manifest.json"
python -B "$C/materialize_de.py" $Art $Live layers
python -B "$C/scifact.py" scifact $E5 "$Lab/sci-e5"
python -B "$C/transfer.py" nf "$Prior/nf-e5" "$Lab/layers" "$Lab/nf"
python -B "$C/transfer.py" sci "$Lab/sci-e5" "$Lab/layers" "$Lab/sci"
./gnu/encode.exe layers $Docs $Codes 1000000 de.pq de.int8
./gnu/encode.exe layers "$Prior/nf-e5/docs.f32" nf/nf.thq 3633 nf.pq nf.int8
./gnu/encode.exe layers sci-e5/docs.f32 sci/sci.thq 5183 sci.pq sci.int8
./gnu/tq_norm.exe layers/base $Codes de.pq de.tq
./gnu/tq_norm.exe layers/base nf/nf.thq nf.pq nf.tq
./gnu/tq_norm.exe layers/base sci/sci.thq sci.pq sci.tq
python -B "$C/binding.py" . $Manifest bound
foreach ($d in "de","sci","nf") {
    ./gnu/quality.exe "bound/$d.json" "$d-gnu.txt"
    ./ms/Release/quality.exe "bound/$d.json" "$d-ms.txt"
}
python -B "$C/audit.py" de . $De audit-de
python -B "$C/audit.py" sci . scifact audit-sci
python -B "$C/audit.py" nf . "$Prior/nf" audit-nf
foreach ($d in "de","sci","nf") {
    $q = @{de=152; sci=300; nf=323}[$d]
    ./gnu/quality.exe "bound/$d.json" "$d-gnu-residual.txt" $q residual
    ./ms/Release/quality.exe "bound/$d.json" "$d-ms-residual.txt" $q residual
}
python -B "$C/audit.py" de . $De all-de --residual
python -B "$C/audit.py" sci . scifact all-sci --residual
python -B "$C/audit.py" nf . "$Prior/nf" all-nf --residual
python -B "$C/topics.py" project . topic-ids.json $De scifact "$Prior/nf"
python -B "$C/topics.py" analyze . topics1 topic-ids.json --prefix all-
```

`binding.py` requires all locked digests. The driver validates the files;
invoking `serve.exe` manually with an arbitrary self-declared spec is
**not** an equivalent validation. In particular use the original book,
threshold, query, row and index order. See [binding.py](binding.py).
The time field in `quality` covers shared work and **is not a latency
benchmark**. One line is topic, route, ADC cut (zero = direct), final,
diagnostic microseconds, route hits, filter hits, pool, probes, visits
and ten document ordinals. NPZ columns 0–4 are the five counters, 5–14
the order, 15 final hits, 16–17 nDCG/MRR, 18–19 deltas to exhaustive,
20–21 deltas to FP32 on that candidate set. Raw lists and score deltas
are per topic; multiple cutoffs are not additional independent queries.

## Serving and measurement

`layout_lab.py` creates a DB only in a **new** directory; closes it,
checks physical stats using the selected provider, verifies the read-only
file hash, performs fixed-slot write probes, reopens and checks the
contents. Only its just-created, regular, unlinked disposable files are
removed on success. A failure preserves the fixture. The prefix runner
similarly drops its own reproducible copies of the packed route files
after verifying their digests. Plan space for the transient DB and
optional generators (largest isolated banks exceed 2 GB).

```powershell
$shared = @("gnu",$Stat,"bound/de.json")
$meters = @("--disk",$Disk,"--reps",33,"--edits",32,"--oracle","audit-de/gnu.npz")
python -B "$C/layout_lab.py" @shared layout-v2 --disk $Disk --reps 101 --edits 12
python -B "$C/analyze.py" . $Matched $Live layout-v2 analyze1
python -B "$C/profile_lab.py" @shared de-base @meters --plan combined --shapes fp half int8 int128
python -B "$C/profile_lab.py" @shared de-exact @meters --plan combined --shapes exact
python -B "$C/profile_lab.py" @shared de-pq @meters --plan combined --shapes pair split wide
python -B "$C/profile_lab.py" @shared de-ann @meters --plan combined --shapes adc-int8 adc-half tq lsq32 plsq4 plsq6 rslm1
python -B "$C/sessions.py" . de summary1 de-base de-exact de-pq de-ann
python -B "$C/profile_lab.py" @shared cf-scans @meters --plan confirm --shapes fp int128 half int8 fp128
python -B "$C/profile_lab.py" @shared cf-hybrid @meters --plan confirm --shapes exact exact128 adc-int8 adc-wide-int8
python -B "$C/profile_lab.py" @shared cf-pq @meters --plan confirm --shapes pair split base128
python -B "$C/profile_lab.py" @shared cf-smallpage @meters --plan confirm --page 256 --shapes split pair
python -B "$C/profile_lab.py" @shared cf-depth @meters --plan depth --count 32 --shapes split adc-int8 plsq6
python -B "$C/sessions.py" . de measured cf-scans cf-hybrid cf-pq cf-smallpage cf-depth
python -B "$C/comparisons.py" measured contrasts
python -B "$C/profile_lab.py" @shared s-sensitivity @meters --plan confirm --shapes fp128 fp int128 half int8 exact exact128 adc-int8 split base128 adc-wide-int8
python -B "$C/sessions.py" . de sensitivity s-sensitivity
python -B "$C/comparisons.py" sensitivity controls
python -B "$C/stability.py" . stability
python -B "$C/profile_lab.py" @shared s-paging --disk $Disk --reps 9 --edits 8 --count 32 --oracle audit-de/gnu.npz --plan pressure --shapes fp128 exact128 base128 adc-wide-int8
python -B "$C/sessions.py" . de paging-summary s-paging
python -B "$C/population.py" @shared population --history $Prior --disk $Disk --reps 9 --edits 8
python -B "$C/audit_population.py" population . populations cf-scans cf-hybrid cf-pq
python -B "$C/profile_lab.py" ms/Release $Stat bound/sci.json sci-msgrid2 --disk $Disk --oracle audit-sci/gnu.npz --plan smoke --count 18 --reps 5 --edits 4 --shapes fp half int8 int128 exact adc-int8 adc-half tq lsq32 plsq4 plsq6 rslm1 pair split
python -B "$C/sessions.py" . sci science-summary sci-msgrid2
$direct = @("--disk",$Disk,"--count",32,"--reps",9,"--edits",8,"--plan","direct","--shapes","pair","tq","lsq32","plsq4","plsq6","rslm1")
python -B "$C/profile_lab.py" @shared exhaustive --oracle all-de/gnu.npz @direct
python -B "$C/sessions.py" . de direct-metrics exhaustive --audit all-de
python -B "$C/profile_lab.py" ms/Release $Stat bound/sci.json direct-sci --oracle all-sci/gnu.npz @direct
python -B "$C/sessions.py" . sci direct-sci-metrics direct-sci --audit all-sci
```

The `--plan combined` limited runs cap the process working set, **not**
the system cache. PDH reads include other processes on that drive.
`bytes` counts exposed keys/values, not actual media traffic. Copies
and explicitly listed buffers are not a complete allocation profile.
Active bytes sum named branch/leaf/overflow pages, including the binding
marker. Full = physical MDBX file plus binary router inputs and required
model bytes, not private memory. Index subdirectories in memory include
generated offsets. Numbers omit the test harness, query set and any
application-owned canonical data. Writes are process counters, not SSD
wear. These are full-block COW edits with occupancy bits, not compaction.

`sessions.py` validates file receipts, common ranks across layouts and
full-population ordered tens against the resident run. Shorter prefixes
are repeatability checks, not matches to the million-row truth. The
separate `audit_population.py` checks the same prefixes against physical
databases. `comparisons.py` uses identical DE topics on both arms, drops
the first sample **of each job** for ordinary percentiles and drops topic
zero on *each pass* before paired bootstrap. Pooled percentiles use raw
samples, not means of percentiles. `first_call_us` is filled only for job
zero. A process started with warmed system pages is not a cold disk.
`starts.csv` is a projection for fixed session lengths, not a second run.
The post-hoc `stability.py` joins the common 4 KiB plans, requiring
equal ordered lists, byte exposure and visit counts, even on smaller
prefixes. Signals require the paired 95% upper bound below zero and
lower p50/p95 vs both exact layouts. Report the first observed pass
separately from the first passing suffix on the measured grid. Also
report a p99 sensitivity control. The joint descriptive frontier
uses the worse p50/p95/p99 and process write volume of the two runs,
file plus model costs, ordered and set retention, mean nDCG/MRR and
large regressions. It is not a quality gate or a forecast.
`passes_99` and `passes_95` in the prefix audit require both median and
p95 gains over both exact layouts, direct INT8 and the same final's
compact cascade; neither is a formal statistical or semantic gate.

## Route memory, geometry, lifecycle and federation

```powershell
python -B "$C/representatives.py" $Manifest representatives
foreach ($mode in "idle","ivf","both","ff","tile","shared","half") {
    ./gnu/routes.exe bound/de.json representatives $mode 32 152 "r-$($mode)32.json"
}
foreach ($mode in "ff","trim","tile","half") {
    ./gnu/routes.exe bound/de.json representatives $mode 16 152 "r-$($mode)16.json"
}
python -B "$C/restore_bank.py" $Manifest $Docs $Live bank
./gnu/routes.exe bank/index.json representatives bank 32 152 r-bank32.json
python -B "$C/audit_routes.py" . "$Live/candidates.npz" r route-check.json
python -B "$C/audit_geometry.py" "$De/train-vectors.f32" cut3.f32 --fit 25000
python -B "$C/audit_geometry.py" $Docs first100k.f32 --fit 100000
foreach ($d in "de","sci","nf") {
    ./gnu/thermometer.exe "bound/$d.json" cut3.f32 "thermo1-$d.json"
    ./gnu/thermometer.exe "bound/$d.json" first100k.f32 "thermo2-$d.json"
}
python -B "$C/audit_geometry.py" . geometry2
foreach ($arch in "gnu","ms") {
    $build = if ($arch -eq "ms") {"ms/Release"} else {"gnu"}
    foreach ($d in "sci","nf","de") {
        python -B "$C/ordinal.py" $build $Stat "bound/$d.json" "ord-$d-$arch" --disk $Disk --reps 9 --edits 8
    }
}
python -B "$C/ordinal.py" audit . ordinal-summary
python -B "$C/ordinal_reference.py" generate . bound ordinal-reference
python -B "$C/ordinal_reference.py" verify . ordinal-reference ordinal-orders.json
python -B "$C/widths.py" generate gnu bound wide-reference
foreach ($arch in "gnu","ms") {
    $build = if ($arch -eq "ms") {"ms/Release"} else {"gnu"}
    foreach ($d in "sci","nf","de") {
        python -B "$C/widths.py" $build $Stat "bound/$d.json" "wide-$d-$arch" --disk $Disk --reps 9 --edits 8
    }
}
python -B "$C/widths.py" audit . wide-summary
python -B "$C/lifecycle.py" bound/de.json life-ivf.json $Stock $Live $HistoricalBench --ivf
$env:OPENBLAS_NUM_THREADS = "24"
python -B "$C/lifecycle.py" bound/de.json life-r4-24.json $Stock $Live $HistoricalBench
$env:OPENBLAS_NUM_THREADS = "1"
python -B "$C/federate.py" gnu/federation.exe bound/nf.json federate1
python -B "$C/audit_federation.py" federate1 "$Prior/nf" audit-nf/gnu.npz feda2
python -B "$C/federate.py" ms/Release/federation.exe bound/nf.json federate-ms
python -B "$C/audit_federation.py" federate-ms "$Prior/nf" audit-nf/gnu.npz feda-ms
python -B "$C/federate.py" gnu/federation.exe bound/nf.json part-gnu --disjoint
python -B "$C/federate.py" ms/Release/federation.exe bound/nf.json part-ms --disjoint
foreach ($arch in "gnu","ms") {
    python -B "$C/audit_federation.py" "part-$arch" "$Prior/nf" audit-nf/gnu.npz "part-a-$arch"
}
```

`$Stock` contains the #818 stock training model inputs, and
`$HistoricalBench` is the original #818 `tools/agent-memory-bench`
(`4810a84fd74bb343675a3bff6172a0a02cb47a68`). Keep the original BLAS
control: one thread did **not** reproduce all reference addresses on
this workstation; 24 did. Require exact recovery on FP32 before comparing
lossy reassignment. This is not a request to change application threading.
The geometry control uses a second source for three levels only.
Four-level cuts are fixed throughout. The later `ordinal.py` control
computes thermometer Hamming on these same 96-byte ordinal rows. It
needs the earlier `all-*` audit and `topic-ids.json`. Both 128-ID
shortlists are checked in full against the separate reference. The
receipt field `adc_or_int8_us` is the filter time (including L1 here);
serialization of the optional trace is outside the search timer.
The separate untimed `ordinal_reference.py` reads the frozen source
columns offline. It emulates the two binary32 reductions with NumPy
and decodes the PQ correction in original coordinates with the #829
transform. It checks ordered IDs, not bitwise score identity across
formulas. Only this extra check needs the original documents; there
is no access to them in the INT8 or PQ serving processes.
The final INT8-only width check uses an untimed full thermometer
oracle, the independent INT8 reduction and previously observed exact
prefixes. Use a fresh build of the last revision for that control.
It does not authorize emitting 5000 IDs from a production query.
Federation uses a separate local
workspace with explicit common columns in all three DBs. Their storage
is **not** part of the compact-only single-source results.
