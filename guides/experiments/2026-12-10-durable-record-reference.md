# R1: neutral record memory reference controls

- Status: experimental API and in-memory reference implementation. No persisted
  bytes, MDBX layout, production activation or release eligibility.
- Agent Memory base: `07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5`.
- Cross-check: ADELIA main `30a27a22e4163e505ee7b6cae04667b7dd6d3186`,
  Draft [#325](https://github.com/LimiNode/adelia-cpp/pull/325)
  `1f460fd5f4fde577969f48620017d70b7aaecef6`. No ADELIA code or header
  dependency. The D1 protocol header/source, file-store header and execution
  contract have identical blob IDs at those refs. ADELIA owns D1 semantics
  and interpretation.

## What this slice demonstrates

`InMemoryDurableRecordStore` is an executable local oracle for the neutral
operations in [DurableRecordStore.hpp](../../src/agent_memory/storage/DurableRecordStore.hpp).
One store binds a host-provided scope; streams and batch identifiers carry that
scope and an owner-assigned opaque name (1–256 bytes). An adapter must supply an
injective identity mapping in its selected namespace; a scope is not a grant,
an owner identity or a portable external reference. Do not equate the local
names or record sequence to AMXR, `EntryId`, workflow identity, logical operation
identity or a causal clock.

The reference checks every expected head under the same lock, even an empty or
guard-only stream. A non-empty batch must provide one expected head per written
stream. Interleaved records are checked in per-stream sequence order; original
append indices and count are preserved across the whole batch. A verified
predecessor must exactly match the last qualified digest from that stream.
Sequence starts at one, reserves the maximum value and cannot wrap. The local
ordinal is never exposed as causal information.

Copies and receipt construction happen before publication. Prepared map nodes
transfer without allocation, using equal allocators and non-throwing comparators;
all readers and writers are serialized for the whole operation. Allocation
failure before transfer does not consume any position or batch identity.
This tests local exception safety, not process termination or recovery.

SHA-256/v1 covers the exact payload byte sequence, with the canonical profile
name and revision qualified separately. Empty bytes are allowed. Unknown
semantic schemas with a supported digest are stored unchanged; an unsupported
integrity algorithm or a wrong digest is not a semantic interpretation result.
Admission verifies each payload and link. The in-memory backend keeps immutable,
owning values and relies on that admission invariant rather than claiming a
persistent prefix scrub after external corruption. D1 LocalFileStore recovery,
format validation, physical-tail reads and unpublished/torn records require
separate adapter evidence in R2/R3.

Admitted record counts, per-record payload bytes, expected heads, batch bytes,
total retained charge and stream/receipt counts are bounded before publication.
These are logical record/identity byte charges, not exact allocator/RSS limits.
Quotas of zero forbid the corresponding work. Each exact read takes a
record/count-and-byte budget; commit lookup counts both ordered refs and original
guards and returns the complete receipt or a refusal. Range reads have bounded
item and byte output, plus at most one lookahead from a seek into an ordered
stream. `Partial` returns the next inclusive position. If the first record cannot
fit, `BudgetExhausted` returns no record and preserves that position.

A pin retains an instance-bound visibility ordinal, not a transaction,
authorized view or portable cursor. Exact and commit lookup can use the same
pin; pinned ranges remain stable across appends. A foreign or empty pin
is refused. Callers must not use a historical `NotFound` result to infer no
commit at the current head.

The in-memory reference reports `Committed` or `Conflict` for otherwise valid
mutation conditions. Expected-head mismatch and any repeated confirmed batch
ID are conflicts. Malformed input, incompatible integrity algorithms and
capacity outcomes remain distinct. A persistent implementation may need
`Unavailable` and `Indeterminate`; neither maps to an authoritative absence
nor a D1 `Conflict`. Reconciliation of lost acknowledgement must read the
unfiltered current receipt, compare its original guards and dereference the
ordered positions to compare exact envelope bytes/metadata with the retained
request. Mere batch ID presence is not proof that the same proposal committed.
Reads, reconciliation, and replay dispatch no effects.

The [C++17 consumer example](../../examples/durable_record_memory.cpp) exercises
an atomic workflow and attempt append with a guard-only authority head. It is
also compiled by the installed-package consumer; it is not the ADELIA adapter.

```cpp
using namespace agent_memory;
const ScopeId scope{"example"};
InMemoryDurableRecordStore store(RecordStoreOptions{scope});
const RecordStreamId stream{scope, "example-owner/workflow"};
const RecordBatchId id{scope, "transaction-1"};
const ByteBuffer bytes{0x00, 0x80};
auto digest = digest_record_payload({"example-owner/workflow-state", 1},
    {bytes.data(), bytes.size()});
const RecordBatch proposal{id, {{stream, 1, std::nullopt}},
    {{{stream, 1}, digest, bytes, std::nullopt}}};
if(store.append_batch(proposal) == RecordMutationStatus::Committed) {
    const auto captured = store.capture_frontier();
    if(captured.frontier) {
        const auto result = store.read_range(stream, 1, *captured.frontier);
        // Found contains one owning record with its exact original batch membership.
        (void)result;
    }
}
```

## Reproduce the local reference test

Configure CMake with C++17, `AGENT_MEMORY_BUILD_TESTS=ON`,
`AGENT_MEMORY_ENABLE_MDBX=OFF` and `AGENT_MEMORY_ENABLE_JSON=OFF`. Build the
`agent_memory_durable_record_store_test` target and run
`ctest -R '^agent_memory_durable_record_store_test$' --output-on-failure`.
The fixture uses separate workflow, provider-attempt and authority streams
with guard-only authority CAS. It covers interleaved original membership,
binary and unknown schema preservation, malformed envelope/digest,
predecessor mismatch, stale CAS, duplicate/conflicting batches, failure after
partial preparation, concurrent writers, quotas, pinned seeking, and local
lost-acknowledgement lookup. It invokes no owner decoder or external effect.

Local 2026-12-10 result: MinGW/GNU 15.2 Release, MDBX and JSON disabled, CTest
1/1 passed. The example compiled and executed from both the installed and
relocated C++17 package. No backend-only header was needed.

NOT RUN by this in-memory reference: process termination, close/reopen,
device/power-loss and production recovery claims. ADELIA adapter mode A
and mode B, which must separately prove preservation of their D1 guarantees,
are not implemented here.

## 2026-12-11 corrective qualification

The shared contract now separates a local position from exact external
`QualifiedRecordRef` ownership. Host-issued `ExternalObjectRef` (AMXR) identifies
the logical journal; a separate nonzero 16-byte creation incarnation prevents
substitution after replacement or namespace reuse. No persisted layout is
selected by this change. Local-only R1 remains useful without an external
identity, but it does not resolve qualified evidence. A physical prefix
never substitutes for either identity component.

The original commit now also returns its local publication ordinal. A
`RecordHistoricalFrontier` names a verified store identity and exact
`(batch, publication ordinal)` receipt. Resolve that receipt to issue a fresh
owning instance pin; an empty history has no such anchor. Do not serialize
`RecordFrontier`, reinterpret an ordinal as causal time, or substitute latest.
R1 proves ownership, instance rejection and exact same-instance resolution,
not reopen or permission. Matching identity after a real reopen still requires
verified retained history on the durable backend.

`head`, `capture_frontier` and `resolve_frontier` return typed read outcomes.
Output counts/bytes and work counts/bytes have independent ceilings. R1
charges logical values instead of re-decoding members already admitted into
its immutable state; the persistent backend must account for actual verification
work. An insufficient budget yields no head or frontier. A foreign identity
or unbound profile is distinct from verified absence. No mutation failure here
implies a durable commit result.

R1's one-scope store binding and 1–256-byte opaque stream, batch and profile
names are a **narrow D1 subset**. Binary NUL/high bytes within the boundary
are accepted unchanged. D1 has longer usable IDs and separate LocalFile
limits. R1 reserves the maximum unsigned sequence (reports a resource refusal);
D1 can accept it as the final position and subsequently refuse advancing the
head. The D1 adapter must explicitly detect incompatible input without
truncation or returning `Conflict` for resource/profile mismatch.

Corrective fixture: 280 deterministic multi-stream proposals compared to a
separate vector state model; original guards, transaction coordinates and
member order; independent logical quota boundaries; zero/MAX sequence and
exact binary-ID boundary; failure injections before record preparation,
after individual record nodes, and after the receipt node; owning result
and pin lifetime through destruction/replacement; shared-pin concurrent
reader/append; empty and binary SHA-256 golden vectors. MinGW 15.2 Release
and MSVC 19.44 Release each passed the targeted CTest (MDBX/JSON off).
On implementation commit `7b4ac8317fff6c81974e80f786229411ccb73365`,
GCC 15.2 WSL Debug with `-fsanitize=address,undefined -fno-omit-frame-pointer`
also passed the targeted CTest (1/1, MDBX/JSON/Zstd off). The MinGW C++17
consumer built and ran against the installed package and again after that
installation was moved and reconfigured from a fresh consumer build.
Persistent reopen, R2 corruption coverage and production/serving qualification
remain separate.
