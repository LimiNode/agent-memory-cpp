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

## 2026-12-02 isolated projection decision experiment

Owner authorization now permits isolated prototypes, not adoption. Baseline is
`738f740f4769a85f734be4fcf04273b444fbc8bc`, reconciled with documentation-only
main `6f1ec3916c4ff124802a8577fd30ed2a7c7bc566`. The accepted three-DBI candidate,
AMCE/AMXR, witness2 and active storage profile remain unchanged. The experimental
branch must not be used against a user database. At declaration time all results
in this section are **NOT RUN**; later receipts must state actual execution.

### Reversible implementation slice and proposed grammar

First add private physical-validation-only and complete-decode-only diagnostics
to the existing traversal, with no output or semantic-serving claim. Report
charged rows separately from SET_RANGE/PREV/LAST operations and discarded seek
results. These counters are not OS page faults or MDBX page reads. Preserve the
normal full fold as the comparator and use the unchanged oracle before timing.

The next experimental slice may use one explicitly reserved companion DBI named
`qualification_current_v1` in freshly copied/created qualification environments.
It is not a fourth DBI adopted into the production manifest. The same canonical
transaction must publish derived state for admitted occurrences/corrections;
external writers without the experimental publication path cause stale-state
refusal or the existing bounded fallback, not implicit trust in generation alone.

Proposed version-one records use ByteBuffer/ByteView, big-endian unsigned numeric
keys, bounded lengths/counts and unkeyed SHA-256 integrity binding. Identity binds
the exact canonical profile marker, incarnation, conversation, scope, host-policy
binding, source frontier and fold algorithm version. No pointer/process identity
is persisted. Candidate keys distinguish checkpoint generation, root/generation
and occurrence/root membership; a marker is not a proof of canonical integrity.

C128/C1024 snapshots must retain every admitted occurrence's family/root/exact
content reference, plus every root's origin/state/content references, status and
snapshot-origin flag. Visible messages alone cannot resume Restore-to-Restore or
branch ambiguity. Resume reuses the existing fold, not a second Conversation
model. Materialization retains compact exact refs, not another message body.
Historical requests select a qualified earlier version or bounded full fold.
Corrections conservatively invalidate/rebuild affected derived state; previously
valid earlier frontiers remain addressable. Root-local correction is a hypothesis
until immutable targets and retained-content propagation have executable controls.

### Explicitly different integrity candidates

Strict reuse revalidates the selected canonical revision/generation coverage of
the baseline, including exact retained Restore inputs, while avoiding redundant
decode/fold where justified. The validation-only diagnostic is lower work, not a
universal lower bound or a conformant serving alternative.

Projection-based reuse checks synchronous publication, exact identities/version,
derived framing/digest and directly hydrated canonical inputs on each read. A
separate scrub must check otherwise unvisited retained history, generation and
source/witness inputs. Corruption detection for those unvisited rows is deferred:
this is a different proposed serving contract requiring owner review. An unkeyed
digest does not authenticate against a writer capable of recomputing it.

### Acceptance and retention

Keep all predeclared thresholds, fixture hashes, dependency pins, estimators,
maxima and fresh-process/warm-OS-cache definitions above. Measure ordinary
synchronous admission/correction, construction/rebuild, first read/reopen,
pagination, retained/live/written bytes and incremental memory separately.
Correctness controls include pinned frontiers, old-event correction, siblings,
Tombstone, edit-after-tombstone, Restore-to-Restore, exact retained content,
rollback/crash/reopen/concurrent admission and stale/corrupt projection refusal.
Corrupt both directly used and unvisited historical rows; disclose differing
detection coverage. Raw outputs belong under the canonical `.artifacts/` root.
No release, migration, production activation, P4-5, threshold relaxation or
adoption of this experimental grammar/DBI follows from prototype authorization.

### Implemented private prototype grammar (qualification pending)

The separate `conversation-current-projection` executable includes the authored
screen's fixture/oracle helpers through a qualification-only implementation
fragment. The normal executable and installed API do not gain these commands.
The experimental backend seam captures/resumes the existing fold; it does not
define another canonical event model. These records are **not a normative
storage contract** and the three-DBI production candidate remains unchanged.

One `qualification_current_v1` companion DBI is explicitly reserved via
`other_profile_peak_dbis=1`. All keys are `U64(kind)|U64(id)|U64(generation)`,
unsigned big-endian, flags 0. Kinds: 0 preparation marker, 1 complete checkpoint,
2 occurrence membership, 3 compact root, 4 publication header. Checkpoints are
retained at generation 1 and every 128/1024 profile commits; corrections publish
an exact-frontier rebuilt checkpoint. M writes only changed root/membership rows
at their generation and a publication header every commit. M preparation on a
copied frozen environment initializes only the latest frontier; earlier missing
frontiers use the existing bounded full fold. It never substitutes latest state.

Values are `U64(wrapper_version=1)|U64(body_size)|body|SHA256[32]`, bounded to
64 MiB total. The unkeyed hash binds the experiment/fold version, exact canonical
schema marker, length-framed allocation namespace, incarnation, length-framed
key and body size/body. This separate wrapper does not change canonical physical
values, AMCE, AMXR or witness2. No native structs/pointers are persisted.

The publication/checkpoint header binds experiment/fold/schema versions,
conversation namespace/id, scope, host-policy binding, interval, frontier and
next EntryId. Text fields are capped at 4096 bytes; counts at 65536 occurrences.
A checkpoint adds ordered occurrence and root maps. Occurrence values contain
root ID, typed family, optional exact content ref and selected revision. Root
values contain exact origin/state/optional content refs, Live/Deleted/Ambiguous,
snapshot flag and three canonical-frame byte charges. Refs use numeric
EntryId/revision within the bound conversation. Optional tags and booleans are
canonical 0/1; readers reject order, version, framing, length and digest errors.

Synchronous publication uses the same canonical writer transaction. The tool
refuses stale publication after a writer without this callback. Read-side
projection/header selection, canonical hydration and strict validation share
one read transaction. The experimental publication callback is never installed
as a production extension mechanism. A correction fully rebuilds semantic state;
M compares rebuilt compact rows and publishes only changed values. Ordinary M
admission resumes the previous full membership/root maps, folds its suffix and
publishes changed rows. Loading/copying those maps is deliberately measured;
this is not yet a root-local, bounded-memory maintenance algorithm.

Strict reuse revalidates the full selected revision/generation prefix. The
prototype also decodes retained Restore inputs, conservatively including some
ambiguous-chain cases that the baseline can skip. M strict reads load full
membership/root state. Projection-based M reads load only the requested root
page plus one lookahead, validate derived rows and hydrate exact canonical
origin/state/content. C projection-based reads still load the complete compact
checkpoint, then process its suffix. Both policies return owning public results.

Executable controls now exist for exact retained content, Restore-to-Restore,
edit-after-tombstone, siblings, old-origin correction, pinned frontiers,
rollback/retry, reopen, concurrent admission, stale external publication and
direct/unvisited canonical, generation, source and derived-row corruption.
The separate canonical scrub sweeps physical integrity/framing and witness
decoding; it is not adversarial-writer authentication or full provenance replay.
Crash controls terminate before commit and immediately after successful commit.
Formal timing, memory, write amplification and gate outcomes remain **NOT RUN**
until a source-bound receipt below records actual execution.

### 2026-12-02 actual decision screen: all candidates HOLD

The authorized experiment is executed, but comparative qualification is partial.
**Neither checkpoint interval nor materialization is ready for adoption. #706
remains Draft/HOLD.** The sanitizer gap in the three-DBI baseline is closed as
recorded above; its serving gate is not. No fourth DBI, profile change, weaker
integrity contract, migration, production activation, release or P4-5 is adopted.

The compact machine-readable results and all retained timing sample arrays are
in [`2026-12-02-current-projection.receipt.json`](2026-12-02-current-projection.receipt.json).
Raw logs, input copies, frozen executables and build configurations are retained
locally at `.artifacts/2026-12-02-current-projection-screen/`, indexed by its
`manifest.json`. No evidence release is published. Local-only retention is an
availability limitation; the committed receipt is not a public raw-log archive.

#### Setup and reproducibility

Runtime prototype source is `b19b80ec7cf60d9faf42d54cb9d104a38e3b6757`;
the matched-device runner is `ac4bc950436afc54cf48157db3ed8329e6461a36`.
The raw matched-run `--source-commit HEAD` alias is resolved in the retained
`qualified-matched-e/source-at-launch.json`, recorded before subsequent edits;
raw receipts are not rewritten. Baseline runtime source remains
`afdd08f35aedf2802d5315b6dff802e408bf13cf`. The branch incorporates #706
`adfab8e7f7d038c509e1fd5a41de40f160b95c49`, including the documentation main
merge and sanitizer test split. Later report/comment changes do not change the
measured prototype executable. Exact executable hashes are in the receipt.

Host: DESKTOP-R3KPOTS, Windows build 26100, Xeon E5-2696 v3 at 2.30 GHz,
18 cores/36 threads, 137272254464 bytes physical RAM. MinGW GCC 15.2 Release,
C++17, `-O3 -DNDEBUG`, Ninja. libmdbx is pinned to
`fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f`, mdbx-containers to
`b28ce3a969ccde427e699cbb3ece74d35acc08c5`. Frozen 2048/edit8 has 18432
occurrences, generation 18433, 35651584 file bytes, SHA-256
`c35223ea03040163f551497f8f570c4b8aac21e0018b737aa658dd08edc10807`.

The initial pilot compared C: input with E: prepared copies. Read conclusions
below instead use **matched E: copies on the same Samsung SSD 870 EVO 1TB**,
with identical canonical input bytes and no competing build/test processes.
C: and E: are separate SSDs. Fresh means a new process/open, with warm OS file
cache, not a cold-device read. Ten alternating fresh processes per arm include
open/first-read work. Warm first-page results use 10 warmups and 100 timed reads;
the qualified M full-pagination result uses 10 warmups and 100 timed sequences.
Estimator: `sorted[floor(p*(n-1))]`, zero-based (n=10 p95 is the ninth order
statistic). Maxima are reported, not discarded. Construction is separate.

Reproduce with `run_current_integrity.py`, `run_current_projection.py`,
`run_projection_controls.py`, `qualify_projection_pagination.py` and
`audit_projection_writes.py` under `tools/conversation-qualification/`.
Each accepts explicit executable/input/output paths; use a new output directory.
The short pilot's one warmup/three pagination sequences are **not** the formal
warm protocol, despite its historical directory name `formal-edit8`.

#### Remaining integrity cost (diagnostic, not serving)

Ten alternating clocks-off/on fresh-process pairs per mode use cache zero and
the hash-bound, unchanged oracle-verified input. Phase clocks perturb timing;
their medians describe work attribution, not an additive latency decomposition.

| Mode | Unprofiled fresh p95 / max ms | Unprofiled read median ms |
| --- | ---: | ---: |
| Full decode and fold | 187.8247 / 195.3798 | 172.8440 |
| Physical validation only | 117.0997 / 118.1817 | 104.1635 |
| Complete decode without semantic fold | 158.4555 / 165.6493 | 143.4230 |

All modes charge 36866 canonical rows, 9592485 raw bytes, 36864 digest calls
and 11988201 logical integrity-bound preimage bytes. Each performs 18432
SET_RANGE, 18432 PREV and 18432 discarded seek results; LAST is zero. Full and
decode-only decode 18432 frames, physical-only zero. These counters do not
measure actual disk pages, MDBX page reads or OS page faults (**NOT RUN**).

Physical-only phase medians (ms): digest 62.5015, cursor selection 14.52775,
generation lookup 25.76335, generation validation 4.34910, physical framing
4.73335 and revision framing 1.33045. Full decode/fold medians are
38.55415/25.88445 ms; decode-only decode/loop-fold accounting is
35.59135/5.76255 ms. This supports investigating less canonical traversal;
it is **not** a universal lower bound or permission to skip integrity checks.

#### Read results, same device and complete warmup protocol

Policy P below is projection-based integrity, **not the strict contract**.
Strict revalidates the baseline canonical prefix (and conservatively some extra
Restore inputs). P defers unvisited history checks to scrub. Timing success
under P does not establish a same-contract acceleration.

| Candidate / policy | Fresh p95 / max ms | Warm p95 / p99 / max ms |
| --- | ---: | ---: |
| C128 strict | 168.4044 / 169.4352 | 119.970 / 122.587 / 126.300 |
| C128 P | 50.2199 / 50.9166 | 28.0160 / 33.0299 / 34.8710 |
| C1024 strict | 152.2720 / 154.2303 | 124.615 / 135.200 / 152.985 |
| C1024 P | 38.2612 / 40.3314 | 24.7881 / 26.2236 / 29.1303 |
| M strict | 209.8736 / 215.1023 | 184.429 / 189.471 / 190.437 |
| M P | 11.4849 / 11.9194 | 0.8875 / 0.9039 / 0.9183 |

Contemporary baseline fresh p95/max is 186.4056/191.7015 ms. This does not
replace the earlier accepted 206.4935 ms historical receipt. No strict arm
meets 100 ms. C P meets fresh 100 ms but fails warm p95 <=20 ms.

For **100 full paginations after 10 warmups**, the conformant baseline with
its 64 MiB opt-in cache has p95/p99 4.4355/4.5552 ms. M P has
50.9159/52.8809 ms, max 53.3826 ms: 0.087114x baseline speed, approximately
11.5x slower, not the required 2x improvement. Baseline's legacy executable
emits the aggregate 100-sequence histogram, not individual sequence samples
or a maximum; those unavailable values are not invented. Candidate arrays and
all fresh/warm-first-page arrays are retained. C/strict full pagination has
only three pilot sequences, explicitly not a formal 100-sequence pass.

#### Construction, persistence, synchronous writes and memory

Baseline live pages across its three canonical DBIs are 34686720 bytes. Live
bytes below count retained DBI pages, not reserved map/file size. Construction
times are single observations, not distributions.

| Candidate | Construction ms | Derived live bytes | Total live ratio |
| --- | ---: | ---: | ---: |
| C128 | 3602.29 | 114727424 | 4.30753x |
| C1024 | 614.987 | 14952448 | 1.43107x |
| M | 5307.05 | 6292480 | 1.18141x |

Ten paired synchronous admissions followed by ten origin corrections use
identically prepared copies and durable sync. These are small, directional
write distributions, not a broad writer SLA. Ratios below compare process
written-byte counters for matched batches, not device wear or logical put size.

| Candidate | Admission p95 baseline -> candidate ms | Correction p95 baseline -> candidate ms | Written-byte ratio admission / correction |
| --- | ---: | ---: | ---: |
| C128 | 1.3582 -> 1.3484 | 0.9144 -> 206.511 | 1.17428 / 241.73208 |
| C1024 | 1.3093 -> 1.4821 | 0.9129 -> 203.993 | 1.14336 / 241.66593 |
| M | 1.3466 -> 131.104 | 0.9297 -> 290.610 | 1.45257 / 1.96141 |

C128 violates the 2x live-byte cap; both C arms violate the 3x correction
written-byte cap. The ordinary admission batch does not cross a scheduled
checkpoint boundary; that write-boundary distribution remains **NOT RUN**.
M localizes persisted changes but loads/copies complete membership/root maps
on admission and fully rebuilds on correction. Its synchronous CPU latency
regression greatly exceeds 25%; no owner trade-off has been granted.

Sampled edit8 incremental non-DB query memory is about 12.9 MB for C and
12632064/475136 bytes for M strict/P. These subtract measured resident database
pages and pre-query non-DB baseline, not map reservation. Sampling is not proof
against short unsampled peaks or a pass of the 32768-root 64 MiB gate.
M P first page charges 130 canonical plus 35 projection rows, 64 frame decodes,
161883 cumulative requested C++ allocation bytes/735 allocations. C strict
charges 36994 canonical plus two projection rows; C P charges 132 plus two,
both 65 decodes at this frontier. Charged work is not physical page I/O.

#### Oracle, atomicity and corruption controls

Each candidate passes 30 small-fixture oracle pages spanning exact retained
content, Restore-to-Restore, edit-after-tombstone, siblings, old-origin
correction and pins, plus rollback/retry, reopen, concurrent admissions and
stale external-writer refusal. Each frozen edit8 candidate passes another
512 oracle pages across both policies and 25/50/75/100% frontiers, outside
timing, with zero mismatches. Before-commit child exit 41 reopens at generation
4/one message; after-commit exit 42 reopens at generation 5/two messages, with
scrub passing. This is executable crash evidence, not proof for every fault.

All three candidates produce the following explicit coverage difference:

| Corruption | Strict read refuses | P read refuses | Canonical scrub refuses |
| --- | --- | --- | --- |
| Directly hydrated event | Yes | Yes | Yes |
| Unvisited historical event | Yes | No | Yes |
| Unvisited generation | Yes | No | Yes |
| Source/witness row | No | No | Yes |
| Derived row | Yes | Yes | No |

Baseline Current does not sweep source/witness integrity either. Canonical
scrub checks canonical physical/witness framing; it is not full provenance
semantic replay. It does not validate the companion DBI. Digests provide
unkeyed integrity binding, not authentication against a hostile writer able
to recompute them. Refusal/rebuild on fresh qualification copies is not an
automatic repair/migration feature for production databases.

Streaming fingerprints of **every key/value in all three canonical DBIs**
match the source before writes: 55299 rows/19622006 raw bytes, digest
`8a790de39f23ede7a2945fb5918752fd29217803bc22308feb6b41cec43e086c`.
After paired admissions/corrections, all candidate and baseline arms match:
55349 rows/19635586 bytes, digest
`ea24a82ae6d8949b6be0af3c1bb2c76393382c4209ccbbfeb84209d119fa015f`.
The frozen input file remains unchanged. This establishes exact canonical-byte
parity for these operations, not general proof of the experimental publisher.

#### Qualification limits and recommendation

Local MinGW prototype build, private Current regression executable, Python
syntax checks and experimental tools CTest **2/2** pass (14 comparator and
seven Python runner controls). Baseline #706 full sanitizer **123/123** and
exact-head CI **32 SUCCESS/2 SKIPPED**, Packaging **6/6 SUCCESS**, do **not**
qualify the new experimental seams. Experimental ASan/UBSan, independent
review, other-toolchain prototype qualification and experimental installed
consumer reruns remain **NOT RUN**.

Also **NOT RUN**: 32768-root projection work/memory/warm qualification;
2048 plain and other frozen projection regimes; the complete page1/page128
matrix; 100 C/strict full paginations; randomized histories; exhaustive
experimental-format malformed/budget boundary tests; scheduled checkpoint
ordinary-admission boundary distributions; controlled cold OS cache; actual
page-I/O metrics; adversarial-writer authentication; full provenance scrub.
Existing tiny crash/correctness controls and edit8 evidence do not close this
full comparative matrix. P4-5 stays out of scope.

Recommendation: **retain the optimized full fold/bounded cache as the reference
and fallback; reject adoption of these prototypes now**. No DBI-manifest delta
is justified by these results. The prototype grammar above documents what was
measured, not a proposal approved for persistence. The smallest useful next
owner review is root-local/lazy membership maintenance plus a retained bounded
pagination cache, with correction dependency propagation and explicit integrity
coverage. That is a follow-up proposal, not implementation authorization or
a claim that the thresholds will be met. No threshold is relaxed.

## 2026-12-06 root-local maintenance and bounded reuse

This follow-up is stacked on #708
`02d169a31a0bfdd86abfdefbd4615b37bb8465b4` (itself based on #706
`adfab8e7f7d038c509e1fd5a41de40f160b95c49`). It is a standalone qualification
tool on fresh copies; no adoption or change to the canonical three DBIs,
AMCE/AMXR, witness, installed API, or production profile is implied.

### Hypothesis and implementation

#708 localized physical puts but loaded and compared conversation-wide maps
for every writer. This follow-up tests whether **visiting only the affected
chain** recovers useful write performance, and whether a bounded cache
preserves the first-read gain without losing warm complete pagination.
Create folds one occurrence; Edit/Tombstone/Restore and Correction fold only
the selected chain from canonical revisions. Reusing the existing fold
preserves sibling ambiguity, edit-after-tombstone and exact
Restore-to-Restore references. Immutable structural targets under Correction
make membership stable. The prototype refolds the whole affected chain for
admissions as well as Corrections; per-admission delta processing and a
worst-case long-chain constant-time claim are out of scope.

The experimental companion is `qualification_current_root_local_v1`, one
reserved DBI. Unsigned big-endian keys are
`U64(kind)|U64(conversation)|U64(index)|U64(version)`; values reuse the #708
length-framed version-one integrity wrapper documented above. Key length and
the marker distinguish the experiment from #708. These are byte encodings,
not native layouts.

| Kind | Exact key arguments after kind | Body |
| --- | --- | --- |
| 0 marker | 0, 0, 0 | Grammar/fold ID, fixed scope/policy, earliest materialized frontier |
| 1 publication | 0, 0, generation | Exact frontier, profile conversation/entry counts, bounded ordered conversation slots |
| 2 directory node | conversation, heap index, node generation | 16 ordered pairs of exact child generation and committed subtree root count |
| 3 root version | conversation, root EntryId, state generation | Chain tail/count and compact root state (exact canonical origin/state/content refs, visibility and byte charges) |
| 4 membership/chain | conversation, EntryId, 0 | Root EntryId (zero for a non-message occurrence), previous chain EntryId, admission generation |

Slot fields are conversation ID, creation generation, **local** next EntryId,
root count and exact directory root version. The bounded four-slot publication
uses the profile-global generation as its address, never as a conversation-local
counter. At most four 16-way radix nodes over `EntryId - 1` change per root
write. Child addresses are exact; a missing latest row never falls back to
an older physical version. Ordering is inherent in radix positions. Subtree
counts must agree at each visited node, and leaf counts must be one. A pinned
version after preparation uses its own exact publication, not the latest one.
Before the explicit preparation floor, reads use bounded canonical
reconstruction. Retention and space limits are experimental; no online
garbage collector, migration or repair process is supplied.

### Verified projection is a different serving contract

Canonical writes and derived publication use the same MDBX write transaction.
Exact replay, conflict and NoChange do not republish. Missing publication at
the current profile generation refuses (including a writer that did not
participate in publication); it must not be masked by a cache hit or by using
an earlier generation. Read-side publication/path checks and hydration use one
read transaction. New preparation requires a fresh isolated fixture and proofs
against the canonical oracle. It is not a way to repair a user database.

A fresh verified page traverses the committed directory in order, validates
exact touched nodes, their child counts, the page plus lookahead, and referenced
root/membership rows. Direct canonical hydration checks the exact origin,
state and content frames, their physical integrity and generation ledger.
Thus missing visited rows and cross-root direct references are refusals, not
empty pages. Untouched subtrees, unused chain links, hidden historical
canonical revisions and source witnesses are **not** swept by a fresh page.
Strict experimental reads compare the verified page to a full canonical
reconstruction in the same transaction. Their canonical coverage is not the
same as an all-tables scrub either.

The prototype has one fixed trusted host scope and policy (`screen`,
`screen-host-policy`); the marker must match those before reuse. Cache
identity is instance-local and includes profile incarnation, canonical
namespace (fixed by the profile), conversation, exact frontier, directory
version, exclusive seek and page size. Scope, host policy and representation
are fixed and validated by the instance/marker, not caller-configurable.
The LRU keeps owning results under the charged byte cap and 128 pages; no
borrowed MDBX data survive a transaction. Latest reads miss on any new profile
generation (including an unrelated conversation); pinned cache entries can
still hit at their old generation. This conservative policy is not automatic
cross-frontier reuse.

A cache hit rechecks the marker and exact publications but does not re-read
the paths, derived rows or directly hydrated canonical frames. Later damage
at the same generation can be invisible to that hit, even when a fresh
verified read refuses. A host that needs fresh detection must bypass this
cache. This is measured in the controls, not silently equated with fresh or
strict integrity. The unkeyed wrapper binds bytes to the profile/key; it does
not authenticate an arbitrary malicious writer or prove all persisted records
are still available.

The separate projection scrub at the latest generation traverses published
roots, walks each chain and independently refolds canonical history to check
exact states, membership and counts. It is distinct from canonical physical
scrub (the #708 metadata/events/sources wrapper/framing and witness sweep),
which does not validate the companion DBI. Neither replaces full provenance
replay, all-pinned-frontier scrub or threat-model review. A detected
inconsistency requires refusal and rebuilding the derivation from validated
canonical state on a new qualified copy. No weak integrity contract is
authorized for production.

### Legacy preparation correction

The #708 implementation resumed a checkpoint by EntryId even when an already
persisted Correction had changed an earlier entry. Preparation now sweeps the
bounded dense canonical generation ledger and emits a full-fold anchor at each
Correction, in addition to the scheduled anchors. Suffix reuse is valid only
across Correction-free intervals. Merely rebuilding at the next periodic
anchor would leave intermediate pins wrong. The controls prepare a history
containing two Corrections, compare eight frontiers under both policies for
each interval, and check exact retained Restore content. This is a correctness
fix to the legacy experiment, not a new performance case for checkpoints.

### Frozen 2048/edit8/page32 decision screen

The measured prototype and rebuilt comparator are from
`632333676039af0f8a1e0a5139ebcf19ca5f6f52`. The latter runs the unchanged
canonical serving mode and now emits individual sequence samples. This is
a new paired baseline, not a substitution for the historical #706 result.
Same DESKTOP-R3KPOTS, MinGW GCC 15.2 C++17 Release, same E: Samsung 870 EVO SSD,
exact frozen edit8 SHA-256 `c35223ea03040163f551497f8f570c4b8aac21e0018b737aa658dd08edc10807`,
and pinned libmdbx `fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f` /
mdbx-containers `b28ce3a969ccde427e699cbb3ece74d35acc08c5`.
`tools/conversation-qualification/qualify_root_local.py` records all samples,
binary/fixture hash, process commands and maxima. The committed
[`2026-12-06-current-root-local.receipt.json`](2026-12-06-current-root-local.receipt.json)
retains timing distributions, individual samples and exact source/binary
identities. Raw invocations and counters remain local, indexed below
`.artifacts/2026-12-06-root-local-screen/`; no evidence release. Copied inputs are on the
same volume; frozen input and prepared read copies are unchanged. Timings
were not run concurrently with builds, sanitizers or other agent benchmarks.

Fresh p95 is open plus the read(s) in each of ten alternating processes on
warm OS file cache, not controlled cold SSD latency. Warm first-page and
formal warm full pagination use ten warmups and 100 timed sequences.
The uncached canonical **warm full** arm is only a one-warmup/three-sequence
pilot. The gate comparator for >=2x uses the **existing cached conformant
fold**, not the much slower uncached pilot. Percentile estimator is
`sorted[floor(p*(n-1))]` (zero based). Values below in milliseconds.

| Arm | Fresh first p95 / max | Fresh first full p95 / max | Warm first p95 / p99 | Warm full p95 / max |
| --- | ---: | ---: | ---: | ---: |
| Canonical fold + cache | 225.979 / 238.332 | 220.710 / 286.617 | 0.076 / 0.087 | 4.7713 / 6.3631 |
| Canonical fold, uncached | 223.974 / 231.893 | 11261.679 / 11278.634 | 195.687 / 261.002 | 11038 / 11090.4 (pilot) |
| Root-local verified, uncached | 18.823 / 57.781 | 102.599 / 163.170 | 1.101 / 2.096 | 65.4752 / 69.8133 |
| Root-local verified + cache | 14.486 / 81.242 | 97.139 / 100.778 | 0.055 / 0.061 | 1.5134 / 1.7495 |
| Root-local + strict canonical comparison | 196.714 / 197.122 | NOT RUN | 165.213 / 175.202 | NOT RUN |

Verified with reuse passes the measured edit8 read gates under its own
contract: **3.15x** faster warm full pagination than the cached fold,
including the rechecked publication. Without reuse it loses to the same
baseline. Strict first page fails the unchanged **100 ms** gate. The fresh
first-full is separately observed, not a new acceptance threshold. Primed
cached full pagination retains 38350960 charged bytes and hits 6976 pages
in 110 sequences (one population sequence). That is not incremental observed
RSS or evidence for the 32768-root memory cap. First verified page observed
130 canonical and 107 derived rows, 64 frame decodes and 21445 decoded bytes;
the inner observer's 130 canonical rows exclude one outer profile lookup.
These are charged work, not physical I/O.

Preparation took 3683.5 ms once. Canonical live pages are 34686720 bytes,
derived 4075264 bytes, total **1.1175x** canonical. All three canonical DBI
fingerprints agree after preparation and after all nine paired writer batches.
Each writer shape uses three matched batches of ten admissions and ten
origin Corrections per arm, durable sync and separately timed affected-root
page reads. This is a local distribution, not a broad writer SLA.

| Writer shape | Admission p95 canonical -> root-local | Correction p95 canonical -> root-local | Process written bytes ratio admission / correction | Post-admission / post-Correction read p95, root-local |
| --- | ---: | ---: | ---: | ---: |
| Create; correct fixed existing root | 1.6142 -> 7.1104 | 1.0305 -> 4.9328 | 2.245 / 2.530 | 0.1796 / 1.2653 |
| Edit/Correct different roots | 2.8432 -> 7.8365 | 0.9715 -> 5.5808 | 2.077 / 2.596 | 1.3403 / 1.3906 |
| Edit/Correct one growing chain | 2.0191 -> 7.4358 | 1.2073 -> 5.8964 | 2.080 / 2.570 | 1.5365 / 1.2679 |

Post-write reads are from the committed frontier at the affected root, not
uncorrelated pages. The cached canonical arm rebuilt at each new frontier,
with p95 177.8–178.9 ms after admission and 158.8–162.0 ms after Correction.
Root-local locality is executable evidence: each operation touched exactly
one root. New roots visit one occurrence; different-root changes visit ten;
the long-chain admissions visit 10–19 and Corrections 19. Maximum publisher
canonical work was 43 charged rows, max derived work 33 read rows, with
7 derived puts on admission and 6 on Correction. The largest observed
per-operation cumulative C++ allocation request was 37919 bytes. These
per-operation work fields are distinct from full canonical mutation writes
and process-written bytes; they do not measure storage-device wear.

Root-local removes the full-map CPU work seen in #708. The old 131.10 /
290.61 ms p95 comparison is historical (different small batches), not a
paired speedup claim. All write cases meet <=3x process-written bytes, but
p95 latency remains **2.76–5.74x** canonical, failing the +25% gate. A possible
contribution from copy-on-write and durable sync is not isolated by the
present timers. No owner trade-off is assumed.

The MinGW Release standalone control binary at
`24616943578b62f5ae9bc78dd193e661b6b2a8a9` passes 208 oracle pages across
two conversations, 13 corruption/staleness cases, both 16-page legacy
checkpoint controls and before/after-commit crash/reopen (generations 53/54,
original source witness atomic). CTest 2/2 and the private canonical Current
regression executable pass. The side-by-side edit8 performance oracle ran
outside timing and checked 512 pages: 384 historical pages took canonical
fallback before the preparation floor and 128 checked latest projection or
strict output. Another 64 latest rereads exercised owning reuse. Historical
materialized pins are covered by the two-conversation semantic controls.

The same standalone control matrix passes on native MSVC 19.44 Release
and WSL GNU 15.2 Debug with ASan/UBSan on C/C++/linker and libmdbx
`ENABLE_ASAN=ON` / `ENABLE_UBSAN=ON`. Both CTest cases and the private
canonical Current regression pass in each configuration. No sanitizer
findings were reported for these controls; no claim is made about a full
library sanitizer suite or the uninstrumented MDBX fast path. The earlier
Debug runner attempt got the expected exit 41 but refused ordinary native
MDBX startup logs; the new runner accepts only identified log prefixes and
preserves stderr, still requiring the exact crash exits and reopen checks.
See the machine-readable receipt and local manifest for exact binary
hashes. The full edit8 timing matrix was not repeated under sanitizers/MSVC.

Fresh projection and strict both reject a missing published root, missing
latest version despite a valid predecessor, missing directory node, and
the exercised rewrapped enumeration and cross-root-reference errors. An old
unaffected pin still reads its exact version. Hidden historical canonical
row damage is detected by strict reconstruction and scrub, not by a fresh
projection page. Missing hidden membership is detected by scrub and an
affected write, which rolls back with unchanged canonical counters. Warm
cache can defer at-same-generation descendant/canonical damage, but does
not mask missing/bad publication or a new uncoordinated canonical writer.

Independent static review of `71b01096` is recorded in
[#711](https://github.com/LimiNode/agent-memory-cpp/pull/711#issuecomment-7453076056).
Open findings: the current latest-only reachable scrub omits the experiment
marker and needs at least 327680 derived row visits for 32768 plain roots,
already over its 262144-row cap. It does not cover historical/unreachable
rows. A well-framed same-root reference is not checked against the selected
root version's generation, only the requested frontier. Add that check and
an explicit historical control before adoption. The 128-page LRU cannot
retain a repeated complete scan of more than 128 pages. The runner operates
only on fresh copies, but the standalone prepare command can create the
companion before final verification; do not run it on a user database.
These are source findings, not measurements on large fixtures.

### Decision and remaining work

**HOLD**: the verified alternative is promising for read-heavy use but not
qualified for adoption. Stop at this 2048/edit8 screen rather than spending
the large-history matrix on a candidate with a failed hard gate. This keeps
the 32768-root memory/decoded-byte/repeated-work gates, other frozen
regimes, strict full pagination, controlled cold OS cache, production
write/retention limits and long-tail chain sizes **NOT RUN**. Root-local
records are not periodic checkpoints, so scheduled checkpoint-boundary
write latency is not applicable to this candidate; no rerun of that
separate legacy latency case is claimed.

Owner decision proposal, not authorization:

1. Review functional **internal** durable-store acceptance separately under
   canonical integrity, with explicit lack of a <100 ms serving claim. Keep
   the existing three DBIs and optimized fold/cache; require a distinct
   review/merge decision and disclose the bounded-work latency envelope.
2. Keep any **optimized serving profile** opt-in and experimental until the
   owner chooses the fresh/cached integrity boundary and a candidate meets
   the same read/write/space gates. If further work is authorized, first
   isolate directory update and durable-sync cost, then repeat matched write
   batches before extending scale qualification.

Neither option is adopted here. No merge of #706/#708, release, migration,
production activation or P4-5.

## 2026-12-06 narrow root-local guard follow-up

Separate experiment over #711 `7b447a1436c7a3335a3c9f6f941c74b6d69d4bb4`;
the measured #711 state, data and thresholds are unchanged. No serving
adoption, no baseline/profile/AMCE/AMXR/witness change. No large-history
qualification or performance rerun is inferred.

- Carry the exact selected root version into the common **experimental**
  hydration call, then enforce `0 < revision_generation <= root_generation
  <= requested_frontier` for every hydrated origin, state and content row.
  The existing physical digest, scope and generation-ledger checks remain
  in place; no additional revision read is necessary. A synthetic
  generation-bound control distinguishes a historical valid reference,
  exact equality, a reference after the root version, a state after the
  pin and zero. Canonical pins through Correction and exact Restore remain
  covered by the existing authored reopen controls.
- The generation upper bound is not a proof of correct selection. A
  well-formed earlier state may be unchanged or stale. Fresh verified
  projection relies on the trusted publisher; strict comparison or a
  semantic scrub can compare it against the canonical fold. Do not equate
  a successful fresh projected page with authentication against a writer
  that can recompute digests. No on-disk rewrite reproduction is included
  in this follow-up.
- Latest reachable scrub validates the marker, checks each membership in
  canonical order and derives expected tail and length in one pass.
  The directory visitor compares each root on its first visit; no second
  directory lookup or per-root repeat of the chain walk. For 32768
  contiguous plain roots, the derived-row accounting is about 100491
  (three per root, radix nodes and bootstrap), analytically below the
  262144 cap. This is **not** a large-fixture run; canonical capture and
  expected chain metadata are still bounded-size maps, not a fully
  paginatable audit over retained history.
- Root-local preparation now takes a **closed source fixture and a new
  output directory**, reads the source only to copy it, then opens only
  the isolated copy. The old in-place preparation form is refused. A
  failed preparation may leave an unusable copy in the new directory;
  it does not repair or modify the source. Published-state reads still
  require the marker and matching publication.

| Audit coverage | Boundary in the guard slice |
| --- | --- |
| Marker/profile, latest reachable projection | Checked; verifies expected root count, contents, tails and membership against bounded canonical fold |
| Historical reachable, orphan rows | Not swept by latest scrub; separate pinned/full audit still needed |
| Canonical physical | Separate wrapper/ledger and canonical sweep; not superseded by projection scrub |
| Provenance semantics and arbitrary writer | Not qualified |

Page cache remains 128 pages and 64 MiB retained charge, not a combined
RSS bound. Four radix levels cover 65536 entry addresses, not functional
admissions above that or future P4-5. A scan-resistant cache, pageable
full scrub or wider tree would be a separate proposal. **HOLD.**
