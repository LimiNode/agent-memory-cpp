# Early Opt-in Runtime Core and Durable Record Memory

- Original decision: 2026-12-10, **Runtime R0 proposal**. The baseline,
  examples and planning status below are retained for design history.
- Evidence baseline: agent-memory-cpp `main@07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5`.
  ADELIA `main@30a27a22e4163e505ee7b6cae04667b7dd6d3186`; its planning
  [Draft #325](https://github.com/LimiNode/adelia-cpp/pull/325) is pinned at
  `1f460fd5f4fde577969f48620017d70b7aaecef6`, not treated as merged code.
- Scope owners: [milestones](milestones.md), [storage and topology](storage-backend-integration-roadmap.md),
  [identity](identity-policy.md), and [A-lane/W0](agent-runtime-integration-roadmap.md)
  retain their respective contracts. This guide owns the proposed narrow
  neutral record operation, not those broader domains.

## Implementation checkpoint (2026-12-15)

At main `3a24d614`, R1 (in-memory reference and conformance), the
[experimental R2 MDBX journal](durable-record-mdbx-profile.md) including
`AMDR0002` and Verified Recovery (#799), and the independent Conversation
episode destination (#785) are integrated. They do not make ADELIA a
mandatory dependency. R3 integration, hosted private D1 qualification and
runtime episode publication remain separate gates. The R0 table and
feasibility sketch below are not current status or wire format definitions.
Use [storage qualification](storage-release-qualification.md) and the
[manifest](dbi-manifest.yaml) for the implementation and capacity cut.

## Decision and gap

Develop a backend-neutral immutable record store and in-memory reference
implementation as a parallel optional slice. ADELIA is the first concrete
consumer. It can select Agent Memory as the physical holder of authoritative
owner records without making Agent Memory the semantic or execution owner.
Keep its local-file path available as the first integration control. Do not
wait for Conversation Core, Current serving, BM25, ANN, graph, bi-temporal
reasoning, or the full A-lane. Do not add Runtime Core to required Raw Markdown
or Normalized-First capabilities.

The gap is not another `KnowledgeUnitKind` or a missing `ConversationEnvelope`
payload. The existing specialized stores do not expose an operation that
compares several **independent expected stream heads**, including a guard-only
head, and atomically publishes distinct opaque owner records with retained
**original batch membership**. `SourceOccurrence` replay, canonical-document
revision CAS and derived-publication admission each solve a different problem.

| Record/view | Owner and meaning |
| --- | --- |
| Canonical Conversation/Entry history | Conversation owner: source binding, new occurrence vs Correction, exact revisions, AMCE and Current fold. Not a runtime checkpoint or generic append surface. |
| Authoritative runtime record | Runtime owner chooses schema/bytes, meaning and when to commit. A selected record store preserves the authoritative bytes, transaction receipt and physical order. ADELIA owns active workflow, authority, scheduling, external effects, verification, recovery and continuation. |
| Historical runtime observation | May be a published copy or derived description with exact source ref, declared coverage and frontier. No power to resume, execute or stand in for the authoritative log. |
| Episodic / procedural knowledge | Use shared exact-source derivation where qualified. Semantic validity, freshness and scope are checked by their owners. |
| Search projection | Rebuildable access path, neither primary evidence nor authority; it may lag or be omitted. |
| Technical diagnostics | Separate operational telemetry. A log message is not a commit receipt, effect receipt or authority decision. |

Reads distinguish physical integrity, profile/schema interpretation, current
authority and epistemic validity. A verified digest is neither authenticity
nor current permission; a backend batch receipt is not an effect receipt.
Reading/replaying records never invokes tools or providers.

## Where to reuse, extend or keep separate

| Area | Exact fit/missing invariant | Decision |
| --- | --- | --- |
| Binary and identity primitives | [ByteBuffer/ByteView](../src/agent_memory/domain/ByteView.hpp), `ScopeId`, [SHA-256](../src/agent_memory/domain/Sha256.hpp) and [AMXR](identity-policy.md#4-canonical-externalobjectref-codec-amxr-v1) already have specific owners. | **REUSE** binary ownership, scoped equality and digest implementation; use unchanged AMXR only for genuine provider-issued references. Do not encode local record positions or batch IDs as AMXR by default. |
| Conversation Core | [Event contract](conversation-event-contract.md) distinct from physical transaction/catalog rules. Exact revisions, scoped snapshots, bounded refusal and transaction/evidence patterns transfer; source dedup and `NoChange`, Correction and Current do not. | **REUSE** ideas/tests or narrowly extracted code after proof; **KEEP** three DBIs, AMCE, identities, public semantics and persisted bytes unchanged. No migration. |
| Canonical document/resource | [Canonical content](canonical-content-storage-roadmap.md) owns immutable revisions, block edit rules, publication and physical encoding. Its revision chain is not a multi-owner append log. | **REUSE** exact references, context and publication tests; **KEEP** revision/edit/source semantics. |
| KnowledgeUnit and derived publication | [Unit identity](knowledge-units-roadmap.md#common-durable-knowledge-unit-identity) and [manifest/frontier](linked-derived-knowledge.md#authoritative-revision-binding) already qualify evidence. The graph-free [publication store](../src/agent_memory/storage/IDerivedPublicationStore.hpp) is not generic batch admission. | **EXTEND** the shared exact-input adapter only after EntryRef/RecordRef fixtures. **KEEP** `KnowledgeUnitId`, recipes, lifecycle, evidence freshness and index status. No per-event kind or second lineage framework. |
| Compaction and checkpoints | [CompactionHandoff](compaction-roadmap.md) is mutable progress fenced with a leased `JobId`, not immutable owner history. An immutable maintenance publication transition/evidence ledger, if an existing consumer needs it, is a candidate second scenario. | **KEEP** current checkpoint/lease semantics. Evaluate reuse only if one actual consumer needs history + guarded atomic transition evidence and the shared mechanism removes code without creating dual authorities. |
| Artifacts | [Artifact and ArtifactBinding](artifact-provenance-roadmap.md#33-artifact-and-artifactbinding) separate content from provenance. [FileRawBlobStore](../src/agent_memory/storage/FileRawBlobStore.hpp) already provides bounded verified range reads and atomic visibility, not crash durability, leases or GC. | **REUSE** content addressing/catalog; **EXTEND** a binary/retention/publication profile in R4 without breaking current APIs or implying file/MDBX ACID. |
| Runtime integration | A0/A1/A2/W0 already specify higher-level observations and views. None implements the neutral record protocol. | **NEW** only scope-bound stream/record/batch positions and coarse append/lookup API. **REUSE** runtime identities and provenance at the external adapter. |

An ADELIA-only MDBX adapter minimizes the number of translations but risks
duplicating concurrency, receipts, budgets and recovery checks. Evaluate its
complexity against the same tests; do not build a second production path just
to compare. A neutral store shares these mechanics without taking ownership
of type semantics. Specialized semantic interfaces over a common lower
mechanism may be smaller if another consumer needs different query or
publication rules. Require a second concrete use before extracting that lower
mechanism from existing implementations. Physically general wrappers may
belong in `mdbx-containers`; memory-specific record and policy contracts stay
here. No general `IDatabase`, `ITransaction`, `IConnection` or KV facade.

## Dependency DAG and release profiles

```text
C++17 binary / scoped identity / digest values
  -> Runtime R1 reference record protocol and conformance
     -> R2 optional isolated MDBX feasibility (separate physical-profile review)
        -> R3/B optional ADELIA adapter and durable conformance
ADELIA D1 file store -> R3/A historical idempotent projection control (independent of R2)
Artifact identities and FileRawBlobStore -> R4 retention/publication profile (independent design)
Exact evidence + publication contract -> derived EntryRef and RecordRef fixtures
```

Start neutral A0 reference mapping, A1 capture of opaque runtime-origin and
typed observation fields, A2 owner state/attempt records, and W0 exact opaque
checkpoint evidence early. They do **not** satisfy A0 Custom-unit projection,
A1 graph/global identity, sequence indexing or bi-temporal contracts, A2
procedure activation/statistics/jobs, or W0 working-context resume/provider
effect validation. Those existing prerequisites apply to their original
promises. Conversation internal acceptance and the separate public API proceed
in parallel. The EntryRef bridge follows that API; the RecordRef fixture can
use the reference backend without waiting for R2.

| Profile | Status at R0 | Independent acceptance |
| --- | --- | --- |
| Required Raw Markdown Technical Preview / Normalized-First | Existing gates unchanged | No Runtime Core or ADELIA dependency. |
| Early opt-in Conversation Core | Existing qualification path | Functional internal, optimized serving, public API and deployment are separate gates; no serving SLA is relaxed. |
| Runtime R1 reference | Specified; no evidence in this PR | Executable, bounded local CAS/read/fault/concurrency conformance; not persistent. |
| Optional Runtime R2/R3-B | Planned; not release eligible | Explicit physical profile, configured budgets, exact installed C++17 optional-MDBX consumers, conformance, process restart, and approved durability/activation policy. |
| External ADELIA R3-A | Planned here; ADELIA D1 local-file implementation observed | Verify the projection adapter, durable outbox/publication identity and stale/denied evidence; no mandatory new dependency for ADELIA Core. |

## Neutral identity and operation contract (R1)

The first slice does not commit across scopes, profiles or environments.
`RecordRef` selects exactly one immutable `(scope, stream, sequence)`
**inside one store history**. An identical local position or batch name in
another history is not the same evidence.

### Store qualification and durable historical anchors (2026-12-11)

| Coordinate | Contract |
| --- | --- |
| Logical store identity | Reuse a validated, exact host-issued `ExternalObjectRef` (standalone AMXR v1). The provider/instance/domain/kind recipe belongs to its issuer. This identity does not encode a file path, table prefix or authority. |
| Persisted incarnation | Separate nonzero 16-byte creation identity, issued uniquely by the trusted host per new independent history. Keep it across compatible reopens or relocation of that same history; create a fresh incarnation at replacement, reset or independent fork. Never reuse an incarnation to give substituted history the same identity. |
| External reference | `QualifiedRecordRef{RecordStoreIdentity{logical_store, incarnation}, local}`. Short local row keys and original batch members do not repeat external store identity. Require both components to match the verified opened profile; comparison is exact, not hash-only. |
| Physical location | Table prefix, environment and compact key encoding select and constrain a backend. They are not logical identities and cannot override the verified profile identity. |
| Open instance | Independent memory-owned token identity for `RecordFrontier`. The pin owns no transaction, is never serialized and is rejected by another instance, even after an intact reopen. |
| Batch/commit visibility | Host-scoped `RecordBatchId` is unique within one history. A confirmed receipt reports its local `publication_ordinal`; it is not a causal or global clock. |

`RecordHistoricalFrontier{store, batch, publication_ordinal}` is a
data-only coordinate suitable for an owner checkpoint or publication recipe.
It is **not** a serialization of `RecordFrontier`. The trusted host retains
it from a verified commit; an empty history has no committed anchor. On
resolution, validate the matching incarnation and read/verify the exact
receipt at the supplied coordinate; never substitute latest or a matching
batch ID at another ordinal. Issue a new instance pin only on success.
After reopen a persistent backend must still verify that the requisite
history exists. R1 exercises same-instance resolution and fail-closed
replacement; it cannot prove durable reopen. No persisted representation
of these new DTOs is fixed by R0/R1.

R1 may omit identity for local-only use; qualified reads or durable anchor
resolution then return `IncompatibleProfile`. A persistent profile must
carry the identity explicitly. A malformed supplied reference is
`InvalidRequest`, a different identity/incarnation is `ForeignStore`, a
verified missing receipt is `NotFound`, and a mismatched ordinal of a known
commit is `InvalidFrontier`. Identity and evidence references are not grants.

### Local sequence and owner identities

Streams are owner-defined, with one-based contiguous sequences: empty
head is `(next_sequence=1, last_digest=absent)`. Advance checked; no wrap,
holes, reorder or overwrite. The narrow R1 profile reserves `UINT64_MAX` as
an unappendable position; a valid request needing it is a resource/profile
refusal, not CAS conflict. Batch IDs are scoped to this record store and
unique over its committed history. Batch position, sequence, and publication
frontier are not semantic time, an event clock, or an external ID.

| Semantic identity | Owner / mapping |
| --- | --- |
| Run, workflow, plan revision, work item | External owner IDs, carried without loss in payloads; map opted-in observations through `RuntimeObjectRef` only when kind/issuer semantics fit. Do not fold observed revision into its stable-ID equality. |
| Logical operation, physical attempt, provider binding | Separate exact owner IDs for intent, attempt and provider interaction; reuse exact AMXR binding only if the external issuer and namespace recipe match. A record append does not allocate or execute one. |
| Runtime origin, observation order, traces and causal edges | Reuse `RuntimeOriginKey`, `RuntimeSequence`, `RuntimeTraceRef`, `CausalContextComponent` as observation/provenance semantics. Record order is independent; do not substitute `EntryId`, `KnowledgeUnitId` or cross-stream causal order. |
| Storage stream, committed batch, checkpoint | New scoped stream/member/commit identity only. Checkpoint is an owner-defined typed ref/anchor to immutable evidence, not a kind of stream sequence or a neutral resume permit. |

The proposed C++17 operation shapes below are aligned with the R1 reference
candidate, **not an installed release contract or frozen ABI**. R1 owns the
exact declarations and defaults; its fixture exercises the interface end to
end. Its `RecordStreamId` and `RecordBatchId` carry scope and owner-assigned
name; callers using refs outside a bound store use the qualified types above.
Scope is trusted host input, not a stand-alone grant.

```cpp
struct RecordPayloadProfile { std::string name; std::uint64_t revision; };
struct QualifiedRecordDigest {
    RecordPayloadProfile profile;
    RecordDigestAlgorithm algorithm; // sha-256 revision 1 in the first profile
    std::array<std::uint8_t, 32> bytes;
};
struct RecordEnvelope {
    RecordRef ref;
    QualifiedRecordDigest content_digest;
    ByteBuffer canonical_payload;
    std::optional<QualifiedRecordDigest> predecessor;
};
struct RecordStreamHead {
    RecordStreamId stream;
    std::uint64_t next_sequence;
    std::optional<QualifiedRecordDigest> last_digest;
};
using ExpectedRecordHead = RecordStreamHead;
struct RecordBatch {
    RecordBatchId id;
    std::vector<ExpectedRecordHead> expected_heads;
    std::vector<RecordEnvelope> appends;
};
class IDurableRecordStore {
public:
    virtual ~IDurableRecordStore() = default;
    virtual RecordHeadResult head(const RecordStreamId&, const RecordReadLimits&) const = 0;
    virtual RecordMutationStatus append_batch(const RecordBatch&) = 0;
    virtual RecordCommitResult lookup_commit(
        const RecordBatchId&, const RecordReadLimits&, const RecordFrontier*) const = 0;
    virtual ExactRecordResult read_exact(
        const RecordRef&, const RecordReadLimits&, const RecordFrontier*) const = 0;
    virtual ExactRecordResult read_qualified(
        const QualifiedRecordRef&, const RecordReadLimits&, const RecordFrontier*) const = 0;
    virtual RecordFrontierResult capture_frontier(const RecordReadLimits&) const = 0;
    virtual RecordFrontierResult resolve_frontier(
        const RecordHistoricalFrontier&, const RecordReadLimits&) const = 0;
    virtual RecordRangeResult read_range(const RecordStreamId&, std::uint64_t first_sequence,
        const RecordFrontier&, const RecordReadLimits&) const = 0;
};
```

- Profile ID/revision identify the owner-selected interpretation and canonical
  encoding; physically supported digest algorithm identity/revision is separate.
  Use the existing SHA-256 implementation over exact bytes, without round-trip
  text encoding; expose `ByteView` only for bounded borrowed calls and own
  returned bytes. Predecessor is the whole qualified digest of the immediately
  previous record (including previous profile if it changed); it is not causal
  evidence. First positions have no predecessor. Equal content across distinct
  immutable positions is allowed. Check framing, digest/profile equality, digest
  bytes and predecessor; owner-semantic validation stays outside the store.
  R1 has one canonical profile field on the qualified digest; the D1 adapter
  must validate equality of the two D1-side profile fields before conversion.
- A batch has nonempty appends and unique expected heads; every appending stream
  has one expected head, and all additional heads are guard-only operands. Check
  all heads in the same commit snapshot, then each proposed sequence/predecessor
  against the advancing local tail. The input may interleave streams. Publish
  all records, heads and receipt together, or none. Preserve original zero-based
  index and total append count; never infer pairing from coincident positions.
- A duplicate committed batch ID is `Conflict`, even if the request is
  identical. Definitive validation, integrity and resource refusals precede
  publication; preparation failures are not evidence of a partial batch. After
  a commit attempt whose outcome cannot be established, report `Indeterminate`
  (or an explicitly classified operational failure), not `Conflict` or a
  definite no-write promise. `lookup_commit` distinguishes verified found,
  confirmed absent, unavailable, and corruption/limit refusal; missing data
  from an unavailable backend is not absence. The owner checks found evidence
  against its retained request. A BatchId or ordered refs alone cannot prove
  proposed payload/guard equality: compare original expected heads and resolve
  original refs to compare exact envelopes, or verify a qualified original
  proposal fingerprint. R3 fails closed if equivalent evidence is unavailable.
- Exact read reports `Found`, verified `NotFound`, `Unavailable` or `Corrupt`,
  with argument/resource/compatibility refusal kept distinct from corruption.
  Return an owning record and original membership only on `Found`. Recognizing
  an opaque semantic profile is not required for `Found` when its integrity
  can be checked; an unknown digest algorithm cannot yield a verified record.
- Ordered range reads use one inclusive start and a pinned upper frontier for
  a stream (no cross-stream order). A separately pinned profile-wide local
  publication cut, if used, is just storage visibility. Tokens/refs must bind
  the actual snapshot/store incarnation and relevant scope/stream; no cursor
  can confer authority. Limits cover visited/decoded bytes/rows, result bytes,
  live staging, appends, expected heads (including guards), batch/receipt totals
  and retained storage. A trusted valid prefix can return a bounded partial
  page with exact continuation; exhaustion without a verified prefix must not
  imply end-of-range or emit unverified rows. Prepare success results before
  commit where possible; distinguish allocation exceptions from logical CAS.
- `head`, `capture_frontier` and `resolve_frontier` also report typed failures.
  An empty head is successful only when absence is verified. Refuse exhausted
  work, corrupt profile/history, incompatible profile and unavailable backend
  distinctly; only successful capture/resolution returns a pin. Keep request
  work (visited/decoded values/bytes) independent from owning output budgets.
  In a persistent implementation count all work necessary to verify the result,
  even for an empty outcome or a head with only one returned object.

Example using the proposed R1 header. The caller has read the three heads and
has authority to submit this request; `authority` is a guard-only operand.

```cpp
#include <agent_memory/storage/DurableRecordStore.hpp>
#include <utility>

agent_memory::RecordMutationStatus stage_attempt(
    agent_memory::IDurableRecordStore& store, const agent_memory::RecordBatchId& id,
    const agent_memory::RecordStreamHead& workflow,
    const agent_memory::RecordStreamHead& attempts,
    const agent_memory::RecordStreamHead& authority,
    const agent_memory::RecordPayloadProfile& workflow_profile,
    const agent_memory::RecordPayloadProfile& attempt_profile,
    agent_memory::ByteBuffer transition, agent_memory::ByteBuffer attempt) {
    using namespace agent_memory;
    const auto record = [](const RecordStreamHead& head,
                           const RecordPayloadProfile& profile, ByteBuffer bytes) {
        auto digest = digest_record_payload(profile, {bytes.data(), bytes.size()});
        return RecordEnvelope{{head.stream, head.next_sequence}, std::move(digest),
            std::move(bytes), head.last_digest};
    };
    return store.append_batch({id, {workflow, attempts, authority},
        {record(workflow, workflow_profile, std::move(transition)),
         record(attempts, attempt_profile, std::move(attempt))}});
}
```

A stale authority head produces `Conflict` and neither record becomes visible.
To inspect history, capture one frontier, require a successful result and pass
its pin to `read_range(stream, 1, pin, limits)`. Reuse that pin and returned `next_sequence` on the next
page. On lost acknowledgement inspect the verified commit receipt and exact
members after recovery. None of these operations dispatches or authorizes
a provider attempt.

## D1 compatibility matrix and acceptance

Review sources at the pinned ADELIA main: [protocol.hpp](https://github.com/LimiNode/adelia-cpp/blob/30a27a22e4163e505ee7b6cae04667b7dd6d3186/src/adelia/durable/protocol.hpp),
[file_store.hpp](https://github.com/LimiNode/adelia-cpp/blob/30a27a22e4163e505ee7b6cae04667b7dd6d3186/src/adelia/durable/file_store.hpp),
[DURABLE_EXECUTION](https://github.com/LimiNode/adelia-cpp/blob/30a27a22e4163e505ee7b6cae04667b7dd6d3186/docs/DURABLE_EXECUTION.md),
[protocol tests](https://github.com/LimiNode/adelia-cpp/blob/30a27a22e4163e505ee7b6cae04667b7dd6d3186/tests/unit/d1_durable_protocol_tests.cpp),
[file tests](https://github.com/LimiNode/adelia-cpp/blob/30a27a22e4163e505ee7b6cae04667b7dd6d3186/tests/unit/d1_file_store_tests.cpp)
and [publication exception tests](https://github.com/LimiNode/adelia-cpp/blob/30a27a22e4163e505ee7b6cae04667b7dd6d3186/tests/unit/d1_publication_exception_tests.cpp).
The two integration modes are proposals in the pinned Draft's
[foundation plan](https://github.com/LimiNode/adelia-cpp/blob/1f460fd5f4fde577969f48620017d70b7aaecef6/docs/plans/active/durable-execution-foundation.md)
and [integration reference](https://github.com/LimiNode/adelia-cpp/blob/1f460fd5f4fde577969f48620017d70b7aaecef6/docs/AGENT_MEMORY_CPP_INTEGRATION_REFERENCE.md).
No ADELIA tests were run in R0.

| ADELIA surface | Neutral mapping and required evidence |
| --- | --- |
| `DurableRecordEnvelope` | Lossless binary owner payload, profile+algorithm revisions, exact stream and sequence, optional fully qualified predecessor. D1 string/hex conventions stay at adapter boundary; no wire or golden changes. Structural validation of opaque records does not certify owner payload semantics. |
| `DurableStreamHead` / `ExpectedStreamHead` | Exact `(next, last qualified digest)`; all untouched guard-only streams checked. Verified head must not be manufactured from missing/unreadable data. |
| `DurableBatch` / `DurableBatchMembership` | One snapshot checks all preconditions. Preserve original list index/count even when nonadjacent streams interleave and after recover/reopen; a refused batch has no membership. Same ID plus same or changed proposal must conflict. |
| `StorageReadStatus` / `PayloadInterpretationStatus` | Preserve `Found/Empty/Unavailable/Corrupt`; don't collapse invalid requests or resource refusal into corruption. `Supported/Unsupported/Incompatible` are owner/adapter verdicts. Preserve exact bytes for an unknown semantic profile with supported digest. |
| `MutationStatus` / D1-2 acknowledgment | `Committed`/`Conflict` are definitive protocol statuses; map operational/validation failures separately. A LocalFile publication exception leaves the store unavailable pending recovery; lost acknowledgement can mean committed. Neutral commit lookup and pinned range are additions, not methods already exported by LocalFileDurableStore. |
| Verification/recovery | D1 in-memory reads validate through the requested prefix; heads check the complete stream. R1 sealed, immutable records can maintain that invariant by construction. A persisted backend must qualify integrity under its declared failure model and prove the same observable refusal where D1 requires it; neighbor-only reads are not whole-prefix parity. Don't copy LocalFile framing, incomplete-tail policy, or recovery statuses into the MDBX API. |

### Supported subset, not blanket input compatibility

| Input dimension | Pinned D1 / first neutral profile |
| --- | --- |
| Owner stream and batch IDs | The D1 `StrongId` wraps opaque strings; it does not impose R1's 1–256-byte cap. R1 preserves NUL/high bytes and exact equality in that bound. The adapter binds an exact scope and store history, verifies injectivity and refuses out-of-profile identifiers explicitly. Never truncate, weaken equality or use AMXR text keys to normalize opaque local IDs. |
| Canonical profile and digest | Preserve opaque profile name bytes and nonzero revision as supplied within the R1 name cap; validate exact equality of both D1 canonical profile fields. Only qualified SHA-256 revision 1 is supported. Preserve unrecognized owner payload schema bytes when integrity is verifiable. |
| Heads/appends and limits | Both require unique expected heads and nonempty records with guard-only CAS preserved. R1 defaults are 256 guards, 256 appends, 2 MiB per payload, 16 MiB logical batch, 1024 streams, 16,384 retained records and commits, and 128 MiB retained logical bytes. D1 LocalFile has separate default 64 MiB serialized frame / 256 MiB log budgets—not equivalent to R1 logical accounting. Fit must be checked before translating. |
| Sequence | D1 can accept a final record at unsigned `MAX` and then report inability to advance the head. R1 has positions 1 through `MAX-1` and reserves `MAX` as a non-appendable next head. Explicitly refuse a D1 request adding the final position, rather than wrapping/saturating, relabeling as a conflict, or hiding the difference. |
| Outcomes | Duplicate ID and stale expected heads are `Conflict` for otherwise admissible requests; profile, sequence, budget, undetermined commit and storage failures are separate. No adapter converts an unverified absence to D1 `Empty`. |

R1: deterministic workflow/attempt/authority fixture; stale expected head
of any participant; malformed framing/digest versus an unknown semantic
schema; invalid predecessor; duplicate IDs with matching/changed contents;
refusal after partial preparation; competing writers; verified bounded reads
at pinned frontiers; exact members; no dispatch side effect. R2: same oracle
plus child termination before commit and after commit-before-ack, fresh-process
lookup/reopen, unchanged state on rejected profile/layout, map/work limits,
and no partial batch. Report process termination separately from OS crash or
power loss. R3: verify conversion against both ADELIA test sets (mode A and
mode B additionally require their specific outbox/reconciliation semantics).

## R2 physical feasibility and R4 boundary

The following is the original R0 sizing rationale; the implemented journal
and its current byte grammar are specified in the R2 profile linked above.

Reuse the existing optional `MdbxStorageContext` and bounded table operations
in one backend-owned write transaction: propose a tagged profile/head
family (one DBI), ordered immutable rows indexed by `(stream, sequence)` (one
DBI), and batch receipts by non-reused scoped ID (one DBI). This is a **three-
DBI candidate**, not final names, wire grammar, a reservation or an approved
profile. R2 must compare typed/composite or explicit bytewise framing, ordered
seeks, exact counted membership, complete profile probes before creation,
limits on transaction bytes/rows and read/live work, map-full/refusal, profile
isolation, digest/framing coverage, snapshot/frontier ownership and crash
semantics. No DBI from canonical Conversation is shared or changed. Attached
contexts are retained but not reconfigured or closed by the adapter. Keep
tokens transaction-free between calls; no MDBX handle crosses the core API.

At the pinned [DBI manifest](dbi-manifest.yaml), default `max_dbs=96` and
`minimum_free_slots=16`. A standalone +3 qualification candidate leaves 93
free named slots before companions. The published expanded reference peaks
at 76 including its reserves: adding R2 and a separate 3-DBI Conversation
instance gives an illustrative 82/96, leaving 14 and therefore **not** admitted
under that policy. Recompute from the actual host's admitted compositions,
occupied slots and simultaneous reserves; reject oversubscription. This PR
changes neither the manifest nor defaults. Measured reuse and an approved
profile/DBI delta are prerequisites for any production physical implementation.

R4 proposes a separate binary artifact capability: verified blob publication,
catalog/binding identity, a durable retention hold established before admitting
an intent that requires the artifact, explicit owner-mediated release,
orphan discovery and conservative collection eligibility. Catalog visibility is
not proof that the blob is recoverable; verify exact bytes and expose distinct
missing/corrupt/unavailable results. Serialize hold acquisition and deletion
eligibility in one authoritative retention protocol so GC cannot race an intent
whose inputs were verified but not retained. If file and metadata commits cross
backends, record recoverable stages, fail closed, and reconcile orphan/incomplete
state. The hold survives process restart; a leftover hold with unresolved
intent/commit outcome is not collectible. Investigate isolated fixtures for
crash before catalog commit, unpublished references, missing/corrupt blobs,
orphan discovery and explicit release followed by eligible GC. Disk, device and
power-loss guarantees are separate. No inferred compensation right and no
cross-backend ACID guarantee.
