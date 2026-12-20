# Search serving screen

Standalone Windows x64 research build, **not** linked into the installed
library. [Frozen design](PROTOCOL.md) ·
[results](../../guides/experiments/2026-12-20-search-serving.md) ·
[profile proposal](../../guides/experiments/2026-12-20-search-profile-proposal.md).
No factory, service, schema, gitlink or automatic index builder is installed.
This runner assumes trusted, closed experiment inputs. Do not point it at
a live application environment.

For the follow-up with the chain359 tree, two optimized exact controls,
real compact-only databases, matched final scorers, isolated routers,
prefix crossovers and three-source federation, use the separate
[compact lab instructions](compact/README.md). Historical timings below
do not include these later optimizations.

## Build and identity

Use the tree containing this directory, the repository's existing kernels
and separate read-only checkouts for:

- ADC byte LUT: #817 `34d39cb21973181edaa747281d8c526144afc5c7` (includes
  #795). Only its internal ADC implementation is compiled in place of
  main's old ADC. The standalone benchmark is not an installation test.
- Historical recipes: #829 `a45bb1188162a08e8cc2888652cef2eb403f6626`
  (includes #818), use its `tools/agent-memory-bench` as BENCH.
- `mdbx-containers` managed views: separate Storage lab revision
  `9419c3291dc12cb9e4fbd9fbf9a039760bd85e78`, **not** the production
  pin. For the owning control use `b28ce3a969ccde427e699cbb3ece74d35acc08c5`
  and `-DBORROWED=OFF`. A 256-byte data-page request needs a provider
  supporting that geometry; verify actual pages with the matching
  `mdbx_stat`. Do not infer the effective page size from CMake.

The scripts use Python 3.11+ with NumPy and threadpoolctl, plus CPU
Faiss for fitting. The NFCorpus rebuild additionally uses PyArrow,
PyTorch and Transformers. The recorded host used Python 3.11.9, NumPy
2.4.6, threadpoolctl 3.6.0, Faiss 1.15.0, PyArrow 26.0.0, torch 2.8.0
and Transformers 4.57.3. Commands below are PowerShell from the repository
root. Define the paths first. Use a fresh, absolute, disposable root
`$Lab` on a volume with enough space. Example for the view build:

```powershell
$Tool = "tools/search-serving-screen"
cmake -S $Tool -B "$Lab/build" -G Ninja -DCMAKE_CXX_COMPILER=g++ -DCMAKE_BUILD_TYPE=Release "-DMDBX_DIR=$Provider" "-DMANAGED_HEADERS=$Headers" "-DADC_TREE=$Adc" "-DJSON_HEADERS=$JsonInclude" -DBORROWED=ON
cmake --build "$Lab/build" --config Release -j 4
ctest --test-dir "$Lab/build" -C Release --output-on-failure
$Exe = "$Lab/build/screen.exe"
```

The measured provider was libmdbx 0.14.4. Use a separate build directory,
`-G "Visual Studio 17 2022" -A x64` instead of Ninja/compiler arguments
and `Release/screen.exe` for MSVC. AVX2-capable host required, even when
the FP32 library dispatch reports SSE2. `kernels.cpp` uses the benchmark
INT8 implementation with internal linkage; `main` is renamed in that
one translation unit. This is intentionally a test seam, not a second
public kernel. No global compile flag is changed.

### Opening an existing database

From `d1cb5031` an ordinary `run` opens a **read-only connection**
before binding managed tables. Check `connection_read_only: true`
in the JSON result. Import and explicit unrelated writer runs use
a writable connection. In all three cases searches, if any, use a
read-only transaction. A read-only connection does not authorize
opening a live application database or relaxing the closed-fixture
rules. The provider can still maintain a lock file.

The timing archive predates this correction and used a writable
connection to open handles. Use the named historical commit to
investigate those captures. Open is measured separately; the
change may affect cache state. Do not mix the corrected and old
timings. Use a fresh database and binary for new measurements.
A refused unknown arm is a useful control: check the closed data
file SHA and last transaction before and after the rejection. A missing
managed table must fail, not create a replacement. See the
[open check](../../guides/experiments/2026-12-20-search-serving.md#connection-mode-is-not-the-query-transaction).

## Inputs

Supply the original licensed data separately. No document text, encoder,
corpora, checkpoints or DB files are in this tree. Use the #818 recovery
instructions and the input identities in `live_inputs.json` for the
original width-16 heads, replay layout and candidates. `$Width` contains
`models` and `materialized/manifest.json` (original #203 materialization);
`$Live` contains the verified `candidates.npz` and three seed directories
from replay including the nested FF16 order. `$De` is the canonical
DE-1M folder containing `e5` and `prepared`. `$Codes` is the canonical
THQ4 table, `$Thresholds` its 384 triples and `$Lsq` the full
flat-finalist-materialization-v2 LSQ32 payload. These are **not** fitted
on each prefix. Do not mix models, corpora or orders. To reproduce the
1M condition use:

```powershell
python -B "$Tool/prepare_screen.py" --bench $Bench --width $Width --input $De --run $Live --n 1000000 --codes $Codes --thresholds $Thresholds --out "$Lab/de1000000"
python -B "$Tool/edit_cost.py" $Bench $Width "$Lab/de1000000/manifest.json" "$Lab/edit-1000000.json"
```

For prefixes replace 1000000 throughout. On 250000 also run
`address_control.py` with the same argument order and a separate output
file. New medians use four build threads and the original inference batch
size. Changed BLAS tiling can change signs at a threshold. The update
control rejects a partition mismatch, and for the imported million it
uses **frozen** address IDs and thresholds. The reported historical
construction is separate from loading that layout here.

For the unseen split, place the two BEIR NFCorpus parquet files and
test qrels under `$Lab/nf` as `corpus.parquet`, `queries.parquet`,
`test.tsv`; the [protocol](PROTOCOL.md) pins the two HF revisions and
`prepare_nf.py` checks the three SHA-256 values. Supply a local
`intfloat/multilingual-e5-small` snapshot named by its full revision.
`$Prior` is the canonical argument/Cranfield screen payload, `$Ru`
the MIRACL RU evaluation folder and `$Extra` the prior scheduler's
7,988-query directory. All paths refer to immutable materializations:

```powershell
python -B "$Tool/prepare_nf.py" "$Lab/nf" $E5 "$Lab/nf-e5"
python -B "$Tool/check_overlap.py" --bench $Bench --nf "$Lab/nf" --vectors "$Lab/nf-e5" --source $Prior --de $De --ru $Ru --extra $Extra --out "$Lab/overlap.json"
python -B "$Tool/prepare_screen.py" --bench $Bench --width $Width --input $Lab --out "$Lab/nf-lab"
```

## Run one matched cell

Provide JSON requests as separate files. Use native absolute paths
(forward slashes are fine). Do not edit an existing result in place.
For example, this is a fresh import of the NFCorpus columns:

```json
{
  "action": "build", "suite": "grid", "input": "D:/study/nf-lab",
  "database": "D:/study/nf4096", "output": "D:/study/nf-init.json",
  "page": 4096, "block": 1, "warm": 3, "reps": 1
}
```

Create two copies as **requests**, not database copies: set `action`
to `run` and give each a new output name. For RAM set `database` to
the empty string; for MDBX retain the original value. In a DE arm
that needs LSQ, include `"lsq": ".../lsq32.payload.bin"` consistently
in all three. Example using the above root and three request files:

```powershell
python -B "$Tool/run.py" $Exe "$Lab/import.request.json"
python -B "$Tool/footprint.py" $MdbxStat "$Lab/nf-init.json"
python -B "$Tool/run.py" $Exe "$Lab/nf-ram.request.json"
python -B "$Tool/run.py" $Exe "$Lab/nf-view.request.json" --built "$Lab/nf-init.json" --baseline "$Lab/nf-ram.json" --matched "$Lab/nf-ram.json"
python -B "$Tool/mutations.py" "$Lab/nf-view.json"
python -B "$Tool/judge.py" "$Lab/nf-view.json" "$Lab/nf-view-stats.json" --baseline "$Lab/nf-ram.json" --nf "$Lab/nf"
python -B "$Tool/verify_nf.py" "$Lab/nf-view.json" "$Lab/nf-lab" "$Lab/nf"
```

The runner writes the raw cell, an identity receipt and (for runs) an
unlabelled stats file, all with exclusive-create semantics. The explicit
judge command uses another name: labels join **after** ranking.
`--baseline` supplies the exact teacher; `--matched` additionally
requires every arm to exist in the RAM control. A partial candidate
pool is recorded as incomplete and never extended for a better score.
A writer run requires a commit during an actual timed call for each arm.
A writer that exists only between calls is insufficient.

## Scope of the matrix

Every retained raw JSON embeds its full `parameters` (including `only`
when filtered), column names, per-pass measurements and ordered hits.
Use paths local to a fresh root; absolute paths are part of the disposable
fixture binding. Do not copy a DB between different manifests.

- `primary`: full scans, IVF, bank8 and FF with a common cap at most
  528. `grid`: transfer budgets, including full occupied table.
  `compact`: add signed INT8→FP32 and THQ128→INT8. `ref`: compare
  full sorting / scalar controls. `lsq`: direct packed 132 B and
  top-128 then FP32. For an isolated geometry use `block=1` or `16`
  for FP32 and hold all other column block sizes fixed.
- `ivf`: screen the cell probes indirectly by ID budget (ordered cells
  until full). `depth`: vary FF refinement depth and cap separately.
  `quality`: common candidate counts and optional THQ. `unpacked`:
  1M control with the same representative IDs and verified FP32 means.
- `conform`: 1M, use `only` for exactly the eight names
  `ff{16,32}-{8192,16384}-5000{,-ref}`. Recheck output with
  `verify_history.py BENCH LIVE PRIMARY_RAW CONFORM_RAW RESULT`.
  It compares every capped ID with a separately merged prefix, including
  against the archived FF32 stream, and records the original overshoot.
  Pool capture is untimed; do not use it to qualify cold start.
- `confirm`: 1M extended check with `count=152`, `warm=152`, `reps=5`
  and `held_queries` pointing to the verified original 152-row matrix.
  Use the same keys with `ivf` for selected large budgets. Use
  `confirm.py LIVE DE/e5 OUTPUT --raw FULL_RUN IVF_RUN --prefix ...`
  with matching 32-query runs. Do not interpret five passes as five
  independent samples from the topic population.

For real first-touch tests on Windows use a *closed disposable* fixture,
a new absolute directory per test, and the PDH instance for that volume.
For example (change the instance name to match the actual device):

```powershell
python -B "$Tool/first_touch.py" $Exe "$Lab/de-build-10000.json" "$Lab/de-ram-10000.json" "$Lab/new-copy" "1 D:" thq128 0
```

The helper copies to a new file without buffering, leaves it for
inspection and performs two reads of the same query. Never use a live
source, flush the OS cache, or attribute drive totals to the process.
Use 5000 instead of 0 to prime that many leading records. The separate
`limit_working_set` request flag caps **this benchmark process** at
128 MiB and verifies the cap. This does not shrink the OS cache.

`judge_de.py DE/e5 OUTPUT RAW...` joins relevance for the fixed 32
queries. `summarize.py ROOT OUT` is the audit for the **whole** named
matrix, not a single-file utility. It expects original run names, the
independently judged NFCorpus stats, `de-all.json`, `de-152-checked.json`,
timing controls and build/footprint records. It rejects missing/changed
judged rows, unmatched arms and writer gaps. It does not rerun paid
measurement work. Keep raw records and the generated hash manifest
together. The timing and materializations are local research artifacts;
rebuild the large tables from their original sources as needed.

### Additional German questions

Follow the [separate pre-ranking freeze](TRANSFER.md). Use the same
E5 checkout as before, the original dev topic file as `$Dev` and the
test-b TSV as `$TestB`. This public release contains no test-b labels.
The original overlap check must run first. The next invocation creates
**one new** output directory, embeds only the distinct test-b topics
and checks all six earlier query sets:

```powershell
python -B "$Tool/check_overlap.py" --bench $Bench --nf "$Lab/nf" --vectors "$Lab/nf-e5" --source $Prior --de $De --ru $Ru --extra $Extra --test-b $TestB --dev $Dev --model $E5 --out "$Lab/test-b/overlap.json"
```

On the same imported million set `test_b_queries` to
`$Lab/test-b/queries.f32`, no `held_queries`, `warm=0`, `reps=1`,
`count=709`. Use the explicit `only` lists PRIMARY, DEPTH, IVF from
[the independent auditor](verify_transfer.py) for suites `confirm`,
`depth`, `ivf` respectively. Use `transfer-primary.json` as the
`--baseline` for the other two. Preserve `transfer-depth.json` and
`transfer-ivf.json`, then run:

```powershell
python -B "$Tool/verify_transfer.py" $Lab "$Lab/transfer-audit.json"
```

Neither training nor route choice may consult these scores.

### Scope and first access

Keep the full 1M import and change only `eligible` in suite `scope`.
Use the same eligibility for the RAM baseline and the managed request,
32 warm queries, five passes. At 300 additionally run `filter` over
the same database (two warm, two measured passes). This control filters
before scoring but visits every record. For example:

```powershell
python -B "$Tool/verify_scope.py" "$Lab/de1000000" "$Lab/scope-ram-300.json" "$Lab/scope-view-300.json" --filter "$Lab/scope-filter-300.json"
python -B "$Tool/first_touch.py" $Exe "$Lab/de-build-1000000.json" "$Lab/de-ram-1000000.json" "$Lab/new-copy-1m" "1 D:" thq128 500000
```

The latter deliberately primes half the THQ column but not the FP32
finals. For routed trials use the RAM file that contains the arm,
e.g. `depth-ram-1000000.json` for direct FF32, `budgetann-ram-1000000.json`
for FF32 with THQ and `ivfc-ram-1000000.json` for IVF with THQ. Keep
the paired immediate repeat, open and index counters, even if a run
does not show the intended disk regime.

### Supplementary first-access slice

Six initial arms at 1M: exact, INT8, THQ128, FF32 A8192 5k with
and without THQ and IVF 393216 with THQ. Both THQ routes finish at
128 then FP32. Use the same first **dev** query as the 32-topic
reference. Preserve short or poor results. After observing the separate
test-b screen, also measure INT8→FP32 at 128, THQ256→FP32 and FF32
A16384 5k on this **dev query only**, same three destinations per
priming state. These are exploratory access controls, not replacement
test-b arms or timing on unseen questions. No new parameter search.

### Which code produced which observations?

- `2d7cf690` is the NFCorpus pre-registration; the early RAM, owning
  and managed-view screens start at `42302559`. The grouped reads
  and ADC/LSQ/pressure controls evolved through `ec2b0181` to
  `722ce9e4`. Do not substitute current-build timings for early cells
  without an executable receipt. The aggregate binds the original
  statuses, measurements and available identities.
- `722ce9e4` produced `confirmed-main` and `confirmed-ivf`. The
  matched fine-layout diagnostic used that build, then `6966d521`,
  then `af09a3c4` (also `confirmed-tiles`). `b0d0562f` produced
  `confirmed-bitmap`, `confirmed-depth`, the eligibility controls,
  final three-build checks and 1M first accesses. `8d2cbba4`
  adds the out-of-sample input option; it produced the three German
  quality-only transfer cells. The Windows control builds emit
  pre-existing unused declarations and a timer in the historical
  benchmark (GCC) and an unreachable scalar fallback in the MSVC
  x64 dot dispatch (C4702). No suppression or production change.
- `--matched` can also mean the previous implementation with exactly
  the same schedule. At the same inputs require ordered ID/score and
  coverage equality before interpreting timings. For the optimized
  confirmation also check logical counters sample by sample.
- The C++ process is not built by default CI. The separately built
  GNU and MSVC controls, independent formulas and mutation runs are
  **local** evidence. A successful documentation workflow, PR or
  Packaging job does not run this experiment.

### Reconstruct the grouped reads

After the bitmap, tiled and fine-layout confirmations, use the same
verified IVF inputs and 152 dev queries (the FF control uses the first
32). No fitting or database access:

```powershell
python -B "$Tool/verify_blocks.py" $Lab "$Lab/block-audit.json"
```

This checks group counts, final-row membership, unpadded last block,
exposure and IVF probes. The alternative permutation computes only
logical block occupancy using the existing IVF posting order; it is
not another database, route or measurement of HDD bandwidth.

### Matched resident follow-up

For the additional RAM/mapped pairs retain `confirmed-{main,tiles,depth,bitmap}`.
For each, copy **only the request** to `resident-{tag}.request.json`,
clear `database` and give it the matching `resident-{tag}.json` output.
Use the same binary as its named control, `--baseline confirmed-main.json`
and `--matched confirmed-{tag}.json`. Keep `count=warm=152`, `reps=5`,
the original per-arm order and the full four-column fixture. The extra
RAM allocation is intentional in this control only. The independent-build
check re-runs the million-row preparation into a second empty directory
and compares **all 16** layout file hashes. It is not a request to
repeat encoder or neural head training.

For a new timing campaign keep the complete materializations until
all ordinary cells are finished. Disposable intermediate banks may be
regenerated from the immutable inputs, but never mix roots or substitute
timings. Use a new measurement root, never overwrite a raw cell or its
receipt. The full archival replay described below uses only records;
building or training anything is unnecessary for that replay.

### Separate compatibility check

For #838's upstream candidate use only headers from
`mdbx-containers@0ce676430043b8a41845fb2ea2495a1463faf8d8` in a
**new** build directory, `BORROWED=ON`, same provider, both compilers.
Run `ctest`. Name the three controls per toolchain
`combined-{gnu,ms}-{nf,scope,compact}` under the common root. Each
uses one pass, the original 4096/1 database and one of the following
as **both** `--baseline` and `--matched`:

| Suffix | Suite | Reference | Warm | Import |
| --- | --- | --- | ---: | --- |
| nf | grid | nf-ram2 | 4 | nf-init |
| scope | scope, eligible 300 | scope-ram-300 | 0 | de-build-1000000 |
| compact | compact | r2-ram-1000000 | 0 | de-build-1000000 |

This tests ordinary managed views on existing disposable fixtures. It
does not measure changed runtime cost or activate a different API.

### Separate dev follow-up for eligible thresholds

[Sizing follow-up](SCOPE.md), recorded in `7c0f4773`; `b083bbd6`
adds dev support in suite `scope`. This does **not** admit test-b in
that suite. Build as above with managed headers `9419c329`, GNU,
the same ADC and no storage changes. Keep the 1M import and the
original scope observations. For each of the eight sizes, RAM then
view, use a copy of the corresponding `scope-{mode}-{E}.request.json`.
Call the output `extend-{mode}-{E}.json`. Set `count=warm=152`,
`reps=5`, `held_queries` as in `confirmed-main` and `only` to
`["exact","int8x128","thq128","thq256"]`. Use the extended RAM cell
of the same size for both comparison arguments for the view, with
`--built` pointing to the existing 1M import. Preserve all 152 for
checks; `eligible-validation.csv` evaluates only the remaining 120.

### Recalculate from retained observations

Use the separately distributed review archive on an offline machine.
Keep the extracted files byte-for-byte, including line endings, and
use `python -B review_serving.py --replay` from its root. Only Python
3.11+, NumPy and threadpoolctl are needed to regenerate the tables.
The source snapshot, input/output SHA-256s, recorded schedules, and
binary bindings where present are in `tables/receipt.json`. Check its
digest against the [repository manifest](../../guides/experiments/2026-12-20-search-serving.manifest.json).
For the committed code alone run:

```powershell
python -B "$Tool/summarize.py" "$Lab/measurements" "$Lab/repeated"
python -B "$Tool/mutations.py" --archived "$Lab/measurements"
```

This checks the archived results, not the physical state of any old
database. It does **not** recompute embeddings, recreate the historical
models, reconstruct the held-out teacher from documents or revalidate
external qrels. Those checks require the separate full input set.
With all inputs present rerun the individual auditors above; a fresh
timing capture will have a different digest. Measurements assume
trusted offline inputs, not hostile manifests or arbitrary request JSON.

### Optional strict reader and packing follow-up (20 December 2026)

This local extension of #852 is not the build behind the original timing
manifest. Use the same external input preparation, ADC checkout and
Windows x64 commands above. Give the build a new directory, point
`MANAGED_HEADERS` at the **include** directory of mdbx-containers
`4919b97537c98a1a6f882ac1b145cd05219a86d5` (tree `f0bb32a2`),
and use SYSTEM libmdbx 0.14.4. No submodule change. Add
`-DBORROWED=ON -DSTRICT_TABLES=ON` to select the activation-bound
reader. Check the CTest log for the mixed binding, shared slot and
physical read limit controls. Both new build options are off by default.

- One host context, fresh read activation per call. The fixture identity
  consumes the same read budget as column access. The dense interval is
  known: verify every block through the exact final key before stopping.
  This is **not** a census for unknown or sparse membership.
- Optional `-DCENTERED_FINE=ON`: recenter compatible codes once while
  preparing resident FF tiles. Reject 255, including on an unpaired row.
  Compare `route_load_us` separately. No persistent representation change.
- Request `"block_adc":true` for direct scoring of selected THQ lanes
  inside a managed block view. Also set `"sweep_adc":true` to read every
  block in order; count **all** exposed keys and values. With that pair,
  optional `"stage_rows":512` or `2048` tests bounded copying into
  a larger batch. No candidate dropped or added; no borrowed view can
  survive the callback. These are mapped routed-shortlist controls only.
  `"ordered_refine":true` separately tests FF finalist visits in address
  order; the experiment did not justify enabling it.
- New disposable three-column database only: use a fresh import for
  each `page` and FP `block`. For `block=21`, `"packed_compact":true`
  changes the INT8 / THQ groups from 32 / 128 to 21 / 84. The fingerprint
  changes; use the same flag on every request to that database. No LSQ
  in this arm. The import batch is the largest multiple of all group
  sizes at most 16384, except for the final partial group.
- For independent process observations use `compact`, `only=["int8x128"]`,
  count 1, warm 0 and nine passes. Separate `connection_us`, first call
  and repeats. For diagnostics only, `bind_only=true` (strict build)
  binds the needed tables without pre-touch. Compare with `prime=500000`
  and `prime=999999` on 1M with 32-row INT8 blocks. Include the separate
  preparation cost. The strict `idle-reader <database-directory>` test
  helper holds a connection without a transaction until a line containing
  `close` on stdin; this is not a service.

See the [follow-up](../../guides/experiments/2026-12-20-search-serving.md#activation-bound-serving-and-density)
for controls and limitations. The companion package adds `review.py --replay`
and `review_boundaries.py`; keep it separate from the previous package.
