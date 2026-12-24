# Managed compact directory: qualification contract

Internal, disabled by default; no stable format, dependency update, sync,
migration or Product activation. Requires managed transaction identity and
bounded KV views from mdbx-containers (#338/#340), not native MDBX calls.
No access decision follows from authenticating a code. The external owner
pins an exact approved seal, corpus order, profile, incarnation, layer
geometry and representation recipes. A restore requires a trusted new
incarnation or independent approval of the restored snapshot. No automatic
trust on reopen.

* One experimental DBI; bytewise keys. One or two distinct physical layers.
  Initial candidate: fanout 8, two rows per leaf. Grouping and width are
  layer properties. Keys and hashes bind geometry, layer and block version.
  Build postorder, with staging transactions bounded at 4096 records and
  512 KiB of key/value bytes. Validate against an **independent** ordered
  reference, not a copied manifest. Reject missing, unexpected, substituted,
  malformed or corrupted rows. No selector is published during staging.
* Certify in a committed read guard. Only an immediately following writer
  on the same connection can activate. Require expected non-reused write
  number and old selector before path copying. Reject even unrelated writes
  between certification and activation; not a DBI stamp optimization.
  A reader holds one transaction, checks the selector and verifies every
  fetched payload before releasing a complete batch. Directory-only caching
  binds an exact approved root; never skip leaf verification on a cache hit.
* No pruning of shared blocks or whole-generation GC in this first profile.
  Keep all versions within an explicit publication ceiling, refuse the next
  change at the ceiling. Restart incomplete builds in a fresh namespace.
  Cover abort, interruption and recovery before and after the visibility
  point, old readers and stale edits, and reopening with the approved seal.
* At 1M evaluate THQ 5000 plus final 64/128/256, direct side and a sequential
  scan. Compare sorted batch proofs, cached immutable directory and adjacent
  versus dispersed IDs, without claiming physical I/O from logical bytes.
  Charge actual verification, scoring, sorting, cache memory and cold setup.
  Before measuring: target <3 MiB mapped values and <52 ms warm median
  for 5000 + 128 on this host (previous two full layers: 7.81 MB / 104 ms,
  different work). Report misses, tails and hardware contention. Exact row
  equality and authentication are mandatory, not performance tradeoffs.

## Implemented boundary

A private static-library component, not a deployable profile. One table per
test prefix. The singleton key is `selector`; immutable block keys start
with the 32-byte layout digest, then layer, block epoch, postorder subtree
end, level and index (five big-endian uint32 fields). Parent references
commit to the child's epoch and SHA-256 of key + payload. Layer identities
must be distinct. One or two layers, at most 2^24 slots, 1..64 rows per
leaf, fixed widths 1..4096. The externally trusted seal pins both roots
and the version. An authentic code is not evidence that the route was
complete, that current source bytes exist, or that access was granted.

`stage` streams postorder with a bounded pending batch and traversal
stack. The producer runs outside writers. `certify` takes a **copy** of
the staged seal before invoking an independent source. It reads the
committed extent, checks exact count, every path, and every ordinal. The
test mutates the caller's root from a callback; the old reference-taking
variant admitted the mutation. Publication uses a non-serializable
certificate bound to a live connection, table, selector identity and
snapshot. A competing write invalidates the certificate.

A point edit supplies all layer rows in one call. It path-copies changed
paths only and publishes both roots in the same transaction. An unchanged
layer keeps its original epoch. Stale seals, foreign transactions, writes
through a reader, retention overflow and partial multi-layer edits fail
closed. Updates require a consecutive write ID; if the provider consumes
extra IDs (including GC) this can **conservatively reject** a healthy
edit. Explicit revalidation walks the entire live tree before re-fencing.
It is not a cheap retry or permission to skip integrity checks. Cost and
frequency of these false refusals remain a promotion gate.

Reads take one caller-owned guard. Within each sorted batch of up to
65,536 distinct physical slots, shared ancestors and leaves are visited
once. The optional single-thread cache owns directory bytes verified
against one complete approved selector. Leaf checks remain unconditional.
A damaged on-disk internal page can be bypassed by its valid cached copy;
a successful selective read is not a full offline scrub. The cache limit
is payload only, not allocator or hash-table RSS.

Output growth control (2026-12-16): the physical KV budget is not an
allocation limit. Do not reserve an entire output from requested slots
before authenticating their leaves. For the 8,195-row fixture, warm the
path to slots 0 and 1, then request all 786,720 B in order. Admit just
the selector (124 B), then the selector and one 192 B leaf with its 52 B
key. Require exhaustion, exactly zero or one leaf read, no partial result
and no single C++ allocation as large as 64 KiB on either refusal. Check
every output byte on a funded retry. No change to proof or cache policy.

## Reproduction

Configure SYSTEM C++17 with `AGENT_MEMORY_ENABLE_MDBX`,
`AGENT_MEMORY_BUILD_TESTS`, `AGENT_MEMORY_BUILD_RESEARCH_TESTS`,
`AGENT_MEMORY_EXPERIMENTAL_MDBX_DIRECTORY` ON and an isolated
`AGENT_MEMORY_MDBX_CONTAINERS_SOURCE_DIR` at
`0ce676430043b8a41845fb2ea2495a1463faf8d8` (upstream #348,
qualification only). Build `agent_memory_mdbx_compact_directory_test`.
Run CTest matching `^agent_memory_mdbx_compact_directory_`. No change
to the repository dependency pin. Reopen tests use child process exit
after stage, certification, activation and point commit, not power cuts.

The optional [consumer](../../tools/compact-cascade-qualification/main.cpp)
links the resulting static archive and **only the needed scorer objects**
from separate C++17 builds of #817 (`e5933644`) and #823 (`07320ab5`).
It is not enabled by a library build. On MinGW, with include roots for
these checkouts and matching SYSTEM provider (replace placeholders):

```text
g++ -O3 -std=c++17 -DNDEBUG -DAGENT_MEMORY_HAS_MDBX=1 -Isrc -I<817>/src -I<823>/src -I<348>/include -I<prefix>/include tools/compact-cascade-qualification/main.cpp -o cascade.exe <directory>/libagent_memory.a <817build>/libagent_memory.a <823build>/libagent_memory.a <prefix>/lib/libmdbx.a -lntdll
cascade.exe <artifact-root> <fresh-db> <paired|split|packed>
python tools/compact-cascade-qualification/check.py --paired paired.csv --split split.csv --packed packed.csv
```

Capture complete stdout for each layout as UTF-8 CSV; never reuse an
existing DB. The consumer size- and hash-checks the five inputs named in
its constructor. Paired = 2/2; split = 2/8; packed = 2/8 in decreasing
frequency order trained on queries 0..31 only. Original IDs break ties.
This is a calibration packing control, not a learned routing benchmark.
Queries 32..47 use the same archived 5000 slots. One THQ4 layer (96 B)
serves filter and final; each LSQ32 side row adds 36 B. Direct scores
all 5000 without filtering. Dense scores all 1M in batches for queries
32..34. Neither duplicates the common THQ4 representation.

The timer includes query setup, guard, addressing, reads, verification,
packing, scoring, sorting and guard release. Row comparisons to the
source run outside it. Sample zero primes subsequent cache repeats;
only the second pass contributes to warm/uncached summaries. Point reads
replay 5000+128 without batching. The [checker](../../tools/compact-cascade-qualification/check.py)
requires all 275 executions per layout and equal ordered final IDs per
query and arm across layouts and modes. This component benchmark does
not charge route construction, initial code training, access, source
hydration, or production workload scheduling.

## Six 1M builds, two independently checked final scorers

**The warm 5000 → 128 target held in all six runs.** It did not hold
without a verified directory cache. The [group summaries](managed-compact-directory.receipt.csv)
include actual value bytes, the full mapped charge, setup, both layer
reads (including verification), elapsed time, logical probes, hits and
resident directory payload. Bytes are not physical disk traffic.
Single host, Intel Xeon E5-2696 v3, Windows, MinGW 15.2 Release.
D was a shared HDD. The runs were not interleaved or adjusted for
other load. Do not rank codecs by these timings.

Median elapsed ms. Points and batch are uncached at 128; prime is
the first *sequence* with cache, not sixteen empty caches. Columns
64 through direct are warm; dense is uncached. The OS page cache is
uncontrolled. Nearest-rank p95 equals the maximum for 16 requests
(three for dense); these are observations, not tail guarantees.

| Layout | Points | Batch | Prime | 64 | 128 | 256 | Direct | Dense |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| paired | 207.97 | 84.24 | 55.44 | 36.55 | 38.38 | 39.75 | 60.08 | 5508.40 |
| split | 149.46 | 63.39 | 44.35 | 29.02 | 30.61 | 31.24 | 51.66 | 2453.05 |
| packed | 200.15 | 88.66 | 56.25 | 37.84 | 37.54 | 41.03 | 74.82 | 3274.93 |
| tq1-paired | 143.64 | 58.40 | 36.89 | 24.48 | 24.77 | 26.59 | 45.25 | 3709.74 |
| tq1-split | 135.30 | 53.75 | 33.54 | 22.34 | 23.06 | 23.75 | 49.08 | 2568.29 |
| tq1-packed | 135.19 | 54.68 | 33.69 | 22.80 | 23.29 | 24.22 | 50.24 | 2636.14 |

Each staged write used at most 524,288 bytes. Certification + activation
includes the latter; activation replaces the selector, not the staged
rows. The publication transaction is small, **not** a latency bound.
File sizes are allocated extents, not a row-byte estimate.

| Layout | Batches | Stage s | Cert + activate ms | Activate ms | MiB | Warm 128 p95 ms | Warm 128 max mapped B |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| paired | 445 | 7841.68 | 9145.35 | 2513.2 | 464 | 42.7655 | 1229652 |
| split | 373 | 4103.81 | 4134.35 | 671.12 | 320 | 39.4891 | 1255044 |
| packed | 373 | 3945.47 | 5981.46 | 2012.01 | 320 | 48.8445 | 1255428 |
| tq1-paired | 499 | 3094.52 | 3981.99 | 513.451 | 464 | 27.1944 | 1236764 |
| tq1-split | 427 | 2957.29 | 3168.78 | 664.174 | 352 | 25.9824 | 1282544 |
| tq1-packed | 427 | 3914.92 | 2835.05 | 232.07 | 352 | 24.9609 | 1283428 |

The split geometry reduced the cache payload from 30,263,544 to
20,238,408 bytes (packed 20,247,336), excluding map and allocator
overhead. At 128, the split TQ1+PQ8 median charge fell from 4,596,986
to 1,275,864 B by reusing verified internal pages. The 96 × 5000
common bytes and 64 × 128 final bytes are only 488,192 B. Verification
and leaf amplification remain material: 21.25 of 23.06 median ms in
the two read calls (separate medians). Merely grouping the **final**
layer more densely saves resident directory space; warm requests can
read more bytes. Packing by the 32 training queries did not reliably
reduce lookup work. No basis here to adopt a common geometry for
canonical bindings, posting lists or routing, or to skip integrity checks.

### Independent replay and inputs

The LSQ32 rows are historical, including all 1M norms. The TQ1+PQ8
variant uses a **new** 64-byte side stream with frozen old codebooks.
[Re-encode with #830](https://github.com/LimiNode/agent-memory-cpp/blob/7223f73c/tools/agent-memory-bench/r4_match_full_rows.py)
using the admitted FP32 documents and the separate #827 encoder.
Confront all 1,000,000 common rows with their archived bytes and 135,946
distinct side rows with the separate shortlist encode. Not an assertion
of byte identity with an old full-corpus side stream. Materialization
took 268.75 s here, outside the query timer. Side SHA-256:
`bb614ddc9db3ff6a84c001a7faa139bbb9f3e9638a02f56619a3d939142bf391`.

For the second build of the consumer, add
`-DAGENT_MEMORY_QUALIFY_TQ1` and substitute #819 `7120b5ff`
for both #823 paths. Supply one extra argument after layout:
`<side-output>/side64.bin`. Give each database its own fresh path.
Run the checker as above also with `--tq1` and corresponding CSVs.
For both, use Python 3.11+, NumPy and threadpoolctl. Here BENCH points
to `tools/agent-memory-bench` at #829 `8fc7ee67`; CASCADE means
`tools/compact-cascade-qualification`. Substitute actual directories.

```text
python CASCADE/test_receipts.py
python CASCADE/inverse.py ARTIFACTS BENCH --paired paired.csv --split split.csv --packed packed.csv
python CASCADE/inverse.py ARTIFACTS BENCH --side SIDE/side64.bin --paired tq-paired.csv --split tq-split.csv --packed tq-packed.csv
```

The [inverse](../../tools/compact-cascade-qualification/inverse.py) decodes
the signed or additive residuals and checks the actual ordered top ten.
It also recomputes 8-way paths bottom-up from physical slots, including
partial last nodes and the execution order of cache insertions. The
budget charges values + 52 bytes per block read + 124 per selector
pin, including the 5,128 pins for point reads. A self-consistent
but physically impossible ledger fails this check. All **825/825**
measurements per codec matched. Six automated test cases include
reordering, bogus reuse and a consistently wrong answer.
Concatenated 67 × 10 little-endian uint32 ordinals per codec in
sorted (query, depth, dense) order, SHA-256:

- LSQ32: `99c715360715dd7c63d9794494e860f3a96ea6517c42519cb66aaae38f7ffeb4`.
- TQ1+PQ8: `aea00c71220aac7b2b37110b56949676e38d3f8a09efc6c8ce6227b8d8450220`.

### Measurement cut

The directory is from `7b1310e6`, the consumer sources are recorded
in `91d88d64`, with #348 and the previous SYSTEM libmdbx **0.14.2**.
Do not attribute the timings to the newer provider on main. The two
local directory archives had different container hashes; comparison of
all 136 object files found no differences. Run inputs and outputs
below are SHA-256 pins for the recorded evidence, not expected hashes
for a rebuild (time columns will change).

| File | SHA-256 |
| --- | --- |
| Provider archive | `e9d38389cc2d5aefb65f75d007f74edca5daac96e1b52665f2c8f8cc5d471920` |
| Provider header | `b652936f05a1a68ee0878f042fa00a2d76a15e5e98c2695b7d4caf8ee7ccab7d` |
| LSQ32 consumer | `a46155691261533a01eda307606d6fe24ccab5ab75ee92f08918e981c047a59e` |
| TQ1+PQ8 consumer | `ee1ea4845cd1543260fe00631d13a1b1da8e577d34dad22450794b0a6b62cc92` |
| paired CSV | `9c6ac968cbb5755c5d58e4f3b32b7fce3d008fecf43283628049294e475035cb` |
| split CSV | `2595de7548d9ceaaeb78e9c3e1825c1acf4b021c7a92ce9c41c896824c21106e` |
| packed CSV | `4ade12e5233a5e2c3e52cfc0cfc29557fa5cfdf81f526d87a049274b6b31d062` |
| tq1-paired CSV | `3fdbed30fa4090d6e7b84b05959c31e4f5a99d8b3fb84c486e06c14cfaa8fafd` |
| tq1-split CSV | `b7ab3de0a2a6d3e9051c9d227b3af164bb831e227efceba985873c17d751aca2` |
| tq1-packed CSV | `4c05249cc870a087a799fdccdce37f50324bee1aa6833e595d6f25ab12e40413` |

### Read-only verification with the 0.14.4 provider

This is a **functional replay** of the six closed images above. Not a
migration, writable-open test, or a new timing claim. Use a disposable
byte copy on a local disk without other writers. Hash both the closed
original and copy before and after the test. Do not copy the lock file.
A preliminary writable-open control changed the extent of a disposable
copy even though the wrong layout was rejected. That copy was discarded
from evidence. None of the originals were opened for writing.

Rebuild the consumer above with SYSTEM libmdbx `a032e40c` (0.14.4)
from main `fc77aa51`. The two Release builds used local directory +
population tree `7b87c1fd3bcbee0c98d74403ab0acc4ee4fd5192`
(#844 `2fc879d3` + #843 `e24f52bb`), managed containers #348 + #350
tree `cd364c7fccda3141be321d75757bc4ed76df672b`, and the scorer
objects (#817 `4cf469c9`, #823 `070e0d6d`, #819 `e7ef8d1b`) from
tree `6e708721ee8da26d57638b06d43797efe97e25a6`. No pin change.

```text
cascade.exe ARTIFACTS COPY LAYOUT [SIDE/side64.bin] --verify-copy IMAGE_SHA256
```

The program checks the hash **before** opening in read-only mode.
It bounds the selector lookup, requires the initial two roots, checks
the exact physical count and compares **all 2,000,000 layer rows**
with the independent inputs before starting the same 275 executions.
A selector from arbitrary storage is not a trusted approval.
Bad image hash, accidental normal open on an existing path and a wrong
layout each failed their own controls. Run the seven receipt tests,
then, from the consumer directory, call the checker with the pinned
original CSV, closed image hash and publication ID below (for the
TQ1+PQ8 build use a `tq1-` prefix in the checker, not in LAYOUT):

```python
from pathlib import Path
from check import compare_copy
report = compare_copy("split", Path("split.csv"), Path("read144-split.csv"),
                      "e1597d87364c3425f11e8be51b75d0151207de9ea05fe3f5222c40e7f8b51b6e", 378)
```

**MinGW 1,650/1,650 and MSVC 1,650/1,650** matched the previously
audited order, top ten and every logical cost including cache state;
only the three timer fields can differ. The image hashes below still
matched after close on each compiler. CSV hashes pin the replays here,
not future elapsed times.

2026-12-16 receipt check: setup and both storage calls are disjoint
within one execution. Previously 1 + 9.5 ms on the initial run and
3 + 8 ms on replay both passed with an elapsed time of 10 ms. Require
their sum not to exceed elapsed time, allowing relative rounding of
1e-5 for independently printed six-significant-digit fields. Both
counterexamples now fail. All 1,650 initial and 3,300 reopened
measurements still pass, with all 66 summaries unchanged.

| Layout | Publication | Closed image SHA-256 | MinGW CSV SHA-256 | MSVC CSV SHA-256 |
| --- | ---: | --- | --- | --- |
| split | 378 | `e1597d87364c3425f11e8be51b75d0151207de9ea05fe3f5222c40e7f8b51b6e` | `3d56ea1c859ce2cff84e95a9cc2a26314e5aa9f8a7a54158655b3a32a0ce0bb6` | `0c42b15eb5f0f65f31d2d190bb1228b2aede60a2fbf04b112f2669bfb286770d` |
| paired | 450 | `0a2a2f5e49a7d41764406c711c68195156272ee6e784706c339e507c1a48edf9` | `0c7d2820b34de95f2d7d4e696311ec81aa4feebaf20c91bb36b313e0b97cac7f` | `d923c6f71c536d50ab9ba8a7644f65a9d164d6478d7b18aca0b66613b0e946d1` |
| packed | 378 | `9e5f826030f16eeb04b63fb4552b256f39213478f98f6d2f36d519ca242fa5bc` | `14b6de8f094b89fe864f43c691151cfa7f6e1d30e646e026f2f8633036393ffa` | `082c84d1b989abf65fd2b4e4ae4f8538db8e2a4d9e8db185d8cbd920a57aad08` |
| tq1-paired | 504 | `475931f29289b22ba1462726e91b783ad103bc824d10869b807c3404a187fc05` | `41ce867427a315752aef9666ec10c65801a4e99168a0d69643c367cd6b6c30d9` | `2c7216b2cfe43919596f08f5980068949d6f4175f73380764f7acbb58efbf707` |
| tq1-split | 432 | `b2a8b4955c02473f5fa8a98478760d6da99b19e6bab89c96551890fe0c0c49fc` | `294217368a3018ce80cef8fd3b5e70aa3849a10899669cf7501d5e915acfc150` | `f4e7f652835d8dfb188a5a5461f66f0b9ccb81ebfab6b5708f21c14ddb6afc4d` |
| tq1-packed | 432 | `d3169e73521f1ac4a562aee7684248b164ae8c7db27f983a6f15d64305617a03` | `87e06b15a80d719a26b5624b4fe410ebd84f209e1bcbfc0cbaf14227b2497d83` | `220a52e2d563a3e86483acf7ce8b561e801a70f60192d5912de4e40cd9be6497` |

### 2026-12-16: maintenance on the six 1M images

The cost of a **point edit** is not the cost of making a stale
publication usable again. On a consecutive writer, changing both
representations required **15 or 16 block reads** plus the selector
check. After a gap, explicit revalidation visited **714,292 or
1,142,864 blocks**. That is a full pass over the live directory, not
over retained history. These are counts of verified *values*, not
physical IO, latency predictions or bytes of returned evidence.

[All 72 operations](managed-compact-maintenance.receipt.csv) (MinGW 15.2
and MSVC 19.44 Release, SYSTEM libmdbx 0.14.4, local #348 + #350,
tree `cd364c7f`, #817 `4cf469c9`, #823 `070e0d6d`, #819 `e7ef8d1b`).
Six fresh copies per compiler. Use the same command as the read-only
check above but replace `--verify-copy SHA256` with
`--edit-copy SHA256 ABSOLUTE_NEW_DIRECTORY`. The source must be closed.
The consumer creates a new directory, copies the image, checks the
copy's digest **before** opening it for writes, and verifies all 2M
input rows. The geometry can change on writable open. Hash the source
again after exit. Only runs with exit zero and a final `# reopened`
record count. No archived DB, defaults or provider pins are updated.

1. Revalidate the reopened copy. Replace both rows at the last physical
   slot by the rows from slot zero. This artificial substitution tests
   path copying; it is **not** a valid document update for search.
2. Commit an unrelated KV change. The next edit must fail at the writer
   fence, before any block read or write. Revalidate explicitly, then
   restore the original payloads. Check both edited rows and their
   unchanged neighbors after each edit.
3. At generation three, refuse another edit even with valid inputs.
   Close, reopen read-only and use the externally retained final seal.
   Check the first and last slots on each layer. The initial approval
   must fail even though all logical content is back to its initial value.

| Codec / grouping | Edited blocks | Edited B | Full blocks | Full B |
| --- | ---: | ---: | ---: | ---: |
| LSQ32 2/2 | 16 | 2,496 | 1,142,864 | 173,143,032 |
| LSQ32 2/8, split or packed | 15 | 2,568 | 714,292 | 157,714,440 |
| TQ1+PQ8 2/2 | 16 | 2,552 | 1,142,864 | 201,143,032 |
| TQ1+PQ8 2/8, split or packed | 15 | 2,792 | 714,292 | 185,714,440 |

Count leaves per layer by ceiling division, repeat with fanout 8,
and add one 36-byte reference per nonroot node to the leaf bytes.
For the right edge, account for the actual last child count, not eight
at every level. The selector is separate: an edit writes one block
per path level plus one selector. Revalidation writes just the selector;
previously that KV write was missing from `Work.writes`. The new
assertion failed before correction. Both builds agreed on every field
except timing. An interrupted or refused operation is not a publication.

Across all 24 successful edits, 3.07–73.84 ms; the 12 explicit post-gap
refreshes took 2.18–4.77 s. The wall clock includes the library call,
not initial certification, copying or neighbor checks. This single
pass per copy shared the HDD with the population writer. These are
neither percentiles nor a measurement of how often real workloads
encounter a gap. Do not elide the revalidation to improve this result.

Separate diagnostic only (MinGW, another LSQ32 split copy). In a
pinned reader use `inspect_environment` and `inspect_table` on
`research_compact_directory_exp1` before and after the unrelated
commit. After the first edit, snapshot / catalog / table modification
IDs were 383 / 383 / 383. After the gap they were 385 / 385 / 383
with 714,308 named entries in both cases. Opening had already given
381 / 378 / 378. These values can help explain conservative refusals.
The #350 inspection scans the catalog; the named stamp is not approval,
a comparator proof, a count of commits or a restore barrier. No
fast-forward based on this observation.

### 2026-12-16: partial reads and output allocation

The selector alone used to trigger a 786,721 B allocation on MinGW
and 786,775 B on MSVC, before a single leaf was admitted. Grow the
result from verified leaves instead. In the control above, the largest
single observed C++ allocation at zero / one funded leaves was **129 /
193 B** on MinGW and **158 / 208 B** on MSVC. The 124 B and 368 B
allowances both refused; a funded retry reproduced all 8,195 rows.
This does not cap total RAM or eliminate geometric string growth.
Calibrate the counter against an explicit reserve before testing;
exclude a dynamic MinGW runtime that did not see string allocation.
Only the MinGW test executable links its C++ runtime statically for
this probe. No allocator change in the library.

Both Release builds passed the two directory CTests and the existing
external identity copy, conversation import and durable correction
allocation-failure cases (5/5 each). Eight receipt tests passed.
Repeated the read-only procedure above at `9d9f7639` plus directory
blob `ec253474feac45cd8062a4b6aae44b702097f8f1`, SYSTEM 0.14.4,
managed tree `cd364c7f`, same scorer objects from `6e708721`. Use
the archive in the build's `lib/` subdirectory. Link MinGW with
`-O3 -lntdll`, MSVC with `/O2 /MD /EHsc /permissive- /Zc:__cplusplus`
and `ntdll.lib user32.lib advapi32.lib`. Executable SHA-256, LSQ32
then TQ1+PQ8:

* MinGW: `518dcadc918979c8dfb92b903fc115e8ddbd595d8ad85ca5f709c4b92fc0f9de`,
  `ff40043a5a49a85bac7238743157645d89beeb8f996e4f9c9c4a8bfa3e08f551`.
* MSVC: `e7828d73bbf5b1e503ee701362f89ebe4f0ae32fb03e0e13705b2c372ddf2fd7`,
  `f8f72fbf50cab0df44c7ed7bd3cb8309bcde05f707a532ba89d0022f3fff5211`.

Both builds matched **1,650/1,650** previously checked executions,
including exact non-clock costs and order. The six closed image
hashes and publication IDs are unchanged. Warm 5000 → 128, sample 1,
16 observations per cell. All medians met the same 52 ms target; the
largest mapped charge was 1,283,428 B. All uncached batch medians
were above 52 ms (52.22–69.06 ms), with maximum charges of at least
4,624,028 B. Do not infer a speedup or a tail bound: these replays
shared the machine with a separate population build on the HDD and
one warm read took 131.81 ms.

| Layout | MinGW median / max ms | MSVC median / max ms | MinGW replay SHA-256 | MSVC replay SHA-256 |
| --- | ---: | ---: | --- | --- |
| split | 28.19 / 29.31 | 30.73 / 34.23 | `f343c15f260a0eb132ce8fb4908bfa37669897d97d74e97f8ab3d50aaf2e2b13` | `03137a3a7ae261eec2ca7263852fbd94ccabe93e1359069d771b18c078b3a99f` |
| paired | 28.56 / 29.00 | 31.54 / 32.54 | `5019c3c4c05ba00d363ecd7b881c03c45ff8c022dfd004ab08eda2c196126d28` | `b13a0812f24252c3515fd594f5dcf15c1547bd62797413f3c7776e6309bbd59c` |
| packed | 28.88 / 31.94 | 31.32 / 41.46 | `54a0dbe7d421ccc1f6e424c813d5824e8a6e4541eaffd0a1539ee8068d288750` | `d850f30fea338c5a07058e4a3f4864346c4c412163d7de001501d5313114c782` |
| tq1-paired | 21.82 / 23.76 | 26.87 / 27.78 | `b00dc578fb84868b4cb8fd5f3d5a3ef71a0ed7fed209cf7dd9f6cfc9e275dd8b` | `27b670c134dfee2dfb287fe3c97e62b30340af77f5ed6b307f2c223dde876e46` |
| tq1-split | 23.57 / 24.23 | 26.35 / 27.29 | `bf1fd66b04be3ff9dcc4e34882f63317e56c74db0f5e8360ab7fea27ce866d7a` | `b10b131ac6c65211c3a321aabf398b52b42c7b9c3c74133d3414fbb77bfd7349` |
| tq1-packed | 22.80 / 27.22 | 26.62 / 131.81 | `ca7e98adb63ff24c420b08c0c830345e9c084a1d4b8dc153feb0c42fe65473e6` | `cb69822e470e5509f9fd1fae76fdabccaa9b3d064c8a9b0957754c6983d59fff` |

### Continuous-writer fence probe (optional, not a CTest gate)

2026-12-18, disabled research code at `faafa76e`, SYSTEM libmdbx 0.14.4,
managed provider tree `64f99970d3109967d44fe8dc32eb4ec5d7777e06`.
Use the reviewed provider subset, **not** a stock checkout or all of
mdbx-containers #348. Configure Release with tests, MDBX and
`AGENT_MEMORY_EXPERIMENTAL_MDBX_DIRECTORY=ON`. The two normal directory
CTests (including reopen) passed on both MSVC and MinGW. Separately:

```text
cmake --build <build> --target agent_memory_mdbx_compact_directory_test
<build>/bin/agent_memory_mdbx_compact_directory_test --writer-benchmark
<build>/bin/agent_memory_mdbx_compact_directory_test --writer-burst
<build>/bin/agent_memory_mdbx_compact_directory_test --writer-failure
```

The last command **must fail** with `injected writer failure`. Do not
convert a failed writer, a corrupt path or a backwards snapshot into a
contention sample. Only an observed forward commit gap counts. Keep
stdout and stderr separate. Each `attempt` records the zero-based trial,
writer counters before/after pin work and refresh, cold/warm ms, selector
writes (0 or 1), block reads, value bytes and refresh ms. The summary uses
nearest ranks separately for accepted and refused attempts. Empty samples
are `NA`, not zero latency or a reason to discard a run.

One owner replaces the same unrelated marker and either waits 1 ms after
each commit (paced) or does not wait (burst). Two representations, 193
slots. Each attempt reads slots 0, 7 and 192 twice on one pin. Every 16th
attempt requires two counter increments while pinned (the first might trail
an earlier commit). A counter change outside that handshake is a sample,
not proof of a particular interleaving. There is no sleep in revalidation.

| Compiler / writer | Commits in three runs | Successful publications / 128 | Longest refusal streaks |
| --- | --- | --- | --- |
| MinGW paced | 31, 31, 33 | 115, 114, 112 | 1, 1, 1 |
| MSVC paced | 33, 37, 33 | 112, 108, 112 | 1, 1, 1 |
| MinGW burst | 2445, 1908, 1721 | 0, 0, 0 | 128, 128, 128 |
| MSVC burst | 2398, 2268, 1925 | 0, 0, 0 | 128, 128, 128 |

All pinned byte checks passed, 1,884 B cold versus 760 B warm per read
(empty versus primed **interior** cache, not disk cold). Each refresh
examined 170 blocks even on a gap. All twelve runs revalidated after the
writer stopped and replaced one slot in five writes; the other layer
retained its root epoch and bytes. A forward gap stops publication, not
reading a previously approved path. **Zero successes under sustained
contention is a progress defect**, not a pass for concurrent publication.
Finite samples do not establish starvation freedom or a throughput bound.

### Matched cost and narrower-fence counterexamples

Private MSVC probe on the `cd338487` test tree with population
`6714a004` (both switches ON). 1,024 synthetic active Chunks in one scope,
fixed ordinal mapping, groups of four 32-float rows, alternating hot/cold
order, 257 windows of 128. Top ten matched an independent full sort in all
514 windows (integer-valued dot and ID tie break). Every 32nd window also
refused the same call with one byte less, before scoring. Medians in µs
and charged bytes; individual medians need not sum to the end-to-end value.

| Cache | Member checks | Directory | Fixture checks | Dot + Top-10 | Total | Member B | Directory B | Total probes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| empty | 2529.1 | 479.6 | 33.1 | 7.9 | 3094.0 | 125130 | 48828 | 532 |
| primed | 2530.5 | 383.9 | 33.2 | 8.2 | 3006.7 | 125130 | 40132 | 505 |

Of 48,828 B in the cold median, only 16,384 B are requested payload.
Extra bytes include unused leaf slots, interior blocks, keys and selector;
not all are metadata. Warm removes 26 interior reads at the median, not
member validation. In 32 forced foreign gaps, a replace stopped before
block IO, revalidation read 293 blocks (141,584 value B; median 2.20 ms),
and a fresh population audit took median 1.47 s. Three local replacements
after renewal read four blocks / 1,232 value B and wrote five rows each.
Different fixture from the 1M replay. Shared Windows HDD; do not treat as
service-level or comparison against other machines.

A **read-only** shadow check observed an unchanged named-table
`last_modification` in 128/128 snapshots during 1,382 unrelated commits.
It detected a subsequent local update. One check took median 2.9 µs in
that run; it did **not** certify or publish anything. A changed leaf
outside the requested path still allowed the unaffected path to read;
the changed path and full refresh refused. Equal transaction and table
counters in two independent stores did not imply equal populations.

For Storage review: immutable verified blocks plus a transactionally
checked complete owner/version set could avoid a full walk for unrelated
commits. This needs a non-reusable store identity, restore barrier, table
lifetime rules, every relevant dependency (including the ordinal and
source binding), and a same-writer comparison before publication. A
counter read in an earlier transaction or a cached selector cannot supply
that proof. Keep the existing fence, fail closed and hold integration.

### 2026-12-24: predeclared source-bound selector renewal

Base #844 `bf22fb04573414901238c68f3b182639e5ff2fe0`. Treat the
local three-table experiment as a control, not a publication contract.
Test one deliberately closed input set: active M0 Chunks of one scope
in the matching primary KU namespace, exact physical ordinal permutation,
immutable recipe/model, layer identities, geometry, schema, incarnation,
approved selector and all reachable blocks. No new DBI or change to
legacy activation/replace. Mutable external sources are not eligible.
Compare this closure before changing the selector in a short writer.
Reject missing inputs, reordered ordinals, stale/foreign preparation,
concurrent publication, source and block edits, wrong schema, and
restored openings. A non-input write to either watched table may
conservatively refuse. Test progress for a different DBI separately.
Record writer wait, hold including commit, full latency and effects on
the other writer. No fairness guarantee or discovery/access claim.
The population fence in #843 must still reject any unknown writer.
Product activation and migration remain on hold. Dependency pins are unchanged.

### Closed renewal profile and boundaries

`ChunkInputs::inspect` admits one managed, bytewise, M0 Original Chunk
population (V2 secondary marker, one scope, no dependent hydration). It
compares **all** active scope members against the exact distinct physical
ordinal list, then re-reads in slot order with a shared raw budget on the
same snapshot. The existing KU, projection and manifest codecs and Original
admission check verify source revision, projection revision, manifest
ownership and schema. Additionally the M0 profile checks local chunk
ordinals against contiguous source byte ranges and the count of paired
Custom references per resource. Pairwise agreement alone is insufficient:
two pairs could both use ordinal zero or swap positions. Single-part
resources need no temporary entry; multi-part chunks keep a resource ID,
span, ordinal and count until the read-side sort. This does not read or
attest the external CAS. The framed identity covers namespace, scope, immutable
recipe and model IDs, the permutation and exact visited input payloads.
Use this value for `Layout::index`. The external owner still approves the
independently certified selector, incarnation, geometry and layer identities.
The binding cannot prove how codes were trained or detect omitted external
state. No support for hot-swapping mutable artifact bytes behind the same ID.

`prepare_refresh` checks the opening and all three source DBI versions,
pins the approved selector and verifies every reachable block in a
reader. `publish_refresh` requires the caller's current immutable approval,
checks those source versions, the fourth (directory) DBI, forward snapshot
order and the exact selector before its only write. The writer never calls
a foreign callback or scans the tree. Inputs and preparation are local to
one live StorageContext; close, restore or reconnect requires discarding
all wrappers and proofs, establishing trust in the restored image and
re-inspecting. No DBI may be dropped, closed or rebound under live wrappers.
No durable freshness witness, replication or recovery from rollback to an
older consistent externally approved snapshot is inferred.

An unrelated DBI cannot by itself invalidate this comparison. Any write
to a watched DBI can cause conservative refusal, even an unrelated scope
or a restoration of identical bytes. Reinspect and obtain approval again;
there is no blind retry or guarantee of admission under continuous churn.
This does not renew a #843 scope fence, select a #855 codec, grant access,
authenticate the external CAS, change legacy activation/path copying or
replace per-result hydration. Do not mix the #843 population in this
profile: its existing whole-catalog barrier sees the selector write.

Run the additional private CTest `agent_memory_mdbx_compact_publication_test`,
then the same executable with `--import ABSOLUTE_NEW_DIRECTORY` for the
actual Raw Markdown importer (including a three-part resource), or
`--writers 32768 64` for a disposable
writer screen. Large publisher fixtures use real KU writes, projection and
manifest APIs with synthetic vectors, not learned quality or full ingestion.
One-time input admission and independent initial certification precede
renewal timing. The timer measures the writer acquisition call, then
successful hold through commit return, not internal lock instrumentation.
The other writer performs synchronous independent KV updates. The first
200000 of its durations are retained; commit counts include all.

Use `--race 512` for two publisher threads alternating launch order behind
a barrier. Exactly one renewal may win per predecessor. Win counts measure
the schedule, not queue fairness. `--grouped 512 256 7` keeps 512 Chunks
and reuses 256 per resource. Compare widths 1, 8, 64 and 256. Within one
reader, consecutive Chunks of one resource reuse a single decoded manifest.
Each reference is still charged and hashed, and the per-Chunk publication
binding and source checks run again. A different key evicts the entry.
This only reduces adjacent duplicate validation; interleaved large
manifests, copying, hashing and per-reference scans still cost work.
