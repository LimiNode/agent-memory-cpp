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
