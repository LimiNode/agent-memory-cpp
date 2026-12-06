# Product Search frontier: native MDBX transaction ID

Date: 2026-12-06. Research baseline:
`main@459244a44775453c73842c03fbe57db192a02b84`. This is a standalone
synthetic experiment, not Product Lexical Path implementation, authorization,
quality qualification or release evidence.

## Question and decision rule

Within one continuously open MDBX environment, can two short read transactions
enclose filesystem hydration without losing evidence of any intervening MDBX
change? The proposed comparison is an equality check of the native read IDs
from T0 and T1. It is intentionally conservative: even a commit to a disjoint
subsystem may invalidate the request. Equality is useful only after independent
verification that the operation observed a coherent publication to start with
and that non-MDBX evidence also remained valid.

Reject F1 as a reference witness if any tested relevant committed change
passes, a context change passes on equal numeric IDs, or the test confuses
unchanged state with an aborted write. If those controls pass, quantify
availability cost and retain F1 only as a **conditional reference**, not a
production decision.

## Mechanism and comparison

Pinned libmdbx gitlink `fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f`:
the checked-in amalgamation reports `0.14.2.239` and embedded upstream
commit `f02137acbc04acd95f1acc9b20a0a3b8e4f71867`. These are distinct
identities; the runner binds the gitlink and compiled source hash rather than
mistaking the embedded version marker for the enclosing Git revision.
Pin of mdbx-containers: `b28ce3a969ccde427e699cbb3ece74d35acc08c5`.
`mdbxc::Transaction::handle()` already supplies the live native handle for
`mdbx_txn_id()`; the public libmdbx header specifies that for active
read-only transactions it denotes the snapshot being read. No wrapper
extension, new production DBI, persistent counter or public API is needed
for this experiment.

| Arm | Evidence compared | Disposition |
| --- | --- | --- |
| F0 | Re-read only the old selected canonical row's revision | **NO-GO** as whole-query proof; explicit negative control |
| F1 | Same continuously open environment and equal active native snapshot IDs | **CONDITIONAL**, conservative in that environment, subject to independent gates |
| F2 model | Scope-local lexical publication version | **NO-GO** alone: separate eligibility/canonical/lifecycle changes can leave this version unchanged |
| F3 model | F2 plus selected canonical identity/revision and source/policy evidence | **NO-GO** for this concrete composite: unselected eligibility and ABA remain uncovered. Other composites **HOLD** pending identified producers |

This note uses F0–F3 for witness comparisons; “concurrent workload” below is
the second experimental stage, not the F2 scoped-witness arm.

The fixture uses the real pinned wrapper and native snapshot API on a tiny
synthetic environment. All arms apply the same external and publication
preconditions. The winner and score are computed independently at T1 in
deterministic controls to expose false acceptance; F0 and F3 compare the
**old selection** only. The toy single-term BM25 uses population-wide N, DF
and average length before eligibility. It does not substitute for the
production scorer. Synthetic counters record where writes occurred for the
workload oracle; they are not candidate production witnesses. See the
[native runner](../../tools/product-search-frontier/frontier.cpp) and
[experiment driver](../../tools/product-search-frontier/run_frontier.py).

The production counterexample to treating lexical sequence as universal
coverage is the existence of independently committed canonical mutation
seams: [knowledge units](../../src/agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitStore.cpp),
[projections](../../src/agent_memory/infrastructure/mdbx/MdbxProjectionStore.cpp)
and [manifests](../../src/agent_memory/infrastructure/mdbx/MdbxResourceManifestStorage.cpp)
are not required to advance the lexical adapter's
[publication sequence](../../src/agent_memory/infrastructure/mdbx/MdbxPersistentLexicalIndex.cpp).
One resource generation does not cover new query members. F2/F3 are models
of these incomplete claims, not tested production implementations.

## Deterministic controls and scope

The runner checks unchanged state, changed selected revision/supersession,
new winner, an unselected update changing BM25 statistics without changing
the winner, delete, new eligibility without a lexical write, ABA, unrelated
commit, rollback, external-process commit, reopen, foreign environment,
policy/grant/disclosure changes, source binding change, corrupted source
bytes and two incomplete-publication boundaries. A deterministic child-process
handshake places the external commit after T0 has closed and before T1 starts.

The independent gates below remain mandatory:

- **Environment incarnation.** Equal numeric IDs occurred after reopen and
  for distinct environments. An environment must remain open and retained
  through the operation; attached connection address and pathname alone do
  not forbid host disconnect/reconnect. For attached operation, require
  a host no-reconnect lifetime or independently proven incarnation identity.
- **Whole publication.** The fixture uses an index/manifest agreement check;
  numeric ID equality did not make the pre-existing incomplete publication
  a valid observation. The production publisher must independently establish
  coherent membership, source state and admission evidence.
- **External policy and CAS.** The policy fixtures are test doubles, not an
  authority implementation. Host evidence must bind authenticated principal,
  scope/grant, access and disclosure decisions to non-reused versions and a
  validity interval containing the MDBX validation point. Linearizable,
  identical monotonic observations bracketing the DB snapshots could provide
  an equivalent protocol; an arbitrary callback response, timestamp,
  fingerprint, or a stale DTO by itself cannot. The fixture verifies bounded
  source bytes by exact string comparison after T0 closes. Product code
  would need its existing revision-qualified binding plus digest/range
  checks, not a stronger MDBX ID promise. This is not cross-domain ACID.

## Measurement procedure

From the experiment worktree, initialize the flat pinned dependencies and use
a disposable dedicated build directory. The workload is not part of the
production CMake or PR CI. Use an existing parent directory and a fresh output
leaf for every run. The driver requires Python 3.11+.

```powershell
git submodule update --init external/libmdbx external/mdbx-containers
cmake -S tools/product-search-frontier -B E:/_repoz/agent-memory-cpp/.build/product-search-frontier-gnu -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build E:/_repoz/agent-memory-cpp/.build/product-search-frontier-gnu --parallel 2 --target product-search-frontier
py -3 tools/product-search-frontier/run_frontier.py --exe E:/_repoz/agent-memory-cpp/.build/product-search-frontier-gnu/bin/product-search-frontier.exe --output E:/_repoz/agent-memory-workspaces/product-search-frontier-v1/gnu-matrix --mode matrix --duration-ms 2200 --compiler "GNU 15.2.0 Release x64"

cmake -S tools/product-search-frontier -B E:/_repoz/agent-memory-cpp/.build/product-search-frontier-msvc -G "Visual Studio 17 2022" -A x64
cmake --build E:/_repoz/agent-memory-cpp/.build/product-search-frontier-msvc --config Release --parallel 2 --target product-search-frontier
py -3 tools/product-search-frontier/run_frontier.py --exe E:/_repoz/agent-memory-cpp/.build/product-search-frontier-msvc/bin/Release/product-search-frontier.exe --output E:/_repoz/agent-memory-workspaces/product-search-frontier-v1/msvc-controls --mode controls --compiler "MSVC 19.44.35228.0 Release x64"
```

The workload measures one reader process per case, with 1/4/8 reader threads.
On the writer side: targets of 0/1/10/100 writes/s, relevant and independent
key families in the same environment, writers in the same process or another
process. Zero-write cases have no redundant writer/scoping variants. A tiny
actual file read is followed by 0 or 4 ms configured sleep to vary the
hydration window. Record actual observed duration and actual commits, not the
target timer rates. An external writer's planned duration includes a 500 ms
tail to cover reader startup and shutdown; its total commits and rate use the
writer's own interval. Per-request counter deltas show observed overlap with
the request rather than treating every external commit as overlapping.
No hidden retries, disk cache conditioning, repeated-run
variance estimate, or stable-tail claim. The shared execution host and
physical/OS cache state are uncontrolled.

Read capture/validation timings are **transaction envelopes**: wrapper setup,
reads, and release, not standalone native snapshot costs. No transaction is
held during source I/O. The witness comparison timing is a clock-bracketed
two-value comparison and can be on the order of clock overhead; it is not the
whole validator cost. RSS is process high-water mark including sample buffers.
The 100 ms post-observation guard distinguishes a budget outcome from other
failures, not hard deadline interruption. Source bytes and publication checks
are scoped fixture controls, separate from transaction ID equality.

## Observed results

The [source-bound receipt](2026-12-06-product-search-frontier.receipt.json)
binds both run receipts and the measured executables. Both compiler
configurations passed **19/19** deterministic controls, including the
external-process commit. The input main baseline, exact runner commit, native
source hash and all raw CSV SHA-256 values are retained. The committed receipt
is compact; raw arrays and exact executables are local evidence, not uploaded
as a release.

GNU Release on Windows 11 build 26100, Xeon E5-2696 v3, 36 logical CPUs,
approximately 128 GiB RAM: **78/78** cells, **35,473** attempts,
**25,371 success**, **5,079 conservative rejections** and **5,023 relevant
invalidations**. Zero false accepts, unexplained outcomes, failed gates or
budget cutoffs were observed in the fixture. The three nonzero target groups
achieved approximately 0.90–1.20, 8.84–9.34 and 60.69–64.26 writes/s,
respectively, not exactly 1, 10 and 100. MSVC workload and non-Windows runs
were not executed.

Selected four-reader cells below show the cost of conservative rejection even
when the writes do not affect the query. A 4 ms requested sleep produced about
15.4 ms median hydration in the highlighted external-writer cell on this host.

| Writer / requested hydration sleep | Attempts | Conservative / relevant rejections | Success/s | All-attempt p50 / p95 / p99, ms |
| --- | ---: | ---: | ---: | ---: |
| None / 0 ms | 560 | 0 / 0 | 254.0 | 0.405 / 0.558 / 0.621 |
| None / 4 ms | 280 | 0 / 0 | 126.8 | 15.343 / 16.483 / 30.820 |
| External independent, 63.7 writes/s / 0 ms | 564 | 284 / 0 | 126.7 | 0.376 / 0.482 / 0.562 |
| External independent, 62.6 writes/s / 4 ms | 280 | 272 / 0 | 3.6 | 15.494 / 16.232 / 30.124 |
| Same-process relevant, 62.7 writes/s / 4 ms | 280 | 0 / 276 | 1.8 | 15.212 / 16.108 / 31.023 |

For the external-independent 62.6 writes/s cell, p50 T0/T1 envelope was
32.9/29.8 microseconds, p99 was 95.3/118.3 microseconds, and p50 witness
comparison was 0.2 microseconds (clock-bracketed). Peak working set ranged
from 7.12 to 8.13 MiB across cells, including buffers. These values are
measurements of this fixture and timer regime, not production storage,
quality, latency or availability guarantees.

## Evidence boundary and next decision

- **IMPLEMENTED / TESTED:** standalone experiment only; deterministic controls
  and measured workload are attached to the exact experimental source.
- **INTEGRATED:** no production path, schema, API or defaults changed.
- **QUALITY_QUALIFIED / RELEASE_ELIGIBLE:** neither.

Keep F1 as a simple reference for testing a future, explicitly approved
one-environment profile. The next implementation gate is proof that the real
publication and policy producers cover the full query at T0/T1, before
validating any optimized scoped witness. To compare availability in realistic
windows, repeat the measured workloads with the actual retained-code paths
and fixture-independent deployment write/reader mixes. A rejection rate
from a tiny timer-paced fixture is not itself a product SLO.
