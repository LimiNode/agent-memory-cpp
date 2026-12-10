# Persistent BM25 single-flight comparison

## 2026-12-10 correction: clean-source S0/S1 experiment

**The 2026-12-07 measurements below are superseded and not used for a
conclusion.** The preserved executable and CMake cache match the original
receipt, but the reported SHA of the TSV does not. The executable identifies
the parent commit, which does not contain this runner. The original workspace
and the original receipt are retained for audit rather than silently relabeled
or deleted.

The corrected runner uses the same pinned flat-v2 ranker and materialization
path in both arms. S0 allows each concurrent miss to reconstruct independently;
S1 uses one fill slot per cache instance and a shared future for same-snapshot
waiters. Requests seeing another snapshot while that slot is occupied return
explicit `busy` without retry. A leader owns its exact flight record and only
clears that record. Reconstruction closes its own read transaction before
delay or callback; waiters release theirs before waiting and acquire a fresh
transaction before accepting the value. Changed snapshots return `stale`.
Malformed committed bytes raise the actual decoding error and are not counted
as stale, so unexpected errors invalidate the run.

This is single-context committed lexical evidence. The ID is qualified by the
fixed owned context lifetime and descriptor. It is not safe across disconnect/
reconnect, does not detect silent media corruption on cache hits, and says
nothing about authorization, canonical admission, hydration or CAS. B2 remains
conditional.

### Deterministic mechanics

The 11 named controls are separate from timing. An arrival barrier on cache
claims forces all readers into a cold miss before rebuilding. For 1/4/8/16
readers, S0 reconstructs N times and S1 once (N-1 joins). One real write is
scheduled after capture to force failure to propagate to the leader and all
seven waiters. Another forces a new-snapshot request into an occupied slot,
then checks that it reports busy, the old fill goes stale without publishing,
and the next request can fill and hit. The malformed-commit control checks
that the cache cannot hide a decode error. Successful responses match an
independent lexical BM25 oracle, IDs/evidence, and candidate count.

### Bounded mixed-workload pilot (not production P1 qualification)

Two arms × 1/4/8/16 readers × nominal 0/1/10 updates/sec × 0/150 ms imposed
delay; 128 units, eight reader waves (200 ms cadence) per cell. Every cell runs
in a fresh process against a separate byte-copy of the same initial database.
The writer replaces one actually matching unit, toggling term frequency, and
records every committed revision and start/finish offset. In-flight requests
keep their original budget; a follow-up wave is a distinct request, not a
retry. Reader times exclude validation/oracle and writer teardown; oracle
computation still runs between waves. Each cell has one repetition, and writes
are serialized; nominal rates are not claimed as achieved sustained QPS.

Artifacts and summaries are bound in the [corrected receipt](2026-12-10-persistent-bm25-singleflight-v2.result.json).
The wrapper requires clean tracked and untracked source, exact gitlinks, and
the measured commit plus source/scorer hashes embedded in the binary. It
preserves the source-bound executable, generated scorer, CMake cache,
deterministic fixture, control logs, individual request/fill/wait timing arrays
and actual writer rows. Any malformed trace or unexpected runtime error exits
nonzero. No OS page-cache or host-frequency isolation was imposed; activity
from an unrelated local build was observed during the pilot.

Reproduction at the measured commit with the pinned MDBX submodules:

    cmake -S tools/persistent-bm25-singleflight -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build <build> --target persistent-bm25-singleflight --parallel 3
    ctest --test-dir <build> --output-on-failure
    python tools/persistent-bm25-singleflight/run.py --binary <runner> --output <new-workspace>

### Result and limits

48 cells emitted 2,784 request observations and 245 committed updates. All
2,289 successful responses passed the oracle. The other 495 requests
explicitly rejected changed snapshots. No busy event occurred in the mixed
pilot; the busy handling is established by its deterministic control only.

| Readers | Nominal updates/sec | Added delay | S0/S1 fills | S0/S1 stale responses | S0/S1 peak active fills |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 16 | 0 | 0 ms | 16 / 1 | 0 / 0 | 16 / 1 |
| 16 | 1 | 0 ms | 32 / 2 | 0 / 0 | 16 / 1 |
| 16 | 10 | 0 ms | 128 / 8 | 26 / 0 | 16 / 1 |
| 16 | 10 | 150 ms | 128 / 8 | 128 / 128 | 16 / 1 |

Across the separate process runs, S1 started 88 fills and joined 550 requests
against those fills; S0 started 638 fills. S1 published no duplicate
same-snapshot entries; S0 counted 323 same-snapshot replacements. Neither the
sum of overlapping reconstruction intervals nor a forced-delay request
median is a CPU or latency speedup. At 10/s the 0 ms arms realized 13 or 14
writes in each 16-reader cell; phase alignment differs between the two runs.
The apparent stale-rejection difference in that cell is not a stable
availability estimate. At 150 ms the 10/s stress cell rejected every request
for both arms: deduplicating reconstruction does not repair snapshot churn.

At 16 readers, no writer, and 0 ms delay, peak live Entry objects were 9 / 1;
fresh process peak working sets were 11.74 / 8.92 MiB (S0/S1). Entry counts
track immutable cache objects; transient decoder/rebuild allocations are
represented only by the active-fill count and whole-process working set, not
retained-byte accounting. With a writer, S1 observed two live entries while
replacing the retained generation, despite one active fill. No absolute
heap-byte cap, stable p99, production speedup, admission/quality, or P1
mixed-workload qualification follows. Scope for next work, if justified:
owner-defined incarnation/lifetime and a bounded byte/admission budget,
then representative churn with multiple interleaved repetitions.

## 2026-12-07 historical report (superseded)

Date: 2026-12-07. Research-only continuation of the B2 cache study.
Measured source commit: 09aacb2ec33ed75a55f4d4e43f973f7085950dbb.
This experiment does not change production code, defaults, persisted bytes,
MDBX schemas or connection lifecycle contracts.

## Question and arms

The existing B2 prototype has one resident entry but no single-flight gate.
Concurrent cache misses can each reconstruct the flat-v2 payload before
publishing, while active View objects retain old entries after eviction.
This runner compares:

- S0 — independent fill: the current prototype behaviour;
- S1 — research-only single-flight: one shared_future fill per native MDBX
  snapshot ID, with waiters joining the leader and no hidden retry.

Both arms use the same source-bound shared_rank.hpp generated by the previous
B0/B2 runner. Its production source hashes are checked during CMake configure.
Each fill closes the captured transaction before the forced delay, then opens a
fresh transaction and rejects a changed snapshot ID. A changed snapshot makes
the whole fill unsuccessful; no stale entry is published. A writer operates
through a second MdbxPersistentLexicalIndex on the same retained connection.

The comparator is deliberately not a production cache implementation. It does
not solve connection reincarnation: mdbx_txn_id is meaningful only within a
fixed environment/connection lifetime. A host that disconnects and reconnects
the same mdbx-containers::Connection object needs an owner-issued incarnation
token before this evidence can support a product cache.

## Workload and controls

The deterministic fixture contains 64 units and one rare query. Every trial
uses a barrier to release 1, 4, 8 or 16 readers simultaneously. The fill has a
150 ms forced delay outside the read transaction. Writer rates are 0, 1 and
10 commits per second; each writer updates unit 1 with the expected previous
revision. Each trial starts from a fresh MDBX environment, so revisions from
one trial cannot invalidate the next trial's expected state.

The runner records raw rows for requests, hits, misses, fill attempts,
published entries, coalesced waiters, stale aborts, duplicate entries,
failures, successes, process peak working set and wall time. peak_rss_bytes is
a whole-process Windows working-set observation, not retained cache bytes. The
comparator does not expose a direct allocator or per-entry byte count. The
duplicate_entries counter is a lifecycle count, not a byte measurement.

The control suite requires:

- S0 performs one independent fill per reader and no coalescing;
- S1 performs one fill and N-1 coalesced waiters at writer rate zero;
- a 10/sec writer causes stale-fill rejection under the 150 ms delay;
- no-writer requests remain complete and non-empty.

## Reproduction

PowerShell commands:

    git submodule update --init external/libmdbx external/mdbx-containers
    cmake -S tools/persistent-bm25-singleflight -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build <build> --target persistent-bm25-singleflight --parallel 3
    ctest --test-dir <build> --output-on-failure
    <build>/bin/persistent-bm25-singleflight.exe prepare <raw-workspace> 64

The executable is source-bound to the measured commit through
PERSISTENT_BM25_SOURCE_COMMIT; CMake also reuses the pinned B0 source-view
digests. The measured GNU/MinGW C++17 Release executable is retained in the
raw workspace. Raw TSV, executable and CMake cache are hashed in the result
manifest.

## Observed result

| Readers | Writer rate | S0 fills | S1 fills | S1 coalesced | S0 wall ms | S1 wall ms |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 0 | 1 | 1 | 0 | 153.5 | 151.0 |
| 4 | 0 | 4 | 1 | 3 | 156.5 | 155.6 |
| 8 | 0 | 8 | 1 | 7 | 157.7 | 156.3 |
| 16 | 0 | 16 | 1 | 15 | 160.7 | 163.6 |

At 10 writes/sec, all reader fills rejected as stale under the forced delay:
S0 attempted N independent fills; S1 attempted one fill and coalesced N-1
waiters. At 1 write/sec no write landed during the 150 ms fill window, so the
rows are an intentional no-stale control rather than evidence of writer
freedom. The 0/sec controls had all readers complete successfully.

The S0 result demonstrates duplicate reconstruction work. S1 removes that
duplicate work for a fixed snapshot, but its wall time remains bounded by one
fill and waiter scheduling. This is a mechanism result, not a production
latency or throughput claim.

## Disposition

S1 — CONDITIONAL research direction. Proceed only with a bounded single-flight
prototype that also measures in-flight entry retention, cache fill failures,
connection incarnation, writer churn and cancellation. The next runner should
vary forced delay and writer timing, record raw arrays over multiple trials,
and use an explicit owner-issued connection-incarnation identity. Do not add a
production cache or public interface from this result.

Evidence status: IMPLEMENTED / TESTED for the isolated comparator;
NOT INTEGRATED, NOT QUALITY_QUALIFIED, NOT RELEASE_ELIGIBLE.
