# Conversation durable P4-4 implementation qualification

- Date: 2026-11-27.
- Status: **implementation tested; qualification OPEN**. This is an internal
  Draft result, not a deployment, release or merge receipt.
  The original receipt below is historical; see the dated 2026-11-30
  combined-tree qualification and HOLD decision appended below.
- Source: `feat/conversation-durable-p4-4-implementation@369e53a7`.
- Base: integrated P4-3 tree `8a092d515f99ed34e50ffbc7642cd2fb80e4ef8d`.
- Owner-approved contract: [admission v2 proposal](../conversation-durable-admission-v2-proposal.md),
  accepted at `aa0bae40` and integrated through #704.

## Confirmed in the implementation

- `ConversationEdited`, `ConversationTombstoned` and `ConversationRestored`
  use the existing source DTO variant and existing AMCE domain payloads.
- The active profile is `conversation_durable.v2.be.keys.sha256.values.witness2`.
  The historical witness1 profile is rejected before marker, row, counter or
  DBI mutation; no dual-reader or migration path is present.
- Coordinated admission preserves one source mapping per occurrence, exact
  targets, replay/conflict ordering and atomic allocator/history/generation
  publication. Correction remains a representation revision.
- `IConversationHistory` is the read-only seam; no public durable store is
  advertised. Current uses the existing three-DBI profile and owning,
  instance-bound continuations.
- Exact `EntryRef` target preflight includes the full reference charge.
- Current live-byte accounting retains the conservative row charge and adds
  retained historical content for Restore. Tool-call/result rows are ignored
  by the message fold without attempting a message-state map lookup.

## Executed checks

| Environment | Command/result |
| --- | --- |
| MSVC Release, MDBX OFF | `ctest --test-dir .build-p4-4 -C Release --output-on-failure` — **63/63 passed** at this commit |
| GNU/MinGW Release, MDBX ON | `ctest --test-dir .build-p4-4-mingw -R 'agent_memory_(conversation_durable_codec_test\|conversation_source_import_test\|mdbx_conversation_durable_test)' --output-on-failure` — **3/3 passed** |
| Source-shaped state parity | Durable tests cover v2 literals, Edit/Tombstone/Restore, Restore-to-Restore, sibling ambiguity, edit-after-tombstone ambiguity, exact targets, tool-call/result rows and Current continuation/frontier parity |
| Formatting | `git diff --check` and `git diff --cached --check` passed before publication |

The GNU build uses the currently pinned mdbx-containers tree (`c2a2326`, the
pre-#336 pin). The combined #335/#336 dependency tree is qualified separately
in Draft #705 and has not been merged into this P4-4 branch.

## NOT RUN / blocked gates

- Frozen 2048-root/page-32 Current benchmark, repeated latency percentiles,
  allocations, peak RSS, transaction duration, persisted bytes and larger
  32768-root regimes remain **NOT RUN**. The current plan therefore makes no
  long-history serving or projection/checkpoint claim.
- Full MDBX fault/ASan/UBSan and installed-consumer qualification at the exact
  P4-4 head remain **OPEN**. The bundled MSVC MDBX build is blocked by the known
  parent `libmdbx` C compilation failure; parent-provided dependency lanes are
  not evidence for bundled support.
- The mandatory 65,537-admission scale fixture, native device/power-loss tests,
  production activation, migration, release and automatic merge remain outside
  this Draft.

The next acceptance action is the frozen Current decision screen on a named
host, followed by combined-tree qualification with the dependency-update line.

## 2026-11-30 combined-tree qualification

**Decision: HOLD, no automatic #706 merge.** Architecture and exercised semantic
regressions are qualified; the complete Current serving screen is not. The
2048-root/eight-edits fresh-process p95 is 320.535 ms after the final fixes,
above the frozen 100 ms threshold (earlier run: 481.965 ms). See the
[executed Current screen](2026-11-24-conversation-durable-current-plan.md#2026-11-30-execution-bounded-fold-and-opt-in-immutable-cache)
for setup, distributions, actual mapped-memory accounting, rejected baseline
and explicit unexecuted regimes. P4-5 is not started while this gate is open.

### Integrated dependency and reviewed corrections

#705 was independently qualified and ordinarily merged as
`db01d79dcc24452cfe822c7eb72a91aa50e4e43f`, preserving both upstream fixes and
the exact directional OLD-to-NEW guard. Reconciliation is
`29cc5f51ed1993c7c96a8088dbd794c755bf41a0`; mdbx-containers is
`b28ce3a969ccde427e699cbb3ece74d35acc08c5`, libmdbx remains
`fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f`.

- `c84cd215`: retained fold memory is separate from cumulative decoded work;
  replaced content is released, preparation precedes oversized ownership,
  historical scans stop at the first later original admission, and ancestry
  validates decreasing EntryIds instead of quadratic visited lookup. Four
  regressions failed against preserved `7048e76c` before the fix.
- `b9ffaedd`: optional bounded immutable instance-local Current cache, disabled
  by default, without a new DBI or persisted schema.
- Independent source review found transient vector-storage undercharging and
  a concurrent-eviction fallback race. `a9df2dcb` fixes both, with vector-growth
  and deterministic cross-reader unwind-window regressions. The same review
  identified false-zero Linux write metrics, failed-attempt cache-hit counting
  and incomplete benchmark metadata comparison; the harness at `91f686ad`
  corrects all three.

Three DBI, numeric IDs, ByteBuffer/ByteView, AMCE/AMXR wire formats and the
v2-only durable path are unchanged. Correction remains separate from source
occurrences; no raw append bypass, migration, activation or release.

### Semantic and failure evidence

- Unchanged in-memory oracle: three seeds x 192 source-shaped steps (576),
  256 edits and 128 Restore-to-Restore transitions; exact historical refs,
  revisions, metadata/provenance, ambiguity, deletion/restore and quotas.
- Later admissions and representation corrections after a pinned continuation;
  old frontiers after later suffixes; replay/conflict at quota and after reopen.
  No retargeting of stored targets to latest revisions.
- Large historical Restore passes exact live minimum (319,408 bytes in the
  pre-final vector fixture) and refuses one below. A 64 KiB preparation budget
  refuses before a >=64 KiB owning allocation or complete decode.
- GNU Release allocation matrix: 300 actual precommit faults: create 18, import 58,
  Edit 70, Tombstone 70, Restore 84; coordinated mapping/witness/allocator/
  history/generation rollback verified. The prior post-commit diagnostic
  allocation is gone in the separately qualified dependency matrix.
- Process harness: 52 crash points and 34 admission races with native
  MDBX_BUSY writer-lock evidence (18 state races), plus initialization and
  reader races; reopen/raw/history/Current parity retained.
- Cache tests: owning metadata/identity/content, scope and token keys, exact
  retained frontier after corrections, capacity fallback, eight owning-result
  allocation faults and four threads x 20 cache-hit reads. Observed tools are
  never executed by decoding.
- Actual historical witness1 executable created a populated DB; witness2
  executable refused it with initialization enabled and all three DBI logical
  rows unchanged. Reverse witness2-to-witness1 refusal also preserved rows;
  the creating executable reopened each DB at one Entry/generation 2.
  Logical snapshot SHA-256:
  `e0a2e3597f5ef9e3649ae7369bfd833a9ecf5e9b65535205c990d493fbec995e`
  (v1), `e1a4c4aadd6d6ec8a0718695391f9a2cf3f85c66176219f9b79d9fe9500b77bf`
  (v2). This is real cross-executable rejection, not marker mutation, and
  does not claim a dual-reader or bytewise witness-version equality.

### Build, install and hosted receipts

Local logs are retained under `.artifacts/p4-4-final-20261130/`:

| Lane | Result at publication |
| --- | --- |
| GNU MinGW 15.2 Release, MDBX ON / JSON OFF | Final full 113/113, 112.17 s |
| MSVC 19.44 Release, MDBX ON / JSON OFF, bundled deps | Final full 117/117, 149.75 s |
| WSL Ubuntu GCC 15.2 Release, MDBX ON | Final full 117/117, 53.85 s |
| WSL GCC Debug ASan + UBSan + leak/halt | Full 117/117, 437.81 s, no sanitizer failures |
| WSL GCC Release, MDBX OFF / JSON OFF | Full 65/65, 1.89 s |
| MSVC Release, MDBX OFF / JSON OFF | Full 65/65; install PASS |
| Windows installed and relocated C++17 consumers | 6/6 each; 155 public header hashes match, private headers absent |
| Header manifest and version policy | Positive/expected-negative controls PASS; exports have no source/build/dependency/original-prefix leakage |
| #705 actual post-main Packaging | [46375675556](https://github.com/LimiNode/agent-memory-cpp/actions/runs/46375675556) SUCCESS |
| #705 actual post-main CI | [46375675546](https://github.com/LimiNode/agent-memory-cpp/actions/runs/46375675546) SUCCESS |
| #706 source `91f686ad` hosted CI / Packaging | [CI](https://github.com/LimiNode/agent-memory-cpp/actions/runs/46377096237) failed only MSVC Debug cache-test timeout; [Packaging](https://github.com/LimiNode/agent-memory-cpp/actions/runs/46377096162) SUCCESS |
| #706 follow-up `c833e1ce` hosted CI / Packaging | [CI](https://github.com/LimiNode/agent-memory-cpp/actions/runs/46380105507) running; [Packaging](https://github.com/LimiNode/agent-memory-cpp/actions/runs/46380105518) SUCCESS |

The initial WSL full-suite failure was a Windows-format worktree gitdir in
the numeric-storage receipt producer, not a backend failure. Explicit Linux
`GIT_DIR`/`GIT_WORK_TREE` produced 117/117; no assertion or test was disabled.
The earlier reported MSVC bundled blocker is superseded by the successful
standard bundled build above.

The hosted MSVC Debug cache timeout was isolated locally: all eight functional
cache cases pass separately; the owning-result allocation sweep fails or hangs
under checked STL. Existing allocation fixtures already exclude that mode
because checked-STL proxy allocation can occur during noexcept construction.
The follow-up retains every functional case, prints case names, and explicitly
marks only that sweep NOT RUN for `_MSC_VER && _ITERATOR_DEBUG_LEVEL > 0`.
Local Debug cache CTest passes 1/1 in 1.50 s; the original failed run remains
linked above. It is not counted as a successful Debug fault-injection sweep.

Windows OFF/package receipt SHA-256:
`2a3712ba27d99bb3515a512c164131521c8db111dc6fdfafacfd2f528432c3cd`.
Final outcomes are appended when complete, not inferred from older green
workflows. Benchmark and populated cross-version fixtures remain at
`C:/tmp/current-screen-evidence-20261130/`; no unique logs were cleaned.

### Open findings and explicit NOT RUN

- Failed state-heavy fresh-process Current gate; full declared screen and
  paired sync-write/correction performance comparison remain incomplete.
- No beyond-65536/P4-5 evidence, public durable API or installed durable
  consumer claim. Public read-only/import consumers are not a public durable
  profile. A separate stacked Draft is conditional on P4-4 acceptance.
- Controlled cold OS-cache, device/power-loss tests and valuable-v1-data
  activation inventory are NOT RUN. Process termination is not power-loss proof.
- No production activation, database deletion, migration, release or #706 merge.

### 2026-11-30 follow-up: fault isolation, phase profile and oracle closure

The hosted MSVC Release timeout at `06b77ee3` was reproduced as a scheduling
reliability risk, not as a semantic failure: the same 788 allocation ordinals
pass locally when the five operation matrices are registered as five independent
CTest cases, each retaining the original 120-second timeout. The matrices still
perform synchronous fixture creation, every real `bad_alloc` ordinal, raw
three-DBI rollback checks, reopen/replay, retry, conflict and owning-result
assertions. Three MSVC repeats were 15/15; GNU was 5/5. Local phase totals show
fixture setup and reopen dominate, but the runner-specific hosted variance is
not proven. See the source-bound external receipt
`E:/_repoz/agent-memory-workspaces/p4-4-release-fault-v1/README.md`.

An opt-in diagnostic profiler was added for Current. On the existing 2048-root,
eight-edit fixture (18,432 events, page 32), an unprofiled fresh read measured
about 240 ms and the profiled read about 252 ms; the latter is diagnostic only
and must not be used for the 100 ms serving gate. The unprofiled work was
55,298 physical rows, 18,432 frame decodes and 17,525,646 raw bytes
(approximately 16.7 MiB / 17.5 MB). One sample's
exclusive diagnostic phases were approximately row lookup 66.4 ms, row
validation 113.1 ms, frame decode 45.2 ms, fold 27.5 ms, cache promotion 1.8
ms and output 0.15 ms. The phase hook is disabled by default and performs no
clock reads in the normal serving path.

The benchmark now has a separate `verify` process. It reconstructs the unchanged
in-memory authored oracle, checks canonical history lineage, compares complete
Current pages including identity, exact content, status, references, origin
metadata and continuation shape, and covers 25/50/75% plus latest frontiers and
isolated first pages. Verification runs before timing in a fresh process, checks
that the database hash is unchanged, and refuses to treat declined reads as
successful timing samples. The comparator has 14 negative semantic controls.
Timed query execution remains separate and its results are not presented as a
substitute for the outside-timer oracle verification.

## 2026-12-01 Cold Current optimization qualification

**HOLD remains.** The accepted baseline is
`6dc1d5944a447d5eeee57c2a77374c63d376b406`; optimized backend/SHA/test source is
`afdd08f35aedf2802d5315b6dff802e408bf13cf`. The
[dated Current screen](2026-11-24-conversation-durable-current-plan.md#2026-12-01-cold-current-optimization-local-improvements-hold-retained)
and [compact receipt](2026-12-01-current-optimization.receipt.json) record the
eight cumulative ablation candidates, all fresh-process observations/maxima,
thirteen complete formal regimes, refined phase attribution and separate
resident-memory sampling. Raw artifacts and build/test logs are retained at
`E:/_repoz/agent-memory-cpp/.artifacts/2026-12-01-current-optimization-v1/`.

The rotating edit8 baseline/combined p95 is 272.139/216.800 ms. The final
independent formal candidate screen gives **206.494 ms**, still above the
unchanged 100 ms criterion; repeated edit8 pages are 0.094 ms p95. Do not mix
these batches into a more favorable speedup ratio. The prior 320-to-252 ms
change in qualification runs was not an algorithmic optimization. The cache
remains opt-in/default zero, capped at 64 MiB. No serving-envelope narrowing,
fourth DBI, persistent checkpoint, checksum change, migration, production
activation, merge or P4-5 work is included.

### Regression, integrity and ownership checks

- GNU MinGW 15.2 Release, MDBX ON / JSON OFF: full **119/119**, 86.67 s.
- MSVC 19.44 Release, MDBX ON / JSON OFF: full **123/123**, 109.63 s.
- MSVC Release, MDBX OFF / JSON OFF: full **66/66**, 11.22 s.
- The five fault cases retain 120-second timeouts and all original actual
  ordinals: GNU **18/58/70/70/84 = 300**; MSVC
  **21/130/193/189/255 = 788**. Every injected failure remains precommit rollback,
  with raw three-DBI, reopen/replay and retry checks. The fixed-key optimization
  is scoped to Current rather than reducing writer fault coverage.
- Complete durable golden/corruption, crash/concurrent admission, historical
  frontier, correction, Restore ancestry, retained-memory and refused-budget
  regressions pass in those full suites. The optimized traversal removes only
  a duplicate physical fetch; generation and checksum validation remain.
- SHA known answers cover independent binary/block-boundary vectors, million-a,
  all incremental splits of a binary fixture, copied accumulator states,
  repeated finish and empty update. The algorithm and persisted digest bytes
  are unchanged. This host has no native CPUID SHA support; no hardware path or
  new crypto dependency is present.
- Borrowed/private revision decoding shares framing with owning decoding;
  parity, every truncation, null/empty input, correction receipt and prefixed
  versus unprefixed checksum/corruption controls pass. Owning AMCE/public
  results are constructed before transaction exit; no borrowed view escapes.
- Standalone comparator/runner controls: **2/2**, including all **14** semantic
  negative controls and seven Python runner controls. An independent PowerShell
  recomputation also confirms the receipt's estimators, maxima, oracle success
  and immutable database hashes for eight ablations and thirteen formal regimes.
- Windows C++17 installed consumers **6/6** and relocated consumers **6/6**
  pass against the rebuilt MDBX-OFF package. All 155 installed public header
  hashes match source; private headers are absent. Relocation uses a fresh
  consumer build with the original prefix unavailable, and exported CMake files
  contain no source/build/dependency paths. Header-manifest positive/expected
  negative and package-version controls pass. This does not advertise an
  installed public durable backend; that remains gated beyond P4-4.

Read-only independent source review covers the optimization from `6dc1d594`
through `afdd08f3`, including a separate SHA calculation review. It reports no
actionable correctness findings; the suggestion to distinguish logical
authenticated preimage bytes from actual SHA update bytes is incorporated.
That review did not execute builds or measurements and does not close the
serving gate. A further packaging guard explicitly rejects accidental install
of the new private diagnostic header; it is excluded from installation and
the public-header self-sufficiency manifest.

ASan/UBSan and exact-head hosted CI/Packaging receipts are reported with their actual final outcomes in the
[#706 handoff](https://github.com/LimiNode/agent-memory-cpp/pull/706).
No success for an unfinished lane is inferred here. Earlier successful
receipts above remain historical evidence, not substitutes for that handoff.

### Open acceptance and next decision

The 2048/edit8 first-page gate remains a measured failure, not a harness or CI
problem. Separate sampled non-database memory remains below 64 MiB, but does
not establish absence of unsampled peaks. Controlled cold OS cache, full
factorial standalone optimization attribution, all declared Cartesian regimes,
paired synchronous write/correction timing, beyond-65536 streaming/P4-5 and
device power-loss qualification remain **NOT RUN**.

The Current note contains only a measured proposal for a separately approved
versioned checkpoint/materialization experiment. It explicitly requires an
integrity-coverage decision rather than hiding corrupt retained canonical
history behind a derived checkpoint, exact correction/frontier invalidation,
oracle parity, bounded memory and the already fixed persistence/write gates.
No new persistent format or source of truth is implemented. Owner review of
that proposal is the next architectural decision; #706 stays Draft/HOLD.
