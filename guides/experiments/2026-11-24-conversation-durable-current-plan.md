# Durable Conversation Current: predeclared decision screen

- Date: 2026-11-24. Status: **planned; NOT RUN**.
  Historical planning status; see the dated 2026-11-30 execution below.
- Owner: conversation storage. Context: P4-0 documentation-only, based on
  `main@77a278bef338074227efa05365e83e967334f429`.
- Contract: [physical proposal](../conversation-durable-physical-contract.md),
  [reference semantics](../conversation-reference-store.md).
- Earlier [in-memory pagination screen](2026-11-24-conversation-current-pagination.md)
  is evidence of repeated-fold amplification, not a durable serving result.

## Question and hypothesis

Can a bounded full fold meet the selected durable serving envelope, or must
P4-4 separately propose a versioned Current projection/checkpoint? Hypothesis:
full fold is the smallest conformant baseline but its repeated input decoding
will exceed the long-history pagination budget. This is a testable expectation,
not a selected production design or authorization to add a DBI.

## Fixed semantic and measurement setup

Compare full fold, materialized Current and checkpoints at 128/1024 commits
under identical canonical AMCE, source admission order, retained frontiers,
host authorization and **synchronous durable commit**. No comparison that
weakens sync, omits old frontiers or drops ambiguity is same-contract evidence.
Reference oracle is unchanged in-memory Conversation Store. Require exact
semantic parity at every tested prefix/frontier before publishing timings.

Workloads: 128, 2048 and 32768 message roots; linear chains of 1/8/64 source
changes, four sibling branches per selected root, 10% tombstone/restore roots,
20% snapshot roots, 10% late tool results. Include representation corrections
of old occurrences at generations before/between/after output pages and
unresolved results followed by late calls. Separate regimes rather than
multiply all worst cases into one inadmissible store. Use 65536 total Entry,
1024 revisions/Entry and 256 MiB canonical/map ceilings for the extended
screen; these are fixture quotas for reference-oracle feasibility, NOT supported
durable totals or implementation ceilings. Add a durable-only streaming regime
beyond 65536 rows / 256 MiB with bounded working memory; validate selected pages
against independently partitioned oracle fixtures where a whole reference store
cannot admit the history. Record rejected workloads, not fast successful reads.
Pin authored data/seed/manifest SHA before measurement. Test 1/32/128-item pages,
latest and 25%/50%/75%/100% frontiers, retained exact targets and policy refusal.

Record hardware/RAM/device/filesystem, OS, compiler/version/flags, dependency
SHAs, map geometry, flags, profile quotas, frame-size distribution and complete
command/config/seed. Keep fixture construction, admission, checkpoint build,
reopen and query timing separate. Use ten warmups and at least 100 timed full
pagination sequences per regime; report median/p95/p99 per page and sequence.
Use at least ten fresh-process reopen runs. Distinguish warm process, cold
process with warm OS cache and genuinely controlled cold-cache runs. If cache
control is unavailable mark cold-cache NOT RUN, not cold by implication.

Collect complete frame decodes/bytes, raw rows/bytes inspected, allocations,
process peak RSS, transaction duration, persisted bytes, map/file growth,
bytes written and write amplification per accepted observation/correction.
RSS high-water comparisons use independent processes. MDBX reused pages and
allocated-map size are separate from live logical bytes. Report refused reads
and zero/output/input-budget boundaries as well as successful latency.

## Decision criteria fixed before implementation

These are proposed screen thresholds, **not current product SLAs**:

- Zero semantic mismatches at all declared frontiers. Any mismatch disqualifies
  that strategy regardless of timing.
- Default read limits remain 64 items / 1 MiB output / 4096 complete-frame
  visits / 32 MiB decoded. Hard caps remain 65536 items / 262144 visits /
  256 MiB per byte budget. Internal raw scan default 32 MiB, cap 256 MiB and
  262144 rows. Zero never means unlimited. A 32768-root regime may require
  explicit extended budgets; never silently raise defaults.
- At 2048 roots / page 32: warm-page p95 <=20 ms, p99 <=50 ms;
  fresh-process first-page p95 <=100 ms; all thresholds reported on named
  hardware, not generalized to arbitrary devices.
- At 32768 roots / page 32: repeated page after first must inspect <=4096
  rows, decode <=32 MiB and have warm p95 <=50 ms. Incremental working-set
  peak above mapped file + input fixture must be <=64 MiB. Failure means no
  long-history serving claim for that strategy.
- Projection/checkpoint candidate must reduce full-pagination p95 by at least
  2x versus conformant fold in the same accepted regime, with <=2x persisted
  live bytes and <=3x written bytes per imported/corrected occurrence. Also
  report synchronous write p95; >25% regression needs an explicit owner
  trade-off, not silent adoption.

If no candidate passes, retain a bounded baseline and explicit BudgetExhausted
outcomes, report limits and propose the smallest next experiment. Do not infer
that a cache or production schema migration is mandatory from one failing run.
Any change to thresholds/workload after observing results must be dated and
reported as a new screen, not silently retuned acceptance.

## Results, limitations and next check

P4-4 now contains an internal bounded full-fold `read_current` implementation
over the existing three-DBI profile, with owning results and instance-bound
continuations. The implementation receipt
([P4-4 qualification](2026-11-27-conversation-durable-p4-4.md)) records exact
target preflight, retained Restore-content accounting, tool-call/result rows,
state-event and reference-oracle parity on the exercised fixtures, including
bounded input/output refusal. The durable 2048-root/page-32 measurements,
repeated latency/RSS counters, larger regimes, and projection/checkpoint
comparison are **NOT RUN**. These thresholds remain reviewable intent, not
product SLAs.
Limits include synthetic representativeness, hardware dependence, cache
controls, mapped-file RSS attribution and profile capacity. The next check is
the frozen 2048-root/page-32 run with counters before any long-history serving
claim or projection decision.

## 2026-11-30 execution: bounded fold and opt-in immutable cache

The original thresholds above are unchanged. Decision: **HOLD for the complete
declared serving envelope**. A cache solves repeated pagination on the tested
histories, but not the first-fold latency of the state-heavy 2048-root regime.
No persisted projection, fourth DBI, migration or threshold change was made.
P4-5 remains gated; no 65,537-admission or public-durable-profile claim follows
from these results.

### Source, environment and reproduction

- Historical baseline: `7048e76cb4984f57997dc6b7490094697b09a13a`.
- Corrected full fold: `c84cd2152b017c5aaf1257fa1b1647397e05effa`.
- Cache candidate: `b9ffaedde612636ceb97fc87e17e99aabb1b9b06`.
- Final backend/tests: `a9df2dcbb27f8c9ed71f042105b93ce2ff05cdd9`, after
  reconciling integrated #705/main `db01d79dcc24452cfe822c7eb72a91aa50e4e43f`.
  Harness and memory probe are committed at `91f686ad25b529f77567fa719e5f538ebef22cdc`.
- Flat dependencies: mdbx-containers
  `b28ce3a969ccde427e699cbb3ece74d35acc08c5`, libmdbx
  `fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f`.
- Xeon E5-2696 v3, 18 cores/36 threads, 128 GiB RAM, Samsung SSD 870 EVO
  1 TB SATA; Windows 11 Pro 10.0.26100, NTFS; GNU MinGW 15.2, `-O3`, C++17.
  Builds ran concurrently: these repeated named-host measurements are not
  an isolated-host regression SLA or portable performance promise.
- Synchronous durable commits, no writemap; map upper 256 MiB/growth 1 MiB.
  Fixture quotas and extended input budgets are explicit. Defaults are never
  silently increased; the 32768-root default-input-budget probe refuses.
- Reproducer: `tools/conversation-qualification/run_current_screen.py` and
  standalone CMake wrapper. Each formal regime uses ten warmups, 100 complete
  pagination sequences and ten fresh processes. Admission and oracle validation
  are outside query timers. Cold process means warm OS cache; controlled
  cold-cache measurements are **NOT RUN**.
- Raw commands, stdout/stderr, pre-timing manifests, fixture/executable hashes
  and database hashes: `C:/tmp/current-screen-evidence-20261130/`.
  Final runner directories are `final-a9df2dcb-{2048,2048-edit8,32768}`;
  initial supplementary matrices use `formal-cache-*`.
  Final executable SHA-256:
  `a51a5f76e98ecb79db8a9ee66bec9b0bed3fd0919c553a40f2cc1c67ab348b41`.

Example fresh standalone build (run from the checked-out P4-4 source; select
the same exact compiler and dependency SHAs rather than an arbitrary HEAD):

```sh
cmake -S tools/conversation-qualification -B .build/current-screen -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DAGENT_MEMORY_QUALIFICATION_SOURCE_DIR="$PWD" \
  -DAGENT_MEMORY_QUALIFICATION_LIBMDBX_DIR="$PWD/external/libmdbx" \
  -DAGENT_MEMORY_MDBX_CONTAINERS_SOURCE_DIR="$PWD/external/mdbx-containers" \
  -DAGENT_MEMORY_QUALIFICATION_READ_METRICS=ON \
  -DAGENT_MEMORY_QUALIFICATION_CURRENT_CACHE=ON
cmake --build .build/current-screen --target conversation-current-screen
python tools/conversation-qualification/run_current_screen.py \
  --exe .build/current-screen/conversation-current-screen \
  --database .artifacts/current-new.mdbx --roots 2048 --regime plain --create \
  --cache-mib 64 --output .artifacts/current-new-receipts \
  --source-commit "$(git rev-parse HEAD)"
```

Use the platform's actual executable location/suffix; multi-config generators
also require `--config Release`. Both the output directory and created DB must
be fresh. Add `--extended` for the declared large/state-heavy input budgets.
The separate Windows `run_current_memory.py` consumes an existing fixture and
does not generate latency evidence. For a historical v1 build, build only
`conversation-profile-probe` with that exact source tree; Current did not yet
exist there. Refusal/reopen commands are `profile-probe refuse DB` and
`profile-probe verify DB`, with the deliberately incompatible/matching binary.

### Primary latency and physical-work results

All entries are milliseconds; page size is 32. Refusals are excluded from
successful-performance evidence, not interpreted as fast successful queries.

| Strategy/workload | Warm page p95 / p99 | Full sequence p95 | Fresh open + first p95 | Repeated-page rows / complete decodes |
| --- | --- | --- | --- | --- |
| Historical full fold, 2048 plain (pilot) | 36.138 / 54.473 | 2055.75 | NOT RUN | unavailable / 2048 |
| Corrected full fold, 2048 plain | 36.478 / 53.146 | 2054.44 | NOT RUN | 6146 / 2048 |
| Final cache, 2048 plain | 0.085 / 0.146 | 5.353 | 78.429 | 2 / 0 |
| Final cache, 2048 + eight edits/root | 0.111 / 0.154 | 6.894 | **320.535 (FAIL 100 ms)** | 2 / 0 |
| Final cache, 32768 plain, explicit extended budget | 0.101 / 0.157 | 91.239 | 479.045 | 2 / 0 |

Final warm-page medians are 0.0684 / 0.0679 / 0.0707 ms for those three
candidate rows. Full-sequence median/p95/p99 is 4.6183/5.3525/6.7980 ms,
4.6026/6.8935/8.2784 ms and 78.3896/91.2388/93.2479 ms respectively; the
preserved JSON contains all individual per-process observations.

The independent initial cache run also failed the eight-edits fresh-process
gate (481.965 ms), while plain 2048 passed (37.141 ms). This failure is not a
single noisy borderline result. The cache/full-fold full-pagination improvement
at 2048 exceeds 2x, but concurrent host load prevents interpreting the ratio as
a controlled microbenchmark speedup. No 100 ms fresh-process criterion was
predeclared for 32768 roots; that result is disclosed, not relabeled a pass.

The full-fold 32768 second-page probe inspects **98,306 physical rows**, decodes
32,768 frames / 10,485,210 bytes and takes about 455 ms. It fails the repeated
row/latency gates. After that deterministic rejection, 100 full large baseline
sequences were **NOT RUN** (33 million decodes per sequence); no complete-run
baseline distribution is claimed. Materialization and checkpoint strategies
were not implemented or screened: a persisted-schema decision is not authorized.

Supplementary candidate runs had no refusals or identity/content mismatch:

| Regime | Warm page p95 | Full sequence p95 | Fresh first p95 |
| --- | --- | --- | --- |
| 128 plain / 64 edits per root / four sibling branches | 0.225 / 0.183 / 0.236 | 0.925 / 0.706 / 1.017 | 12.944 / 166.378 / 10.635 |
| 2048, 10% tombstone/Restore | 0.169 | 10.764 | 75.289 |
| 2048, 20% snapshots + 10% unresolved-result/late-call pairs | 0.151 | 9.228 | 95.950 |
| 2048, page 1 / page 128 | 0.047 / 0.370 | 62.524 / 5.478 | 47.023 / 59.381 |
| 2048, 25% / 50% / 75% frontiers | 0.074 / 0.094 / 0.123 | 1.180 / 2.768 / 5.317 | 15.710 / 27.527 / 36.968 |
| 32768, 25% / 50% / 75% frontiers | 0.082 / 0.111 / 0.110 | 20.312 / 48.420 / 65.368 | 179.956 / 286.033 / 397.332 |
| 32768, page 128 | 0.336 | 63.954 | 545.521 |

Those supplementary measurements precede the final two reviewed P2 fixes;
the three primary final runs above were repeated afterward. Long chains,
corrections between pages, pinned old frontiers after later suffixes, policy
refusals and exact retained revisions are semantic regression tests, not
unmeasured performance claims. Not every Cartesian combination was executed:
32768 roots with eight/64 edits exceeds the declared 65536-occurrence oracle
fixture quota; page-1 large-history timing, correction timing distributions,
large 64-edit distributions and the beyond-65536 streaming regime remain
**NOT RUN**. The screen is therefore not declared universally complete.

### Memory, allocations and persistence

The final 32768 warm run serves 102,400 pages: 204,800 raw rows, zero complete
decodes, 1,331,100 measured C++ `new` calls and 7,367,046,400 cumulatively
requested bytes. The last number is churn, not live heap size; native malloc,
MDBX mmap and over-aligned allocations are not covered by this counter.
Warm page transaction p95/p99 is 0.099/0.155 ms. Logical cached retained charge
is 60,992,554 bytes; process peak RSS is 111,005,696 bytes and is **not** the
incremental-memory figure.

Separate Windows resident-memory runs (`resident-memory-final-a9df2dcb`) use
ten fresh processes, a first cold fold and three full warm-cache sequences.
`VirtualQuery` plus exact mapped NT filename identifies DB regions;
`QueryWorkingSet` counts actual resident DB pages, with `QueryWorkingSetEx`
checkpoint cross-checks. Only measured DB residency and pre-query non-DB
baseline are subtracted, not the full database file or reserved map extent.
Maximum observed incremental non-DB memory is **49,377,280 bytes** cold fold
and **47,173,632 bytes** warm cache, below 64 MiB. The sampler has a maximum
9.593 ms interval: this is an observed sampled pass, not proof against a
shorter unsampled peak. Private-commit OS high-water counters are retained as
a separate sanity check. Sampling runs are not latency evidence.

The 32768 fixture contains 32,768 real synchronous admissions, 10,485,210 AMCE
bytes and a 54,525,952-byte file; process write-transfer delta is 292,576,000
bytes. Admission median/p95/p99 is 3.464/6.295/9.033 ms. File allocation, live
logical bytes, OS transfer bytes and device wear are different measures.
The cache performs no writes and does not change persisted rows; read-run DB
hashes remain unchanged. Thus persistence/write amplification of cache reads
is 1x/zero incremental writes by construction, but a paired final synchronous
write-regression/correction timing experiment is **NOT RUN**, not an asserted
25%-gate pass. Earlier Linux numeric-zero write counters were corrected to
read `/proc/self/io`; no Linux write-amplification result is claimed here.

### Cache boundary and remaining decision

Default cache capacity is zero (disabled), opt-in cap 64 MiB. One completed
immutable fold is keyed by instance/incarnation/conversation/scope/policy and
exact frontier, with fresh profile/scope checks on hits. Tokens do not own the
cache, owning pages do not alias it, and eviction falls back to the bounded
fold without skipping the original seek. Output-copy overlap and vector-growth
scratch are preflighted. Retry eligibility is attempt-local across concurrent
eviction; the reporting hook runs after transaction/mutex release.

`max_live_bytes` includes a resident cache for Current, not a global cap on
all simultaneous history/exact/write operations or the process allocator.
The cache is neither authoritative evidence nor a storage activation profile.
The failed state-heavy fresh-process gate and incomplete declared regimes
remain open. Owner direction is needed before narrowing the serving claim,
relaxing a threshold, or approving a further optimization. P4-5 is not started.

## 2026-12-01 Cold Current optimization: local improvements, HOLD retained

Baseline is the accepted corrective pass
`6dc1d5944a447d5eeee57c2a77374c63d376b406`. The earlier approximately
320-to-252 ms difference was not evidence of an algorithmic optimization:
that corrective pass changed qualification, not the serving algorithm. The
controlled comparisons below are new measurements of actual implementation
changes. No threshold, workload, physical schema or integrity check is relaxed.

### Reproduction and bounded implementation delta

The named host is `DESKTOP-R3KPOTS`, Xeon E5-2696 v3, 18 cores/36 threads,
128 GiB RAM, Samsung 870 EVO SATA SSD, Windows 11 Pro 26100/NTFS, GNU MinGW
15.2 `-O3` C++17. Dependency pins remain mdbx-containers
`b28ce3a969ccde427e699cbb3ece74d35acc08c5` and libmdbx
`fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f`. Task-owned builds and tests did
not run concurrently with these latency samples; this is not an exclusive-host
or hardware-portable SLA. Fresh process still means **warm OS cache**;
controlled cold OS-cache runs remain **NOT RUN**.

Raw evidence is preserved under
`E:/_repoz/agent-memory-cpp/.artifacts/2026-12-01-current-optimization-v1/`.
`alternating-edit8/manifest.json` binds eight frozen source commits and
executables, the host and database hash before measurement. The deterministic
2048-root/eight-edit fixture is unchanged:
`c35223ea03040163f551497f8f570c4b8aac21e0018b737aa658dd08edc10807`.
Each binary independently verifies canonical history and Current against the
unchanged authored oracle before timing. `run_current_ablations.py` rotates
candidate order across ten fresh-process samples. Raw per-process results,
oracle receipts and pre/post database hashes are retained; declined reads are
not successful latency evidence.
The [compact curated receipt](2026-12-01-current-optimization.receipt.json)
includes all ablation/formal fresh-process observations, maxima, exact source
and binary identities, raw summary hashes, work counters and memory results.

The optimized serving source is
`afdd08f35aedf2802d5315b6dff802e408bf13cf`; its frozen screen executable SHA-256
is `a47a04213eeb5548a6543a12b35623f5841ef18edfa9eb0ee61f9abe5d0f6bb7`.
Changes are private: reuse the already fetched revision value, one read-transaction
cursor, fixed-size read keys, a transaction-scoped borrowed revision frame,
copied immutable profile/table SHA prefix state, and an eight-round portable
scalar SHA compression loop. Public pages still own their contents. Owning
writer/correction paths retain their original key allocations; the fixed-array
optimization is scoped to Current. No new dependency or hardware-specific path
is added. All original digest bytes, generation checks, frontier selection,
Restore ancestry and input/live/output budgets remain required.

### Rotating cumulative ablation

All times are open plus first-page milliseconds, page 32, extended fixture
budgets and opt-in cache 64 MiB. The estimator is the existing
`sorted[floor(p*(n-1))]`, zero-based: with ten observations p95 selects the
ninth order statistic, **not** the maximum or an interpolated tail estimate.
The maximum and all individual observations are retained. The diagnostic-build
row below has its clocks disabled, as do all serving measurements.

| Cumulative candidate / source | Median | p95 | Maximum | Physical rows | C++ allocations |
|---|---:|---:|---:|---:|---:|
| Accepted baseline `6dc1d594` | 263.027 | 272.139 | 348.413 | 55,298 | 94,222 |
| Diagnostic partition only `529773e6` | 274.761 | 303.789 | 316.610 | 55,298 | 94,222 |
| Reuse fetched value `9e38fd8d` | 253.451 | 268.540 | 268.680 | 36,866 | 94,222 |
| + reused cursor `ee616323` | 247.425 | 260.432 | 279.015 | 36,866 | 94,222 |
| + fixed keys `05049910` | 240.866 | 256.872 | 318.626 | 36,866 | 38,926 |
| + borrowed frame `c99134cb` | 242.865 | 253.293 | 327.662 | 36,866 | 20,494 |
| + prehashed prefix `ab281932` | 219.536 | 236.667 | 237.019 | 36,866 | 20,494 |
| + scalar SHA `bee10c74` | 205.334 | 216.800 | 219.396 | 36,866 | 20,494 |

These are incremental cumulative ablations, not a factorial experiment or
proof of each optimization's standalone benefit against the original baseline.
Small adjacent differences overlap host variance; do not rank them by one p95.
The paired baseline-to-combination p95 reduction is approximately 20.3%, still
far short of 100 ms. Physical raw bytes fall from 17,525,646 to 9,592,485;
18,432 complete decodes / 6,513,897 AMCE bytes and all 36,864 authenticated-row
digests remain. Cumulatively requested C++ allocation bytes fall from
12,431,033 to 4,774,352. These counters do not include native malloc or MDBX
mapping allocations. Retained cache charge is unchanged at 3,795,912 bytes;
the 15,282,152-byte conservative logical live reservation is not measured RSS.
Observed edit8 process high water is approximately 47.7 MB, not incremental
non-database memory.

### Refined diagnostic attribution and digest controls

`baseline-detail/` and `final-detail/` each alternate ten profiled and ten
unprofiled fresh processes on the same verified edit8 database. The following
are **exclusive phase medians**, not a decomposition of p95 or serving-gate
latencies. The two batches ran at different times; their phase differences
are directional attribution, not an isolated causal speedup measurement.

| Diagnostic component | Baseline partition `529773e6`, ms | Final `afdd08f3`, ms |
|---|---:|---:|
| SHA digest computation | 99.505 | 67.528 |
| Cursor create/destroy | 5.729 | 0.003 |
| SET_RANGE/PREV work | 17.843 | 16.530 |
| Duplicate revision get | 8.145 | 0 |
| Generation lookup | 33.086 | 29.056 |
| Physical framing | 5.189 | 5.021 |
| Revision framing | 3.958 | 1.398 |
| Owning intermediate frame copy | 4.182 | 0 |
| Generation validation | 5.900 | 4.806 |
| Other row validation / lookup | 13.070 / 8.856 | 6.400 / 3.172 |
| AMCE decode | 45.625 | 39.708 |
| Fold | 27.695 | 21.444 |
| Cache promotion / output | 1.951 / 0.092 | 1.746 / 0.083 |

Both profiles authenticate 36,864 digests / 11,988,201 **logical preimage
bytes**, including prehashed prefixes. That byte count is not actual SHA
update input or compressed blocks. Disabled serving runs have zero phase
clock reads. The final paired unprofiled/profiler p95 values are
195.820/212.572 ms; neither supersedes the separate formal screen below.

The standalone `conversation-digest-probe` samples 128 actual Events rows
and 128 actual source keys from that database, 100 repetitions per fresh
process, ten processes. Median full/prefix physical-value unwrap cost is
35.604/30.829 ms per 12,800 operations; direct `source_digest` is 9.207 ms per
12,800 keys (10,674 logical source-key bytes per repetition). Value unwrap
includes framing as well as digest; the phase hook above isolates hashing.
The probe always measures full then prefix then source, so this is a fixed-order
component diagnostic, not randomized serving evidence. Native x86 CPUID reports
**no SHA instructions** on this host. No hardware acceleration is implemented.
Database hashes remain unchanged. Known-answer, binary/block-boundary,
incremental, copied-state, repeated-finish and stored-byte/corruption tests
remain mandatory for the portable scalar change.

AMCE decoding and fold still matter, but these measurements do not identify a
specific metadata/container allocation change that justifies a second state
implementation. No dense-ID allocation or alternative semantic fold was added.

### Formal candidate screen on the frozen optimized binary

Each of these thirteen regimes uses ten warmups, 100 full timed pagination
sequences and ten fresh processes, with independent outside-timer oracle
verification before measurement. All completed without refusals or semantic
mismatch and preserved their database hashes. Cache is explicitly 64 MiB;
default remains zero. Fixture/input budgets are explicitly extended, not
silently changed library defaults. All times below are milliseconds.

| Regime / page / frontier | First p95 | First max | Warm page p95 / p99 | Full sequence p95 |
|---|---:|---:|---:|---:|
| 2048 plain / 32 / latest | 30.024 | 30.586 | 0.089 / 0.152 | 5.476 |
| 2048 edit8 / 32 / latest | **206.494** | 209.275 | 0.094 / 0.150 | 5.846 |
| 32768 plain / 32 / latest | 392.042 | 399.779 | 0.102 / 0.168 | 89.242 |
| 2048 tombstone/Restore / 32 / latest | 41.170 | 51.966 | 0.082 / 0.143 | 5.195 |
| 2048 snapshot/late-tool mixed / 32 / latest | 37.178 | 37.286 | 0.086 / 0.152 | 5.505 |
| 128 sibling branches / 32 / latest | 9.611 | 9.888 | 0.303 / 0.341 | 1.409 |
| 128 edit64 / 32 / latest | 100.716 | 106.712 | 0.135 / 0.224 | 0.522 |
| 128 plain / 32 / latest | 9.467 | 9.865 | 0.201 / 0.228 | 0.952 |
| 2048 edit8 / 1 / latest | 199.460 | 200.722 | 0.035 / 0.049 | 52.219 |
| 2048 edit8 / 128 / latest | 189.864 | 191.249 | 0.202 / 0.343 | 3.266 |
| 2048 edit8 / 32 / generation 4608 | 99.679 | 100.500 | 0.153 / 0.182 | 9.623 |
| 2048 edit8 / 32 / generation 9216 | 96.722 | 98.550 | 0.084 / 0.106 | 4.585 |
| 2048 edit8 / 32 / generation 13824 | 145.252 | 147.372 | 0.094 / 0.145 | 4.749 |

The original **2048-root/page-32 first-page 100 ms p95 gate still fails**.
No 100 ms first-page criterion was predeclared for 128 or 32768 roots, so
their results are disclosed rather than assigned that gate. Every repeated
page inspects at most two physical rows and performs zero complete decodes;
the 32768-root repeated work/latency gates pass on this host. Its warm process
high-water RSS is 111,009,792 bytes, not incremental working-set memory.
Sequential regime timings do not establish monotonic frontier costs: the
25% batch in particular has visible host variance. All ten observations and
the maxima are retained, including the slow observations selected out by the
pre-existing p95 estimator.

These runs are not the full Cartesian workload specification. Larger edited
histories beyond the authored oracle quota, all page/frontier combinations,
correction timing distributions, paired synchronous write/correction
regression, controlled cold OS cache and the beyond-65536 streaming/P4-5
regime remain **NOT RUN**. Read-only optimizations do not alter stored rows or
issue writes, but that is not a measured pass of the 25% synchronous-write
regression gate.

Separate resident-memory sampling uses ten fresh processes per database,
one cold fold and three warm-cache sequences. Exact-file resident mapped
pages and the pre-query non-database baseline are subtracted, not the file
size or reserved map. Maximum observed incremental non-DB cold/warm memory
is 5,632,000/4,517,888 bytes for edit8 and 49,369,088/46,465,024 bytes for
32768 plain, all below 64 MiB. Maximum sampling gaps are 3.165/4.452 ms.
These are observed sampled passes, **not proof against shorter unsampled
peaks**, and are not latency measurements. Databases remain byte-identical.

### 2026-12-02 sanitizer corrective qualification

Documentation-only main `6f1ec3916c4ff124802a8577fd30ed2a7c7bc566`
(Memorilla integration) is merged into this candidate without runtime changes.
The serving HOLD and frozen 100 ms threshold remain unchanged. The separate
projection experiment does not enter this three-DBI candidate.

The CanonicalFlatStorage timeout was investigated with **three alternating
old/new SHA pairs**, identical Debug compiler/instrumentation, libmdbx native
`ENABLE_ASAN=ON` / `ENABLE_UBSAN=ON`, authored fixtures and test object. A
pre-optimization SHA object from `6dc1d594` was linked ahead of the same static
library; the optimized arm used that library's SHA object. All six processes
completed without sanitizer diagnostics. Exact samples and input/binary hashes
are retained in [`2026-12-02-current-sanitizer.receipt.json`](2026-12-02-current-sanitizer.receipt.json).

| Debug ASan/UBSan phase | Old SHA median | Optimized SHA median |
| --- | ---: | ---: |
| Complete original test | 57530.185 ms | 61951.789 ms |
| Oversized-boundary phase | 56648.2 ms | 61057.2 ms |

This is an observed **7.7% Debug regression**, not a no-regression claim. The
old arm also reaches/exceeds the 60-second timeout (maximum 60979.297 ms), so
the timeout cannot be attributed solely to the new SHA. The accepted Release
gain is separate evidence. Other phases take hundreds/tens of milliseconds.
No additional scalar optimization is introduced to hide this result.

Four top-level scenarios would still leave the combined oversized phase above
60 seconds. It is therefore split into **five** independent CTest processes:
history, concurrency, oversized-create, oversized-edit and corruption. The
two expensive cases retain their original sizes, legal inner-codec assertion,
preflight rejection, zero-write checks, immutable history/mapping checks,
reopen and valid recovery. Each keeps **TIMEOUT 60**. The binary's default
`all`/`oversized` modes still execute the original combined assertions.

After rebuilding **all** configured sanitizer targets, complete CTest is
**123/123 PASS, 486.63 s**, against implementation/test commit
`f2a9379edf2f93fd57208f9ed34ded73bd089558`. The former single test becomes
five (119 - 1 + 5 = 123). Oversized-create/edit take 39.10/20.91 seconds in
the complete run. The split MSVC Release target is rebuilt and passes **5/5,
5.99 s**. The seven Python runner controls pass. Full Release suites and
installed/relocated consumers are **not rerun in this test-registration-only
delta**; their earlier exact-head receipts remain historical, not new results.

Raw evidence is retained under
`.artifacts/2026-12-02-current-projection-screen/`: `flat-sanitizer-compare.log`,
`flat-split-ctest.log`, `asan-complete-ctest.log`, and `msvc-flat-split.log`.
The initial unaligned-access failure and the configured 118/119 timeout receipts
under `.artifacts/2026-12-01-current-optimization-v1/` remain unchanged.
No alignment suppression or timeout increase was used. This qualification uses
libmdbx's **native sanitizer-safe unaligned-access path**, not a claim that its
uninstrumented production fast paths were all exercised by ASan/UBSan.

### Smallest proposed next experiment, not an adopted storage design

Local improvements retain the full-fold asymptotic cost: the edit8 first page
still authenticates 36,866 physical visits and decodes 18,432 frames before
returning 32 messages. A versioned checkpoint/materialization experiment is
therefore worth owner consideration, but is **not implemented or approved**.
The frozen 100 ms gate is not reinterpreted as a warm-cache-only requirement.

A minimal candidate would be a discardable, versioned derived Current fold
bound to profile/incarnation/conversation/scope/policy, an exact generation
frontier, selected historical revisions and a fold-algorithm version. Retain
exact content references, chain membership, ambiguity, tombstone,
edit-after-tombstone and Restore semantics. Source occurrences are ordered by
EntryId, while representation corrections change selected revisions by
generation; a blindly appended suffix is not correct. Initially invalidate
and rebuild on an affected correction rather than inventing incremental
correction semantics. Old pinned frontiers need their own validated inputs or
the existing bounded fallback; never silently use the latest checkpoint.

The unresolved integrity boundary is substantive: a checkpoint digest alone
does not prove the still-retained canonical history has not been corrupted.
Qualification must specify what original rows are checked on every read,
what trusted validation receipt (if any) permits reuse, how later corruption
is detected, and when serving must fall back/refuse. Include tampered historic
AMCE, generation and provenance inputs. Merely skipping original checks is not
a same-contract speedup. If full reauthentication is still required, measure
its lower bound before claiming checkpoint viability.

Use the already frozen fold baseline, the same history/frontiers/authorization,
and the existing 2x pagination, 2x live persistence, 3x written-byte, synchronous
write and 64 MiB working-set gates. Measure checkpoint construction,
invalidation/rebuild, reads, corruption checks, rollback/reopen and concurrent
admission separately. A fourth DBI, persisted grammar/profile, migration or
production adoption requires a separate explicit owner decision. Reducing the
18,432 decodes is a hypothesis, not proof that this host will meet 100 ms.

### 2026-12-16 — first-page attribution and bounded replay (research only)

**HOLD.** On `906923e8870083828b3739e4f6640633530f7d3e` (tree
`78debe120717c6d8cbcd803847eb628dc9420b9a`, bundled libmdbx v0.14.4,
containers `b28ce3a9`) the 100 ms edit8 first-page gate still fails.
Materializing 32 results is cheap; rebuilding and authenticating the
inputs is not. Reducing the suffix helps **only with a usable prefix**.
No new DBI, checkpoint on disk, trust policy, production reference to MDBX,
profile, defaults, or release decision. This is not a new serving mode.

#### Method and observations

WSL Ubuntu, Xeon E5-2696 v3, GCC 15.2 C++17 Release. Authored single
conversation, 32 items, extended read limits, opt-in 64 MiB Current cache
on the reference path. Fresh process per trial, warm OS cache, no drop of
filesystem caches. Open means store initialization inside the process,
not process launch. Each fixture was checked against the existing oracle
at four frontiers, with the same data-file SHA-256 before/after. Clock
probes off for the baseline, 30 rotating trials per arm. Times in ms;
p95 is sorted index floor(0.95 × (N−1)), computed on each complete trial
before aggregation, **not** by summing component percentiles.

| Fixture | Physical visits | AMCE decodes | Open p95 | First read p95 | Open + first p95 |
|---|---:|---:|---:|---:|---:|
| 256 × 8 edits | 4,610 | 2,304 | 7.04 | 20.02 | 25.78 |
| 2,048 × 8 edits | 36,866 | 18,432 | 7.23 | 174.89 | **180.87** |
| 8,192 plain | 16,386 | 8,192 | 6.51 | 79.13 | 84.82 |
| 32,768 plain | 65,538 | 32,768 | 6.41 | 324.32 | **329.79** |
| 2,048 mixed | 4,918 | 2,458 | 6.99 | 22.60 | 30.86 |

For 2,048 × 8, even the minimum open + first is 149.78; nearest-rank
p95 is 181.46. The warm repeat is 0.112 p95. A separate 40-sample
CPU-affinity control also misses (202.77 open + first, 231.88 without
cache, 192.04 open + first 64-page walk, 3.85 warm walk). Independent
arms are noisy, not nested clocks. The 32,768-root run is a scale control,
not a new gate. No cross-host speedup claim.

The following **medians** are from a different, instrumented run (20
trials). Exclusive scopes with nested work removed; instrumentation costs
time. These are not additive p95s. The archive diagnostic patch splits
snapshot, ordered insertion, chain walking and revision rewinds out of
existing private phase counters; it is not part of the production tree.

| Scope (ms) | 2,048 × 8 | 32,768 plain |
|---|---:|---:|
| Open / acquire snapshot | 5.902 / 0.0012 | 6.012 / 0.0013 |
| Cursor seek / generation lookup / remaining row lookup | 17.48 / 12.82 / 2.08 | 33.92 / 23.21 / 3.64 |
| Digest | 68.63 | 120.93 |
| Physical / revision framing | 2.65 / 0.75 | 4.97 / 1.29 |
| Generation / other row validation | 4.15 / 3.50 | 7.39 / 6.20 |
| Frame decoding | 32.23 | 55.95 |
| Chain resolution / remaining fold | 11.59 / 5.53 | 0 / 16.79 |
| Ordered insertions, roots / events | 2.28 / 7.98 | 39.82 / 12.06 |
| Cache promotion / output | 1.60 / 0.057 | 7.48 / 0.104 |

There is no final full sort: order is paid during insertion. At edit8,
two physical visits per entry plus two metadata visits yield 9,592,485
raw bytes and 36,864 digest calls. The table's edit8 workload has source
edits, **not** representation corrections. On a private copy after 32
edits and 32 corrections, historical reads at 18,433 / 18,465 / 18,497
rewound 32 / 16 / 0 revisions. Additional revision gets took 0.032 /
0.019 / 0 ms; framing, hash and decode costs stay in their own buckets.

#### Bounded replay falsification test

The private `conversation-current-interval` target replays the **existing**
generation → exact revision records. One RAM prefix (algorithm version 1)
retains event membership, ordered roots and exact retained references.
Bind it to the store lifetime, incarnation, single authored stream/scope,
policy and native snapshot. Reject an unknown write, a future or wrong
prefix, or more than 64 changes. Replay a sparse overlay, not a copy of
the prefix. The disposable probe compares pages; it does not mint public
continuations. No trust after reopen.

Separate interleaved comparison, 30 fresh runs per fixture and distance
(0, 8, 64). Within each interval process the order is build + page,
reuse, then rebuild-and-compare + page. The latter two **exclude** open
and the original build. They benefit from warm memory. Below, p95 at
distance 64, in ms, with a contemporary full-fold comparator.

| Fixture | Reference open + first | Open + prefix + page | Reuse + tail + page | Revalidate prefix + tail + page |
|---|---:|---:|---:|---:|
| 256 × 8 | 27.33 | 27.03 | 1.175 | 18.93 |
| 2,048 × 8 | 166.82 | 162.44 | 1.193 | 168.49 |
| 8,192 plain | 83.94 | 73.82 | 0.881 | 65.74 |
| 32,768 plain | 352.37 | 276.40 | 0.898 | 272.56 |
| 2,048 mixed | 29.71 | 28.63 | 0.833 | 20.18 |

For 2,048 × 8, reuse costs 130 / 146 / 258 row visits as distance
increases. The audited arm uses 36,995 at all three distances. The
ready-prefix result is **not** a strict speedup. Injecting a missing or
changed off-page historical row leaves selected reads blind to it;
replaying and comparing the journal catches it. Both detect damaged
selected inputs. The audit covers expected generations and revisions,
not a complete physical database or independent verification of every
source witness. The two paths are not interchangeable.

- Compared every page at prefix / midpoint / tip with the durable reader
  on all five fixtures. Eight small oracle frontiers include exact
  Restore across a correction, branching, tombstone, edit after tombstone,
  corrected history at construction, pinned continuation, and rejection
  of wrong version/incarnation/policy, lost root and stale inputs.
- On closed disposable copies, alternated 32 edits and 32 corrections per
  scale, checking the first page after each commit, final journal audit,
  and original pinned second page. Single writer, pre-reserved space,
  contiguous observed snapshot only. Post-commit RAM maintenance touches
  4 / 6 rows, p95 0.092 / 0.142 ms (2,048 × 8), 0.113 / 0.082 ms
  (32,768). **Including** synchronous write: 40.46 / 13.71 and
  58.77 / 7.18 ms respectively. No crash-atomic publication is implied.
- Archive-only negative control: after checking an identical snapshot,
  byte-compare a framed RAM image of all three tables, then serve the
  suffix. Twenty fresh trials: 26.24 / 47.97 ms p95 with an image, but
  481.59 / 903.62 ms including open, construction and first page.
  Prefix + image vector capacities 21,391,566 / 38,032,048 bytes, **not**
  RSS. Three changed offsets and truncation were refused on each of four
  fixtures. This remains a linear scan; it is not a trusted persisted root.

The narrower question is answered: maintaining a small suffix is cheap
under these conditions, but building or revalidating the prefix still
misses. Do not silently relax the integrity contract. A persisted index,
multiwriter publication, crash/reopen recovery, cross-stream use, physical
write amplification and production memory qualification of such an
index are **NOT RUN**. They require a separate design decision. No
migration, sync enablement or deployment.

#### Reproduction

Probe and runners: `9290618ffebb3b2cfe07d36af697705c0a06c15d` under
`tools/conversation-qualification/`. Use the separate Release CMake project
with the above immutable source and its flat libmdbx checkout, BUNDLED
mode and all three private qualification switches enabled. Build
`conversation-current-screen`, `conversation-current-phase-probe` and
`conversation-current-interval` explicitly. In a **fresh disposable Linux
directory**, link the three executables as `screen`, `phases` and `interval`
respectively. With `Q` the absolute path to the qualification tools:

```sh
python3 -B "$Q/measure_current.py" --build --trials 30
python3 -B "$Q/run_interval.py" --trials 30 --history 10
python3 -B "$Q/analyze_current.py" baseline.jsonl 30
python3 -B "$Q/analyze_interval.py"
```

Local review bundle `2026-12-16-integration-pair` contains exact compilation
commands, extra instrumentation, controls and raw JSONL. These SHA-256
values identify the original **measurements**, not expected new timings:

```text
002a43176c604b2b131da263f6189a95e57fd42ed1e9f29e7872b206f039ac01  baseline.jsonl
65c0442cc1d027b603d62ffd2b43e11007a36c0950ec3e814ef4f38227a89d7a  interval.jsonl
94b2a553032ab026bc1de6c180868da6e5891911c83afc776ff75f3a261e893d  deep.jsonl
416a072bfb6ee82f742273e4493a63c9954c40c1c27278d6be8fe04db9ad4269  affinity.jsonl
e39946def65d39f6cf1a9c7f68a55484a3dbb3d8f55262f5783c97eb2d20904f  mirror.jsonl
```

### 2026-12-16 — full-path parallel verification, budgets and recovery (HOLD)

**Question.** Does the 83.36 ms journal result extend to real Current,
including store open, all required revisions, ordered state transitions,
a 32-message page, continuation and cache population? Can the ordinary
4,096-visit budget make progress, and what is required above 32,768 roots?
The intended screen is the original 100 ms p95, not just faster hashes.

**Method.** Local research overlay over #847 `aed19ff6`, unmodified #831
`1a10e8e9` library (tree of main `906923e8`), libmdbx `a032e40c`, containers `b28ce3a9`. Ubuntu WSL2
Linux 6.18, Xeon E5-2696 v3 (36 logical CPUs), 62 GiB guest RAM, GCC 15.2
C++17 Release, synthetic single conversation, durable sync, no writemap.
Warm OS cache, fresh processes, no process launch cost, no live backups.
Controlled cold filesystem cache **NOT RUN**. See [commands and
constraints](../../tools/conversation-qualification/FULL_PATH.md).
Only the opt-in executables use private generated reader copies: A checks
physical rows in batches of 1,024; B uses batches of 512 and additionally
decodes bounded small AMCE frames. One lane includes the owner; workers
never call MDBX. Both change traversal as well as concurrency. Historical
or corrected input and insufficient budgets take the original serial path.

The original 100-trial **journal-only** p95 for serial / 4 / 8 was
216.37 / 95.29 / 83.36 ms at 2,048 × 8, 371.36 / 126.43 / 104.72 ms at
32,768. Its probe and rerun scripts are now included. It is not a
full Current comparator. Below: all trial-level open + first sums in ms,
p95 at floor(0.95 × (N−1)), rotated trials with A/B order alternated.
Same closed fixtures and control binary; only the experiment binary changed.

| Roots | Variant | Serial | 1 | 2 | 4 | 8 | >100 ms at 8 |
|---|---|---:|---:|---:|---:|---:|---:|
| 2,048 × 8 | A | 213.13 | 184.80 | 156.04 | 141.06 | 138.78 | 30/100 |
| 32,768 | A | 377.06 | 320.47 | 277.04 | 240.64 | 239.96 | 100/100 |
| 65,536¹ | A | 659.54 | 541.11 | 453.27 | 378.58 | 374.68 | 10/10 |
| 131,072¹ | A | 1362.86 | 1064.39 | 877.04 | 783.11 | 745.53 | 10/10 |
| 2,048 × 8 | B | 213.23 | 199.29 | 150.04 | 123.33 | 118.07 | 25/100 |
| 32,768 | B | 381.81 | 343.17 | 264.84 | 215.10 | 201.67 | 100/100 |
| 65,536¹ | B | 655.37 | 574.42 | 424.95 | 330.51 | 304.82 | 10/10 |
| 131,072¹ | B | 1339.59 | 1105.07 | 814.78 | 680.62 | 607.53 | 10/10 |

¹ Separate scale mode: serial = original fold with experimental ceilings.
Ten processes per cell here are **diagnostic**, not a stable tail claim.
Other cells: 100 independent processes each. No timing-arm refusals;
separate limit tests below. Do not equate p95 with success frequency:
B4 exceeded 100 ms 23/100 times at 2,048 × 8, B8 25/100.

B8, full path. Wall and process CPU are separate p95 values, not additive.
First walk includes open; then a separate process per arm discards ten
walks and measures 100 complete warm walks. Warm page pools page calls.

| Roots | Read ms | First CPU ms | First walk ms | Warm page ms | Warm walk ms | Max RSS KiB | Sampled anon KiB |
|---|---:|---:|---:|---:|---:|---:|---:|
| 2,048 × 8 | 68.35 | 183.30 | 121.57 | 0.068 | 3.54 | 45076 | 6180 |
| 32,768 | 160.53 | 386.06 | 264.46 | 0.081 | 62.35 | 105296 | 48404 |
| 65,536 | 297.33 | 690.55 | 433.74 | 0.082 | 127.40 | 206188 | 96332 |
| 131,072 | 598.88 | 1345.01 | 865.63 | 0.089 | 281.24 | 408220 | 191472 |

Process RSS includes mapped files. Anonymous samples are from a different
untimed process (nominal 2 ms), not an upper bound or proof of the 64 MiB
incremental limit. The instrumented logical peak for B8 at 32,768 was
97,438,273 bytes. CPU p95 at 2,048 × 8 rose from 170.19 ms in B's serial
control to 183.30 ms. A warm hit takes two context rows and zero decodes,
not another history audit.

**Why open matters.** A separate 100 opens per ordinary corpus traced the
tail into `mdbx_env_open` (53.54 / 53.59 ms p95), including synchronous
lock-region initialization (`msync` 50.85 / 50.75 ms). A different 30
pairs per corpus alternated solitary open with a separate idle process
already holding the environment. The wrapped open had one `msync` and
one `fsync` alone, neither with a peer. In unwrapped B8 sample processes,
open + first changed from 114.71 to 69.62 ms at 2,048 × 8 and 201.53
to 153.88 ms at 32,768. This WSL observation does not justify changing
durability, keeping an idle process or replacing the solitary-open gate.

#### Budgets, integrity and short transactions

- Reproduced all 24 budget and 52 retry CSV cases from the independent
  review. With default limits (page size explicitly 32), the initial call
  and ten unchanged retries each returned `BudgetExhausted`, zero items and
  8,196 physical visits. The token pins the frontier/output seek; it is
  not a serialized partial fold. Raising just the visit limit to 18,432
  or 32,768 sufficed on the two ordinary corpora. Without a cache the
  next page needs 36,866 / 65,538 rows again. Increasing lanes alone
  cannot change these counts. No refusal counted as successful service.
- Ordinary timed arms request 262,144 visits, 256 MiB raw, decoded and live limits
  and 64 MiB opt-in cache. Separate large fixtures use a 512 MiB map,
  quotas of 131,072 entries and mappings (ordinary: 256 MiB, 65,536),
  not an upgrade of existing stores. Increasing visits alone stops at
  55,026 entries with the normal live limit. At 65,536 the extended fold
  fits but the 64 MiB cache misses even on page two. At 131,072 even
  the maximum legal limits stop after 131,071 entries: 262,144 physical
  visits vs 262,146 required. The private scale mode uses the existing
  512 MiB live ceiling and explicitly permits 262,146 rows and 256 MiB
  cache. A 262,145-row test failed. Measured cache charges: 122,039,338
  and 244,288,271 bytes; one byte less forces a full second scan.
  No defaults, production validators or on-disk formats changed.
- Per variant: 2,816 ordinary oracle pages plus independent checks of
  every authored message over five paths (1,088 ordinary + 6,144 large
  pages per path). The large check is not a full in-memory oracle.
  Separate controls cover historical pins, corrected state, exact retained
  content, branches, edit after tombstone, token owner, policy and eviction.
  On 20 damage/deletion controls per variant, a populated cache skipped
  off-page damage as expected; eviction, a second miss and reopen refused.
  Ninety-six RAM tree proofs bound selected leaves. A valid path does
  **not** check unread sibling bytes. No persistent trust anchor tested.
- Re-ran post-commit RAM maintenance on closed fixture copies. Alternating
  32 edits and 32 Corrections per size touched 4 / 6 rows per update.
  Update-only p95 was 0.129 / 0.103 and 0.083 / 0.083 ms respectively;
  including synchronous write, 60.88 / 55.24 and 63.06 / 56.23 ms.
  The first writes took 1,406 and 1,775 ms. These are not a controlled
  paired write-amplification comparison. Three real process exits (before
  commit, after commit, after updating RAM) recovered generations
  100 / 101 / 101. Retrying Restore finished at 101, retaining revision
  one despite Correction. Unseen gaps forced a rebuild. No power-loss
  simulation, persisted index or atomic checkpoint publication.
- A separate build split a pinned, uncorrected snapshot into 5 / 8 jobs
  of up to 4,096 decodes, then one output job; a missing tail refused
  publication. Accumulated work is still linear, and a single long reader
  can retain old pages.
  A second control closed every job's transaction and checked the native
  snapshot ID again before extending or serving any state. The clean
  builds visited 36,875 / 65,553 rows before output. A write between jobs
  invalidated both incomplete and previously finished state. Rebuilding
  from zero preserved four frontiers per database through Correction,
  Tombstone and exact Restore. The controls check actual totals after
  each synthetic job, not arbitrary preflight byte bounds. Frequent
  writes can prevent completion. Neither probe changes public tokens.

#### Concurrency and open questions

Four callers shared one instance, with 0 or 64 MiB cache, with or without
one extra synchronous append, ten trials per cell per variant (800 processes,
3,200 first reads). Each continuation was checked after all threads joined;
the new root had to be absent on the old frontier and present on the new.
Old-snapshot reads spanning the writer acknowledgement: 33/800 A and
49/800 B. Simultaneous launch does not imply overlapping the commit.
Timing below starts at a barrier **after** store open, not at process
startup. B8, no writer, p95 four-caller wall / aggregate process CPU:

| Roots | Cache MiB | Wall ms | CPU ms | Max RSS KiB | Hits / 40 |
|---|---:|---:|---:|---:|---:|
| 2,048 × 8 | 0 | 85.44 | 1,005.81 | 61,168 | 0 |
| 2,048 × 8 | 64 | 70.34 | 173.04 | 44,776 | 30 |
| 32,768 | 0 | 303.49 | 2,721.36 | 245,372 | 0 |
| 32,768 | 64 | 182.18 | 380.55 | 105,172 | 30 |

This exercises up to 32 simultaneous lanes, **not** a process-wide
CPU or memory governor. The writer arms use disposable closed copies,
never live backups. First synchronous writes on those copies have long
tails and must not be extrapolated to a steady-state rate.
In 40 extra B8 pairs (10 per corpus and cache setting), only the new
synthetic copy was optionally synchronized **before** store open. The
first writer's p95 shifted from 1,118–1,746 ms to 4.23–4.39 ms, but the
extra file sync itself took 1,098–1,723 ms. The full process did not
get faster. Old pins spanning the acknowledgement rose from 14/160
to 100/160; 60/160 post-sync readers saw the new version. No production
flag was changed.

ASan/UBSan controls passed for both variants. **TSan remains open**:
six unsuppressed B4 rechecks reported in libmdbx; the original serial
fold with multiple callers also produced a signal. Provider-only
readers reproduce reader-slot reports. With serialized transaction
boundaries, simultaneous first cursor use reported table setup in
10/10 trials, versus none in 30 pre-read, serial or no-cursor controls.
Direct builds of the provider alone reproduced the same two signal
families on both v0.14.4 and v0.13.12. This is not unique to the new
provider pin. GCC warns about fences. Isolated worker tests were clean.
Neither proven corruption nor a confirmed false positive follows.

**Decision:** retain HOLD. No candidate meets the fresh first-page
target. The ordinary budget cannot serve either long history, and
increasing parallelism does not change the scan count. First resolve
the provider diagnostics. Then compare coalesced, process-budgeted
prefix builds with explicit cancellation, invalidation and restart
limits; retain strict reconstruction and test active writers, multiple
streams and variable frame sizes. An index with different verification
coverage requires a separate integrity decision. No migration, sync
enablement or production checkpoint.

Raw evidence: local review packet `2026-12-16-current-fullpath-v1`,
`proof/qual-v2` (A), `proof/qual-amce` (B), `proof/settled`,
`proof/snapshots`, `proof/provider-named`, `checks/`, `results.json`.
Exact tool trees before the note: A `65922395ca0f6d5d2dbb71445f6e70d41d051e57`,
B `a99b088967e837e69e2c5a8a1522315d4b6191ee`. Trial log SHA-256:

```text
b7cfd343c50aa1f8e5816f99810dd613d409312d3de7d016dbe5c5140ecd12e0  proof/qual-v2/time.jsonl
a94cd0e0a61929d92ba3253a1da8b182fcc0d30ba574ebe801a7bda4f7adb5ff  proof/qual-v2/time-large.jsonl
c240a3d621fdf9a1c1917252d0b6cf47b8a0a89dd092c6454853906d51d3be4e  proof/qual-v2/races.jsonl
d7bed791c0850f76c908b2413de099952cdb491612be8dbf4c867581ee85390b  proof/qual-amce/time.jsonl
792605efd1580197a42938f48747e5059ec3a2172343af4977a18125e5f1af22  proof/qual-amce/time-large.jsonl
01ae3f4c9e6e4d05a94e1cb010261828b32476c2625963c3d44f6f996cf74e17  proof/qual-amce/races.jsonl
b9f8aaa66d2a943502412ce9765b2a4795882f04a1e556a8ee7fb9a3edb153b7  proof/qual-v2/maintain.jsonl
00bbeef1b9dc366252d7ab958c488abadb47aa6d10d4eb17f9881c91bd11a980  proof/settled/runs.jsonl
```
