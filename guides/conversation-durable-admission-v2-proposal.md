# P4-4 typed admission, witness2 and read-only API delta

- Status: **EXACT CONTRACT OWNER-APPROVED; PUBLIC DURABLE API NOT QUALIFIED**.
- Date: 2026-11-26. Owner: conversation storage/ingestion.
- Base: `main@8a092d515f99ed34e50ffbc7642cd2fb80e4ef8d`, tree
  `ffe987701da42600079c36d54b69537d75532c6c`.
- Owner-approved direction: fresh opt-in witness2 profile, no dual-reader or
  migration; typed source state events and a common read-only interface.
  This later choice supersedes the earlier request for active v1/v2 reading.
- Approval receipt: the owner accepted this exact delta at
  `aa0bae40287999e24e179544116bb8712add9478` and authorized separate P4-4
  implementation on fresh experimental environments. This documentation changes
  no executable API or persisted bytes. Existing-data activation, migration,
  release and automatic merge of new implementation Drafts remain unauthorized.

Internal functional qualification evidence is tracked in #715 and its
dependent qualification-harness correction #717. The public factory candidate
in section 7 is separately under review. Internal acceptance does not
authorize public activation, release or production deployment.

Owners remain [source import](conversation-source-import.md),
[reference semantics](conversation-reference-store.md),
[physical grammar](conversation-durable-physical-contract.md),
[identity](identity-policy.md) and [DBI inventory](dbi-manifest.yaml). This is a
bounded delta, not another event model, storage engine or replacement specification.

## 1. Typed source DTO delta

Append existing domain types directly; introduce no duplicate source structs:

```cpp
using ConversationSourcePayload = std::variant<
    ConversationSourceMessage, ConversationSourceToolCall, ConversationSourceToolResult,
    ConversationEdited, ConversationTombstoned, ConversationRestored>;
```

The reused fields are exactly `Edited{EntryRef affected, ConversationContent
replacement}`, `Tombstoned{EntryRef affected}` and `Restored{EntryRef affected,
EntryRef retained_state}` under their existing `Conversation*` type names.
`ConversationSourceObservation` retains the common conversation/scope, source
binding/evidence, producer, actor/observer/role and times unchanged. Normalize
each new alternative into the same existing nested `ConversationPayload` type.
AMCE type IDs/schemas and AMXR bytes do not change. Update preflight, explicit
exception-safe copying, fieldwise witness equality and normalization together;
handle valueless/unsupported variants explicitly. Variant indices are not wire tags.

Every state event is a new source occurrence with revision 1, its own occurrence
key, witness and original receipt. Representation `correct()` still revises one
existing occurrence under CAS and cannot change its family/affected/retained
targets, original mapping or original replay receipt.
Retained evidence must support the observed change; differences between snapshots
do not authorize inventing an unobserved Edit/Tombstone/Restore occurrence.

For first admission, both targets must be valid exact retained refs in the same
full conversation and admitted scope. Resolve chain membership from exact
history, never external message IDs or latest revisions. Restore's retained
state must carry content in that same chain: a prior Restore is allowed and
selects its frozen exact `content_ref`; a tombstone/tool record is not content.
The witness retains the declared `retained_state`, not this derived content ref.

Missing/out-of-order exact state, wrong family/chain or cross-conversation target
returns `InvalidRequest`, with no mapping, ID, generation or counter change.
There is no unresolved state placeholder or automatic retry queue. The host may
retry after dependencies are admitted. Request/access mismatch remains `Denied`;
missing/hidden enclosing conversation remains `NotFound`. Refusals expose no
target ref/count. A bounded target/ancestry lookup that cannot finish returns
`ResourceLimit`, not a shortened chain or false missing result. Charge every
visited/decoded value and retained scratch to the finite transaction/work bounds.

Sibling/non-head changes are admitted evidence yielding `Ambiguous`; an edit
after tombstone also yields `Ambiguous`, never implicit restoration. Creation
and Snapshot remain separate roots even if external IDs match. These are the
unchanged reference-oracle rules, not new last-writer-wins semantics.

## 2. Witness2 grammar and replay

Reuse the physical owner's big-endian `U8/U16/U32/U64`, `B`, `O`, `C`, `R`,
`source_binding`, `actor`, `content` and `call_target` productions and their field
validation/caps. `B` is U32 length plus bytes; `O(X)` is U8(0), or U8(1) plus X.
`C` includes namespace and numeric ConversationId; `R = C | U64(EntryId) |
U64(EventRevision)`, with valid nonzero IDs/revision. Content preserves attachment
order and absent versus empty text under the existing content validity rules.

```text
witness2 = U16(2) | C | B(scope bytes) | source_binding | B(producer)
           | O(actor) | O(observer) | O(llm_role)
           | O(i64(source_unix_us)) | O(i64(observed_unix_us)) | source_payload
source_payload = U8(1) | U8(Created=1 | Snapshot=2) | content
              OR U8(2) | B(call_id) | B(tool_name) | B(original_request)
                         | O(B(effective_request))
              OR U8(3) | call_target | B(call_id) | U8(origin)
                         | U8(reported_outcome) | O(B(result artifact))
                         | O(U8(is_error)) | O(i64(exit_code))
              OR U8(4) | R(affected) | content(replacement)
              OR U8(5) | R(affected)
              OR U8(6) | R(affected) | R(retained_state)
```

Tags 1/2/3 and their bodies, all common fields, role/origin/outcome tags and signed
time/exit-code encoding retain their physical-owner definitions. Every observation
in this profile, including old event families, uses header `U16(2)`. No v1 witness
is admitted in a v2 row. Unknown witness versions/tags return `UnsupportedSchema`;
malformed lengths/presence/trailing data are corruption, resource refusal is
separate. Preflight bounds both exact targets and Edit content before owning copies.
Keep `ByteBuffer` output/owned witnesses and borrowed `ByteView` input; no binary
string conversion or new mandatory dependency.

Replay uses decoded, validated source-shaped **fieldwise equality**, extending
`same_witness()` to the three new alternatives. Compare exact targets and every
common source/attribution/classification field, not only normalized AMCE or
serialized witness bytes. Authorized structural/input checks precede lookup;
lookup precedes new-entry quotas and state-dependent target resolution. Identical
replay returns original@1/original generation even after corrections; a changed
target/revision/content/recipe/evidence under the same key is Conflict. Neither
outcome allocates a new Entry or changes counters. There is no cross-profile
runtime replay: historical v1 versus new v2 DTO equivalence is a fixture check,
not a dual-reader or automatic database conversion.

## 3. Fresh storage profile, not migration

Exact proposed marker: `conversation_durable.v2.be.keys.sha256.values.witness2`.
The initial `v2` versions the storage profile, not AMCE, keys or outer values.
Keep the existing three DBI names (including their `_v1` physical-layout suffix),
key tags/bytes, logical source-key recipe, outer `value_schema=1`, row bodies and
descriptor schema 1. Only witness framing becomes 2. Do **not** globally change
`Reader::version()` to expect 2: it also reads independent unchanged grammars.

Use the new marker in the profile body **and** every value-digest preimage.
Consequently newly created v2 wrapper digests differ; AMCE/AMXR digests/bytes do
not. No old wrapper is rehashed or rewritten. Keep profile marker validation
before version-specific wrapper-digest interpretation, so a well-framed foreign
profile is `UnsupportedSchema`, not a misleading integrity failure.

| Backend / selected namespace | Required result |
| --- | --- |
| v2, all three DBIs absent, explicit initialization allowed | Create three DBIs + witness2 marker/profile atomically |
| v2, valid v2 profile | Read/write v2 only, existing descriptor/quota compatibility checks |
| v2, existing witness1 profile, even with initialization allowed | UnsupportedSchema; no marker/row/counter/DBI changes |
| historical v1 backend, existing v2 profile | Explicit unsupported-profile refusal before journal mutation |
| either, partial layout, missing/unknown marker or unsupported descriptor | Refuse; never stamp, repair, reset or delete existing tables |

Preserve the no-CREATE probe of all three DBIs before deciding initialization.
`allow_initialize` is not upgrade permission. Same-prefix mixed profiles are not
supported; use a fresh environment or explicitly fresh independent prefix and
host-coordinated allocation namespace, never rebind committed identities or run
competing authoritative copies. Refusal preserves logical journal/profile bytes;
ordinary MDBX lock-file/bookkeeping I/O is not claimed absent.

There is one active v2 encoder/decoder, no v1 fallback, mixed writer path, migration
tool or bulk re-encoding. Preserve historical v1 fixtures/golden bytes/receipts
and reproducibility via `main@8a092d51`; use that historical implementation outside
the active v2 path. New independent v2 goldens supplement, not replace, that
evidence. Future format changes require explicit marker/witness versions and a
separately reviewed compatibility or migration decision.

Activation precondition: the owner confirms no valuable v1 database requires
current-library access. This has **not** been established by a global user-data
inventory. Known valuable v1 data reopens the compatibility decision; nothing in
this proposal authorizes deletion, overwriting or migration of that data.

## 4. Read-only interface delta

Keep shared DTOs in the existing self-contained `ConversationStore.hpp` to avoid
an unnecessary header/type move. Proposed declarations (same read signatures):

```cpp
class IConversationHistory {
public:
    virtual ~IConversationHistory();
    [[nodiscard]] virtual ConversationReadResult read_exact(
        const ConversationStoreAccess&, const EntryRef&, const ConversationReadLimits& = {}) const = 0;
    [[nodiscard]] virtual ConversationReadResult read_history(
        const ConversationStoreAccess&, const ConversationRef&, const ConversationReadLimits& = {},
        const std::optional<ConversationContinuation>& = std::nullopt) const = 0;
    [[nodiscard]] virtual ConversationReadResult read_current(
        const ConversationStoreAccess&, const ConversationRef&, const ConversationReadLimits& = {},
        const std::optional<ConversationContinuation>& = std::nullopt) const = 0;
protected:
    [[nodiscard]] static ConversationContinuation make_continuation(
        std::shared_ptr<const ConversationContinuation::BackendState> state);
    [[nodiscard]] static const ConversationContinuation::BackendState* continuation_state(
        const ConversationContinuation& continuation) noexcept;
};
class IConversationStore : public IConversationHistory {
public:
    ~IConversationStore() override;
    [[nodiscard]] virtual ConversationWriteResult create_conversation(
        const ConversationStoreAccess&, const ConversationRef&) = 0;
    [[nodiscard]] virtual ConversationWriteResult append(
        const ConversationStoreAccess&, const ConversationEnvelope&) = 0;
    [[nodiscard]] virtual ConversationWriteResult correct(
        const ConversationStoreAccess&, const ConversationEnvelope&,
        EventRevision expected_revision, const std::string& reason_code) = 0;
};
```

`IConversationImportSink::history()` becomes `[[nodiscard]] virtual const
IConversationHistory& history() const noexcept = 0;`; its concrete reference
implementation returns the same reader type with `override`. Move continuation
friendship/mint-inspect ownership to `IConversationHistory`; helper/destructor
definitions stay in compiled storage code, and the private durable helper-only
`ContinuationAccess` derives from the reader, not a fake mutable store. No token
format, access rule, budget, lifetime or owning-result semantics change.

The sink owns the reader for its lifetime and returns a borrowed const ref;
reads/continuations validate scope, policy binding and continuation consistency
on each call, own results and retain no MDBX txn/view. `ConversationStoreAccess`
is trusted host input, not an authentication token or ACL engine; the host
obtains current permissions before calling the library.
No cast/mutable escape or artificial `append()` implementation is introduced.
Durable exposure remains subject to review of the public implementation
candidate in section 7. The private functional candidate already implements
all three reads. Serving qualification is a separate gate; no fake
empty/Complete/NotFound/Unsupported read result or latency promise.

Continuations are owning, instance-bound values. They contain no MDBX
transaction, connection or borrowed view, so destroying one after its
originating store is closed is safe. Using that token with a new store instance
is rejected as invalid/foreign; a continuation never grants access and never
bypasses a fresh access or policy-binding check.

This intentionally changes pre-release source/ABI surface: explicit bindings of
`sink.history()` to `const IConversationStore&`, exhaustive variant visitors and
layout/vtable/pointer-to-member assumptions require updates/rebuild. Existing
store subclasses keep their read/write overrides; ordinary `auto`/read callers
retain their operations. Update forward declarations, friendship, sink signatures,
umbrellas/header probes and installed/relocated consumers; promise no stable ABI
or deprecated parallel API solely for this intermediate contract.

## 5. Host-facing boundary: REUSE / EXTEND / NEW

The host-facing proposal reuses the existing domain and read/write seams. It
does not add a second conversation model or expose the MDBX implementation.

| Concern | Decision | Contract boundary |
| --- | --- | --- |
| Create/open a profile | EXTEND | [Section 7](#7-proposed-c17-public-factories) implements two candidate factories over the existing shared context in the optional adapter. |
| Admission/import | REUSE | `IConversationImportSink::create_conversation()` and `import_observation()` remain the atomic observation boundary; one call is one transaction. |
| Exact/history/current reads | REUSE | `IConversationHistory::read_exact()`, `read_history()` and `read_current()` return owning bounded results and validate scope, binding and continuation consistency on every call. |
| Correction | REUSE | `IConversationStore::correct()` and the sink correction seam retain CAS, exact targets and representation-correction semantics. |
| Read-only access | REUSE | `IConversationImportSink::history()` returns a borrowed `const IConversationHistory&`; no mutable cast or artificial `append()` implementation. |
| Ownership/shutdown | EXTEND later | The host owns the sink; the sink retains the shared context. Calls and uses of borrowed history must finish before sink destruction. Owning results and continuations may outlive the sink; they hold no transaction, connection or borrowed MDBX view. |
| Configuration/quotas | REUSE + EXTEND later | Existing bounded options and refusal statuses remain authoritative; public construction must expose the selected limits without silently widening them. |
| Concurrency | REUSE | The concrete implementation documents its serialization/reader guarantees; callers do not assume a continuation is a lock or an authorization token. |
| Error model | REUSE | Existing `ConversationWriteStatus`, `ConversationReadStatus` and bounded refusal semantics are preserved; no exception-only public protocol is introduced. |

The host-facing factory is a separate implementation decision with
installed-consumer, ownership, concurrency and shutdown tests. No private
MDBX header becomes public merely because the internal qualification
executable passes.

## 6. Usage and acceptance gate

Given fully host-prepared observations with distinct source occurrence keys,
retained evidence and matching access/conversation, a host function returning
`ConversationWriteResult` can use this sequence:

```cpp
edit.payload = ConversationEdited{original_ref, replacement};
const auto edited = sink.import_observation(access, edit);
if(edited.status != ConversationWriteStatus::Applied &&
    edited.status != ConversationWriteStatus::NoChange) return edited;
deletion.payload = ConversationTombstoned{edited.ref.value()};
const auto deleted = sink.import_observation(access, deletion);
if(deleted.status != ConversationWriteStatus::Applied &&
    deleted.status != ConversationWriteStatus::NoChange) return deleted;
restore.payload = ConversationRestored{deleted.ref.value(), original_ref};
return sink.import_observation(access, restore);
```

The reading caller needs no write interface:

```cpp
const IConversationHistory& history = sink.history();
const auto page = history.read_current(access, original_ref.conversation);
```

`original_ref` is the exact retained content revision, not a latest lookup. Each
call is one transaction, not an atomic batch; callers handle every refusal and
retain the committed prefix/retry position. The snippet is proposed API usage,
**not compiled or executed evidence**.

| Required acceptance after exact approval | Expected observation |
| --- | --- |
| Independent witness2 goldens, all six source alternatives | Lossless fields/targets, canonical bytes, absent/empty/binary distinctions; invalid tags/lengths/budgets refuse |
| Historical v1 fixtures vs v2 common-family fixtures | Preserve v1 evidence; semantically equal DTO inputs without active v1 runtime decoding |
| Cross-profile open, with/without initialization | Old/new readers reject opposite marker; logical rows/marker/counters unchanged, no DBI creation/deletion |
| Replay/conflict at quota, after correction and fresh-process reopen | Original@1/generation preserved; changed exact target/recipe/evidence conflicts; fieldwise equality |
| Created/Snapshot, siblings, tombstone, edit-after-tombstone, Restore and Restore-to-Restore | Every admitted prefix/frontier equals unchanged oracle, including content corrected after earlier Restore |
| Missing/out-of-order/foreign/denied targets and exhausted ancestry work | Explicit refusal, no fabricated events/latest substitution or counter/ID gap |
| Allocation/precommit rollback, unacknowledged commit, concurrent admission | Atomic mapping/witness/history/allocator/generation, mapping_count == entry_count; retry/uncertain outcome retained |
| Corrections between pinned pages, wrong-view/foreign/reopened tokens, policy changes | Frozen frontier/exact content and current authorization; no MDBX handles across calls |
| GNU/MSVC/Linux, MDBX-off, header probes, installed/relocated C++17 read-only consumers | Intended source changes verified; no optional dependency leaks or synthetic append |

This matrix describes the original coordinated admission and bounded Current
contract; results are tracked in the separate internal qualification. The
[Current screen](experiments/2026-11-24-conversation-durable-current-plan.md)
and P4-5 are still independent of the public interface; this Draft changes
neither their gates nor the physical profile. No migration, release or new
DBI is authorized by this Draft.

## 7. Proposed C++17 public factories

The accepted public API direction from #718 is implemented in this separate
Draft as an optional C++17 adapter, not a released capability. It reuses the
private #715 candidate's canonical fold, source admission and persistence.
The host obtains its environment separately through
the existing `MdbxStorageContext::open(path, relative_to_exe, max_dbs)` or
`MdbxStorageContext::attach(shared_ptr<Connection>)`. Either context can be
used to create or open a profile. No path, mode enum, initialization flag, or
second storage context is part of the factory options.

See [the public declarations](../src/agent_memory/infrastructure/mdbx/MdbxConversationImportSink.hpp)
and [the compiled C++17 example](../examples/conversation_durable.cpp).
With MDBX enabled, the example takes `create <environment-file>` for explicit
profile creation and `verify <environment-file>` for compatible reopen and
original-source reconciliation in a separate process. The optional header
declares no factory or dependency types when MDBX is disabled.

**Create** requires all three selected DBIs to be absent in an otherwise valid,
writable environment. The no-CREATE probe and creation of all three DBIs plus
the witness2 marker/profile are in the same writer transaction; a duplicate
or partial namespace is refused. Concurrent creates of the same prefix can
produce at most one successful creation. #715's internal `allow_initialize=true`
also opens compatible existing profiles; that behavior alone cannot implement
strict create. Do not substitute a preflight in a separate transaction.

**Open** requires an existing complete, compatible witness2 profile. It never
initializes, stamps, migrates, rehashes, or deletes anything. It refuses missing
or partial layouts, witness1, descriptor/quota/namespace mismatches, and
unsupported environment configurations without changing profile data or DBIs.
A read-only verification transaction during open is not a read-only sink; the
result still supports the normal importer operations on the writable context.
As in section 3, logical non-mutation does not rule out MDBX bookkeeping I/O.

### Options mapped to the internal candidate

Do not reuse the in-memory `ConversationStoreOptions` or its nested copy in
`ConversationImportOptions`. The private types are mapping targets, not
public headers. Defaults here match #715; `required` means explicit input, not
an implicit zero or unlimited default.

| Proposed input | #715 owner and nature | Default; open rule |
| --- | --- | --- |
| Shared `context` argument | `DurableOptions::context`; host environment handle, runtime | Required, non-null, already configured; retained by the sink |
| `allocation_namespace` | `DurableOptions::allocation_namespace` and `Profile` field; persisted logical identity | Required; exact match against the selected profile |
| `table_prefix` | `DurableOptions::table_prefix`; physical DBI selector, not a persisted descriptor field or logical identity | `agent_memory`; exact ASCII `[a-z][a-z0-9_]*`, 1–64 bytes, no sanitization or fallback search |
| `descriptor.codec` | `StorageDescriptor::codec`; persisted immutable codec field/frame/object policy | Existing `ConversationCodecLimits{}`; all fields must match |
| `descriptor.max_observation_bytes`, `descriptor.max_transaction_bytes` | `StorageDescriptor` source preflight and changed-key/value byte bounds; persisted | 2 MiB / 32 MiB respectively (caps 32 MiB / 256 MiB); exact descriptor match |
| `descriptor.bucket_rows`, `descriptor.bucket_bytes` | `StorageDescriptor` collision-bucket bounds; persisted | 16 rows / 8 MiB (caps 256 / 32 MiB); exact descriptor match |
| `quotas.conversations`, `quotas.entries`, `quotas.revisions_per_entry`, `quotas.canonical_bytes`, `quotas.mapping_rows`, `quotas.mapping_bytes` | `DurableOptions::quotas` (`Quotas`); persisted admission policy | All six required; exact match under quota-policy v1, no override on open. Zero forbids new consumption; `UINT64_MAX` is reserved |
| `map_upper_bytes`, `map_growth_bytes` | `DurableOptions::map_policy` (`MapPolicy`); expected environment geometry, not conversation profile bytes | Both required; upper > 0, growth ≤ upper, and actual upper/growth must match on create and open. Neither factory applies or resizes geometry |
| `other_profile_peak_dbis` | `DurableOptions::other_profile_peak_dbis`; host-declared runtime environment capacity budget | `0` for an otherwise empty environment with no companion reserves. Count all companion/host occupancy and simultaneous reserves. Declared peak + 3 + 16 must fit environment capacity; conservatively counted main-table rows plus missing profile DBIs must not exceed declared peak + 3 |
| `max_live_bytes` | `DurableOptions::max_live_bytes`; local charged live-buffer budget, not RSS | 128 MiB (cap 512 MiB); local override does not change profile compatibility |
| `max_read_raw_bytes`, `max_read_rows` | Same `DurableOptions` fields; local physical read/lookup work | 32 MiB / 262144 rows (caps 256 MiB / 262144); local override does not change profile compatibility |
| `max_current_cache_bytes` | Same `DurableOptions` field; runtime instance-local completed Current fold | `0` disables; cap 64 MiB. Retained cache and per-call scratch/output must also fit `max_live_bytes`; capacity miss uses the bounded canonical path |
| `ConversationReadLimits` on history calls | Existing per-call logical output/decode/visit limits; runtime, not factory options | 64 items, 1 MiB output, 4096 visits, 32 MiB decoded by default; caps 65536 items, 262144 visits, 256 MiB per byte budget; applied in addition to local backend limits |

The host configures the environment, including map geometry and DBI capacity,
before calling a factory. The simple `MdbxStorageContext::open` overload
defaults `relative_to_exe` to `false` and `max_dbs` to 96 but has no explicit
map geometry arguments. If its environment does not match the selected
geometry, use a configured host connection via the existing `attach` path;
neither factory alters geometry, flags or host lifecycle. A lower local work
limit may refuse a call without invalidating persisted history; zero is never
unlimited. The fixed, bounded #715 schema bootstrap is separate from those
operation budgets. Current returns no unverified state on `BudgetExhausted`
and does not substitute History.

The sink retains the context without explicitly shutting it down. Releasing
the sink releases its reference; it does not shut down a host-owned attached
connection. The host must not disconnect an attached environment while sinks
or other adapters use it. Transactions remain call- and thread-bound. Public
Doxygen in the implementation PR must distinguish the borrowed history from
owning values, and say that the host authorizes each operation while the
library validates supplied scope, binding and token consistency. A token can
be destroyed after sink shutdown and cannot be resumed on a reopened sink.

Expected operation refusals keep the existing read/write statuses.
Construction throws `std::invalid_argument` for invalid configuration
values. `ConversationDurableProfileError::code()` classifies absent or
already-existing tables, well-framed incompatible layout, corrupt profile
metadata, and bounded bootstrap refusal. Native MDBX errors and allocation
failures propagate; do not infer a storage decision from diagnostic text. A
thrown operation or a lost acknowledgement is not proof of rollback.
The reserve/composition check is an `Incompatible` environment refusal, not
an admission quota result. If MDBX itself cannot obtain a DBI handle or
start a read transaction (for example, `MDBX_DBS_FULL` or
`MDBX_READERS_FULL`), its operational exception is not reclassified as
`Missing`, `Incompatible` or a read status. A recognized, supported profile
marker with a bad checksum is `Corrupt`.
For uncertain profile creation, explicitly verify an existing profile with
`open`; do not turn `create` into an implicit open. Retain the original
source occurrence key and payload and reconcile/replay through the normal
importer. For representation Correction, read the exact revision and
history before deciding whether to retry the CAS. No public raw append,
`read_history_at`/`read_current_at`, private MDBX headers, new persisted
format or 100 ms SLA is offered.

Separate operations may use the same sink from distinct threads; each
operation owns its transaction, and the optional Current cache serializes
its instance-local state. The host synchronizes environment shutdown and
sink destruction with all operations and releases borrowed history before
destroying its sink. Owning results and continuations retain no MDBX handle.

### Public implementation acceptance

The Draft does not close any gate besides making the public candidate
available to qualify. Follow the [A/B/C/D boundary](conversation-durable-store-phase4-plan.md#2026-12-10-acceptance-boundary):
functional internal integration, optimized serving, public API qualification,
and deployment/release remain distinct. The following acceptance cases still
apply to this Draft and its compiled example:

| Case | Required observation |
| --- | --- |
| Strict create; duplicate and concurrent create | Three canonical DBIs and witness2 profile appear atomically. Duplicate, losing concurrent create, and partial-layout attempts do not change logical data or DBIs |
| Open compatible; absent/partial/witness1/mismatched profile; unsupported environment | Only the compatible profile opens. No implicit initialization, migration or mutation on refusal |
| Shared environment, owned and attached contexts | Profile create/open do not reconfigure the environment, affect companion profiles, or shut down the attached connection; verify independent adapter lifetime and shutdown ordering |
| Admission, replay, correction; Exact, History and Current | Existing reference semantics, bounded budgets, CAS and original replay receipt; default-disabled cache and no unchecked Current fallback |
| Fresh-process reopen; post-close owner lifetimes | Verify persisted reads and replay, `InvalidContinuation` across instances, and safe destruction of owning results/tokens after sink teardown |
| Concurrent reads/writes; operational errors | Document concurrency and exception guarantees; verify refused/rolled-back writes versus uncertain commit outcomes |
| C++17 packaging | Installed and relocated consumers; MDBX-off build and header isolation; no private backend, raw append or MDBX implementation headers exposed |

The Windows/Linux process control races two independently opened public
creators against a real held writer lock. Its lost-acknowledgement control
terminates the worker after the factory returns, before application
acknowledgement. A fresh process verifies the initial marker, opens the
compatible profile, and observes `AlreadyExists` from strict retry without
changing any rows. This controls process restart and lost host
acknowledgement, not a native commit error, device fault, or power loss.
