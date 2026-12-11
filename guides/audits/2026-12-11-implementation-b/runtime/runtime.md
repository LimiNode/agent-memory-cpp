# Runtime records, D1 and Conversation

## Scope and evidence

The source keys below denote exact **commits** throughout this section. Paths starting with `mdbx/` are relative to `src/agent_memory/infrastructure/`. Unless indicated otherwise, `DurableRecordStore.cpp` is in `src/agent_memory/storage/`. Fixture scripts are external to the build and can be run with Bash from the specified source tree, using absolute paths to the scripts. They require GCC, POSIX threads and a GNU-compatible linker. No persistent environment from a project or user is required.

| Key | Source | What was reviewed |
| --- | --- | --- |
| M | `f2045ba62a22bf5edb85a2e023d72f954190eae1` | Integrated R0 proposal, R1, Conversation public factories, reference and durable Current |
| R | #747 `6bba38089239d78ff302e75813492fdb2b095870` | Experimental R2 profile, admission, prefix and receipt work, read operations |
| P | #733 `75c4930cfc9da58f11938d42b8c77e897db0ae9c` | D1 local-file historical projection control |
| D | #750 `eaee4870c5cb656b7dea4aae809b491349883989` | D1 adapter, proposal mapping, fixture builder, reconciliation |
| S | #759 `fc7b58de90a641b55558b2d926d31faf2deec750` | Published scale methodology and limits |
| C | #760 `fbb783d2a7a5dfe4fc90d0e0dc5b626dfed5b08b` | Co-resident storage fixture and inventory |
| J | #762 `be38713be037dff756af33b76471e5fb804e0f6e` | Journal reducer and MDBX whole-cut audit |
| W | #764 `df1f1e843b9f01c0b3b58ba09e9637f27699f635` | Optional session fixture and storage adapter |
| F | #766 `7b7b832291925f1f05527d4177f36a25a2d4526f` | Native transaction refusal controls |

The release owner in `guides/first-release-profile.md` separates these optional profiles from Raw Markdown and Normalized-First. The R0 proposal in `guides/early-runtime-core.md` owns the neutral operation. Its status table is historical. R1 is executable on M, while R2, verified recovery and D1 session support require separate promotion. Shared code across branches is counted once.

## CODE-202 · Logical batch and retained charges disagree by eight bytes per commit

**P1 · REPRODUCED · high confidence · resource accounting and persisted profile parity.** Hold R2 quota qualification and dependent profile freeze until resolved. Independent preview profiles can proceed.

- **Invariant and location.** R `guides/durable-record-mdbx-profile.md:71–80` promises R1 logical arithmetic. M and R `DurableRecordStore.cpp:238–241,268–270,315–319,351` include a 64-bit publication ordinal. R `mdbx/MdbxDurableRecordStore.cpp:257–261` charges it on output. R `append_batch:719–736,773–789` leaves it out at admission and increments the persisted retained counter by the smaller amount. J retains the expression at line 746.
- **Smallest tested example.** One-byte scope, stream name, batch name, profile name and payload, one initially empty expected head and one first append. Compute 34 for the batch, 8 for the ordinal, 50 for the head, 42 for the ref, 150 for the member, 1 for the name and 34 for the new stream. Total 319 logical bytes. The R2 writer charges 311. This difference concerns logical admission, irrespective of native page size.
- **Evidence.** Run [check_record_limits.sh](check_record_limits.sh) and [record_limits.cpp](record_limits.cpp) against R and its two pinned MDBX dependencies. Each cell was observed on an independent fresh profile. Only one quota was lowered at a time.

| Limit in bytes, tested separately as batch and retained ceiling | R1 | R2 |
| --- | --- | --- |
| 310 | ResourceLimit | ResourceLimit |
| 311 | ResourceLimit | Committed |
| 318 | ResourceLimit | Committed |
| 319 | Committed | Committed |

- **Effect.** An owner can receive a different admission result for the same valid request and settings. After B batches the R2 counter differs by 8B logical bytes relative to R1, assuming otherwise identical admissions. No evidence of lost records.
- **Correction and reuse.** Extract one checked logical charge recipe for base receipt, guards, refs, members and newly written streams. Keep native work and page geometry separate. Add the four boundaries to a shared fresh-store factory test and repeat with a second append after reopen. Fix the additional cost in a checked operation before publication.
- **Compatibility.** No public DTO change is needed. The `S` row already persists the old arithmetic. Choose an explicit reject-old and fresh-create policy or qualify a versioned recount before accepting prior experimental journals. Merely changing new writes would leave mixed totals. No bytes changed here.

## CODE-201 · The R1 concurrent tests also pass with entirely serial scheduling

**P2 · REPRODUCED · high confidence · test discrimination.** M `tests/storage/durable_record_store_test.cpp:221–236,443–463`, `test_quotas_and_concurrent_writers` and `test_concurrent_reader_sees_one_publication_cut`.

The competing-writer condition and the pinned read condition are meaningful, but neither test requires overlap. Two deferred writers execute in get order. The deferred reader runs all 128 checks after publication. [check_scheduling.sh](check_scheduling.sh) runs the unchanged R1 test, then substitutes deferred launch at the three sites in a temporary test copy. Both executables printed PASS and exited 0. This establishes that the assertions alone cannot witness contention. It supplies no evidence of a production data race.

Require both writers to reach a synchronized start and use a bounded test-only phase latch to witness one operation pending while the other is publishing. For the reader, demonstrate a pre-commit pin, simultaneous pending writer, and post-commit pin, then compare old and new cuts. Reuse the existing membership and stale-guard assertions. Do not wait for another operation to acquire the same held mutex. Keep a timeout with diagnostic phase names. Test-only, no API or storage effect. Track before claiming deterministic overlap coverage.

## CODE-204 · Current pagination repeats the selected fold

**P2 · REPRODUCED · high confidence · known serving limitation.** M `src/agent_memory/storage/ConversationStore.cpp:404–431,480–495`, `InMemoryConversationStore::read_current`. Rereading all selected inputs is permitted by `guides/conversation-reference-store.md:119–125`. The explicit requirement is a completed input fold before exposing Current.

[check_pages.sh](check_pages.sh) builds [current_pages.cpp](current_pages.cpp). A single conversation has independent 128-byte messages, one revision each, with an eight-item page. Both traversals verify exact output order and complete item count. The two smallest counterexamples to proportional traversal cost are shown alongside larger runs.

| Messages | Pages | History visits | Current visits | Logical decoded bytes, History | Logical decoded bytes, Current |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 32 | 4 | 32 | 128 | 7,872 | 31,488 |
| 64 | 8 | 64 | 512 | 15,744 | 125,952 |
| 128 | 16 | 128 | 2,048 | 31,488 | 503,808 |
| 256 | 32 | 256 | 8,192 | 62,976 | 2,015,232 |
| 512 | 64 | 512 | 32,768 | 125,952 | 8,060,928 |

For this shape Current performs N × ceil(N / page size) selected visits under the per-call mutex, excluding ordered-map costs. These are API work counters. They do not measure MDBX I/O, RSS or latency. M `mdbx/MdbxConversationDurableInternal.cpp:1208–1234,1271–1305,1456–1486` has an optional instance-local cache with scope, policy, incarnation and frontier checks. Its public option defaults to zero at `mdbx/MdbxConversationImportSink.hpp:58`. A cache hit skips a fold, and the reference experiment does not measure that backend.

Keep the simple reference as an oracle. For optimized serving, measure hits, first pages, alternating conversations, correction and eviction under the existing cache protocol. Preserve authorization and completed-fold semantics, with no persisted reset or schema proposal. Optimized serving stays on its existing HOLD per `guides/conversation-durable-physical-contract.md:603–635`. No new blocker for bounded functional use.

## CODE-203 · The default D1 adapter can admit a batch whose receipt exceeds its reconciliation limit

**P2 · REPRODUCED · high confidence · integration and diagnostics.** D `tools/adelia-d1-record-adapter/adapter.hpp:21–23`, `adapter.cpp:75–114,217–233,257–284`, M `DurableRecordStore.hpp:150–154`, M `DurableRecordStore.cpp:407–411`, R `mdbx/MdbxDurableRecordStore.cpp:846–864`. W preserves the same lookup at `adapter.cpp:271`.

The adapter admits up to 256 guards and 256 records subject to backend quotas. A receipt counts the sum. The default read limit is 64 items. A valid one-member seed with its own head and 63 other empty guard streams commits. Reconciliation with that same adapter yields `EvidenceUnavailable`. Recreating only the adapter with 65 items yields `OriginalCommitted` on the same original request. The neutral probe independently reports `BudgetExhausted` at 64 and `Found` at 65 on both R1 and R2. This is a safe refusal. The limits are independent by design, but D1 loses the actionable reason on a critical operational path. No lost acknowledgment had to be simulated.

[check_d1.sh](check_d1.sh) takes the pinned ADELIA source root and M source root as arguments, from the D source root. It uses the actual D adapter over M R1. Its independent checkpoint measurement uses the D fixture's one-step coordinator and the ADELIA `30a27a22e4163e505ee7b6cae04667b7dd6d3186` fixed-plan codec. The in-flight and completed native payloads measured **730 and 1,049 bytes**. This single plan cannot establish a production payload distribution. The D1-over-R2 combination was not run here.

Add a host preflight for the required receipt item count, or classify an insufficient reconciliation budget separately. Reuse the shared charge helper from CODE-202 for output size estimates. Preserve independent physical work limits, require explicit resource selection and never infer absence or retry automatically after uncertainty. Document the recovery envelope and test 64/65 before presenting the default adapter as covering the full admitted proposal range. No change to persisted profiles. A new public outcome would require an explicit API decision.

## CODE-205 · Prefix verification materializes discarded payloads

**P2 · STATICALLY_PROVEN · high confidence · binary representation and performance.** R `mdbx/MdbxDurableRecordStore.cpp:561–590,636–653,668,754,839`. J adds `RowPayload::VerifyOnly` at lines 362, 585–613 and 1019, but `scan` at 661–667 still defaults to owning payloads.

The strict profile requires verification of preceding positions, digests and receipt membership. After hashing a borrowed payload and checking its receipt, R always calls `copy_bytes(payload)`. Even a one-record `head` or an append guarded by that stream discards the resulting owned payload. This is independent of whether the strict prefix scan can ever be shortened.

The native R run in [record_limits.cpp](record_limits.cpp) used one stream, one record per batch and alternating synthetic zero-filled payloads sized to the measured 730 and 1,049 byte checkpoints. The 512-row writer limit matches S. Each head threshold was checked at equality and one below. The modeled volume is the sum of earlier payload lengths over successful appends, excluding receipt copies, hashing, failed calls and independent probes. No allocator tracing or physical I/O measurement was used.

| Appends | Payload bytes retained | Modeled bytes passed to prefix payload copies | Min. observed head work items |
| ---: | ---: | ---: | ---: |
| 32 | 28,464 | 438,640 | 68 |
| 64 | 56,928 | 1,788,128 | 132 |
| 128 | 113,856 | 7,219,648 | 260 |
| 254 | 225,933 | 28,560,268 | 512 |

Append 255 returned ResourceLimit. The previously documented one-stream cost 2N + 5 with N prior records gives 513 work items. The default-scale 8,190-record admission boundary is an extrapolation for this shape, conditional on all other ceilings. The native experiment does not establish that latency scales by the same factor.

Reuse J's verification-only mode first for guard, head and receipt scans. Keep row digest, payload hash, membership, ordering and work accounting, and continue owning every returned payload. Consider selection-aware copying on exact and paged reads only after parity checks. No schema, public API or limits change required. Keep as a promotion performance task for R2. Reusing this helper alone leaves the quadratic cumulative verification work in place.

## Architecture, ownership and qualification limits

| Disposition | Evidence and decision |
| --- | --- |
| KEEP | M `mdbx/ConversationDurableCodecInternal.cpp:544–578` encodes revision tuples in 26 bytes, generation in 10 and source buckets in 46. Fixed-width big-endian byte order preserves numeric order within a family. M `mdbx/MdbxConversationDurableInternal.cpp:467–505,824–838` resolves full logical keys and compares the source witness for replay. A source digest is a bucket locator. AMCE revisions and source observations answer different questions. |
| KEEP | R record keys cost 11 + name length, hence 12–267 bytes. The fixed stream prefix orders unsigned big-endian sequences. A 4 KiB page would hold at most 341 or 15 keys respectively before values, page and node overhead. This bound is arithmetic only. Scope belongs in the descriptor. Stream and batch names are opaque owner identities, even when they look decimal. M `DurableRecordStore.cpp:144–156,231–254` uses numeric sequence maps, owning byte-name maps and call-local borrowed guard names. Retain exact equality and AMXR store qualification. |
| EXTRACT | CODE-202 is a shared logical invariant. M `DurableRecordStore.cpp:322–354` stages map nodes before publication under one mutex. R uses one native write transaction, including the CAS check. Keep the commit mechanisms backend-specific. |
| REUSE | M `DurableRecordStore.cpp:45–49` hashes a size-delimited borrowed payload. D `adapter.cpp:44–72,98–114,202–212` converts digest hex and payload ownership only at the D1 boundary. P relies on retained original guards because exact D1 members do not export them. D stores the caller's original guards. Neither path confers semantic or execution authority. |
| REMOVE | Remove discarded payload materialization only where CODE-205 proves that no caller needs the bytes. Preserve the owning result boundary and the independent Conversation reference path. |

J `DurableRecordStore.cpp:165–215` checks guard state and original ordered membership. J `mdbx/MdbxDurableRecordStore.cpp:989–1043` orders receipts by ordinal, traverses verified members and cross-checks heads and coverage under one read transaction. This is stronger evidence than resolving an individual proposal. It does not fence a concurrent writer. W's external session seam is outside the pinned D control. F `tests/infrastructure/mdbx/mdbx_durable_record_store_test.cpp:379–409` distinguishes post-commit acknowledgment loss and broken transaction refusal. No device or power-loss conclusion follows.

C `tests/infrastructure/mdbx/mdbx_recovery_storage_cohabitation_test.cpp:174–195,226–311` checks inventory and mismatched profile settings with one host context and independent operations. Its recorded subset uses 18 DBIs in 34 slots, leaving 16 free. It does not qualify the 83-DBI expanded composition or establish cross-profile atomic writes. A two-independent-runtime-profile scenario with coincident names and distinct identities, concurrent creation and fully interleaved reopen still merits its own integration control.

**Execution scope.** Direct Linux GCC/G++ 14.2 C++17 builds used the flags in the scripts, O2 for R1 scheduling and reference pages, O1 for the R2 and D1 probes, NDEBUG, pthreads and section garbage collection. The native R2 probe combined the exact R implementation and headers with M support sources. The R1 and context source blobs were checked identical. The pinned dependencies were libmdbx `fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f` and mdbx-containers `b28ce3a969ccde427e699cbb3ece74d35acc08c5`. A direct C build warned about missing build-flags metadata and the adapter used a deprecated DBI open API. D used its exact adapter and fixture builders with M R1 and the selected upstream ADELIA translation units. These are focused component probes. No complete CMake, installed-consumer, cohabitation, J/W/F, MSVC, sanitizer or multi-process qualification is claimed in this section.
