# Agent Runtime Integration Roadmap

This roadmap defines an optional integration lane for distributed cognitive
runtimes such as ADELIA. It extends `agent-memory-cpp` as durable memory,
retrieval, replay and reconciliation substrate without turning the library into
an agent framework.

## Purpose

The core library should be able to persist and retrieve records that answer:

- which runtime or node observed this;
- what that node could know at a given sequence/time;
- which evidence supported a decision;
- which alternatives were considered;
- which action was selected and what outcome followed;
- which procedure was learned from repeated traces;
- how partitions merged without destroying conflicting perspectives.

## Boundary

[Revisable knowledge](memory-lifecycle-governance-roadmap.md#r1) is required
for the first release. ADELIA selects the permitted frontier, supplies
authorizations, interpretation rules and decisions, and owns any action.
The library admits evidence, tracks corrections and serves authorized
current or historical results. An open task from an earlier conversation
can be recalled without turning a quote or a model suggestion into a user
request. The host must check action eligibility separately.

```text
external cognitive runtime
  live state, scheduling, focus, authority, actions, topology, transport

agent-memory-cpp
  durable events, observations, perspectives, decisions, outcomes,
  procedures, provenance, retrieval plans, replay metadata, reconciliation
  records
```

Non-goals for `agent-memory-cpp`:

- node scheduler or mailbox runtime;
- focus arbitration;
- authority enforcement;
- live self-model or live affect regulation;
- action executor or topology mutation executor;
- distributed transport or consensus protocol;
- LLM planner or tool-calling runtime.

Memory may store what those systems did and why. It must not execute actions or
grant permission to execute them.

## Memory, Behavior, and Model Adaptation Boundaries

Memory evolution, agent behavior evolution and model adaptation are independent
contours. A change in one contour does not silently promote, activate or rewrite
the others.

| Contour | Contents | Owner |
|---|---|---|
| Memory evolution | Admission, correction, supersession, compaction, derived projections, persisted procedure artifacts, evidence, lifecycle/status history and provenance | `agent-memory-cpp`; external governance policy is applied through the existing interfaces |
| Agent behavior evolution | Procedure selection, operative bindings, workflow definitions, tool selection, activation policy and execution policy | ADELIA / host runtime |
| Model adaptation | Training, fine-tuning, adapters and model-weight changes | External model/training pipeline; governance belongs to ADELIA / host |

The boundary invariants are:

- recording or correcting memory does not automatically change agent behavior
  or model parameters;
- a persisted procedure is a knowledge artifact. Retrieval, mining and
  persistence do not mean activation or execution;
- admission into durable memory is not admission to training. Training
  eligibility requires a separate external check of purpose, permissions,
  provenance and evaluation policy;
- provider or model output is not, by itself, a confirmed fact, independent
  corroborating evidence or an automatically permitted training example;
- replacing a model does not rewrite historical memory records or provenance.
  A change of embedding or extraction model requires compatibility checks and
  versioned affected derived projections under the existing publication and
  reindex contracts;
- promotion or rollback of a behavior or model revision is decided by the
  external owner. Memory may retain a proposal, evaluation and activation
  receipt, but it does not make that decision.

Procedure lifecycle, activation planning and execution are separate
transitions:

1. A persisted `ProcedurePayload` and its `ProcedureStateComponent` carry the
   lifecycle of a knowledge artifact, such as
   `ProcedureStatus::Candidate`, `ProcedureStatus::Validating` or
   `ProcedureStatus::Active`, together with its evidence and status history.
   A successful validation is evidence for a promotion decision, not a separate `Validated` status value. The memory layer/application profile
   stores the artifact, applies compare-and-swap and transition-history checks,
   and preserves the record; ADELIA, the host or an operator decides whether
   that evidence permits promotion to `ProcedureStatus::Active`.
2. A `ProcedureActivationCandidate` is a retrieval/context-planning artifact.
   It may refer to a persisted procedure and its requirements, but emitting it
   does not mutate the persisted procedure status or request execution.
3. A host/runtime may use a `ProcedureActivationCandidate` while constructing
   the existing `ActivationPlan` or another run-local selection artifact.
   The existing `ActivationPlan` remains a planning/retrieval-hint contract;
   it is not redefined to contain procedures or to select a persisted procedure.
   An explicit host/runtime decision may select a procedure for this run, but that
   selection does not execute the procedure or provide authority or a callable
   binding.
4. Runtime invocation/execution admission is a separate current-run check of
   callable binding, capability availability, authority, policy and resource
   budget. Only the host/runtime can perform that admission and attempt the
   effectful operation, subject to the existing [Procedure Activation](#procedure-activation)
   contract.

The resulting invariant is:

```text
persisted Active != selected for this run
selected for this run != authorized to execute
authorized to execute != successfully executed
```

Conceptual acceptance cases for a future adapter or evaluation fixture:

1. Correcting a fact creates the mutation-policy history required by the
   memory contract; the active procedure and model revision remain unchanged.
2. A stored Procedure may already have `Active` persisted status. Retrieval
   or planning may emit a `ProcedureActivationCandidate`; a host/runtime may
   make an explicit run-local selection without redefining the existing
   `ActivationPlan` contract, while runtime invocation still fails or
   remains unavailable when the current binding, capability, authority, policy or
   resource admission does not pass.
3. A memory record may be eligible for retrieval while being disallowed for
   training; an external export either excludes it or rejects the request under
   its governing policy.

These cases clarify ownership boundaries. They do not add a C++ type, enum,
storage field, training runtime or activation API.

## ADR Lane

The source audit used labels ADR-016..ADR-022. In
`memory-stacks-roadmap.md`, ADR-016..ADR-018 are already assigned, so the
runtime integration lane is cross-listed there as ADR-019..ADR-025.

| Runtime ADR | Memory-stacks ADR | Decision |
|---|---:|---|
| ARI-016 | ADR-019 | Agent runtime integration boundary |
| ARI-017 | ADR-020 | Perspective is orthogonal to `ScopeId` |
| ARI-018 | ADR-021 | Introspection is persisted as observation |
| ARI-019 | ADR-022 | Causal history is first-class |
| ARI-020 | ADR-023 | Bi-temporal agent knowledge is M2+/A-lane |
| ARI-021 | ADR-024 | Canonical evidence is monotonic |
| ARI-022 | ADR-025 | Replication is semantic, not page-level |

## Core Invariants

1. `ScopeId` is namespace/ownership, not perspective, character, authority,
   runtime instance, replica or partition.
2. `Character`, `Observer` and `Authority` are separate runtime object roles.
3. Introspection is an observation produced by a node, not privileged truth.
4. Runtime traces and retrieval traces link through origin-qualified trace/span
   references.
5. Causal relations are not inferred only from timestamps.
6. `Hypothesis` is not returned as `ValidatedClaim` without explicit policy.
7. Raw evidence is append-only except explicit erase policy.
8. Derived state must cite evidence/provenance.
9. Procedure activation does not execute the procedure.
10. Memory reconciliation preserves conflicts unless runtime policy resolves
    them.
11. A0-A2 do not add per-component DBIs.
12. Core contracts do not include ADELIA headers.
13. `KnowledgeUnitId` is a local storage key, not a replicated identity.
14. Runtime sequence values are ordered only within one runtime/replica origin.
15. A capability being discoverable, available, permitted, admitted by
    authority, attempted and completed are separate facts. A stored capability
    descriptor or prior receipt never grants current authority.

## Memory influence and action admission

The runtime-facing continuation of a memory result is deliberately separate
from the [core retrieval/context lane](context-building.md#influence-lanes-and-authority-boundaries).
The latter may end at host-approved provider egress or at a host-reported
effective-context artifact; it does not
establish that a model used an item as evidence. The optional runtime lane is:

```text
explicit evidence binding
  -> action intent
  -> live authority / policy admission
  -> execution attempt
  -> outcome
```

An evidence binding is an explicit host/runtime observation. It names the
bound memory occurrence, purpose, relevant revision/read frontier and runtime
trace or outcome reference. Retrieval rank, `ContextPack` inclusion, prompt
inclusion, a historical `AuthorityEvidenceRef` or a provider-neutral
`ContextFingerprint` does not create that binding and does not grant current
permission. The host must revalidate live authority and policy immediately
before an effectful admission; memory never dispatches an action from a
retrieval result.

The distinction is normative for ADELIA adapters and for application profiles
such as Ephi: historical authority evidence explains what was previously
observed or asserted, while current action authority is a live runtime fact.
Canonical/source-of-record authority, epistemic evidence status and current
action authority remain separate axes. In particular:

- retrieval visibility does not grant epistemic authority;
- epistemic authority does not grant action authority;
- historical authority evidence does not grant current permission.

A primary materialization role does not change these distinctions; evidence
ancestry follows [`source-trust-roadmap.md`](source-trust-roadmap.md).
A binding or outcome may be persisted as provenance for
later replay, but it does not retroactively promote the bound record to
validated truth.

## Durable Working Context And Crash-Recovery (W0, M2+)

Agent memory, a runtime's working context and a provider's effective context
are three different artifacts:

```text
durable memory history
    -> retrieval/context working state
    -> provider request/effective context
```

Durable history owns source records, revisions, provenance, retrieval traces
and accepted outcomes. Working context is a resumable runtime view over a
pinned memory frontier. Provider context is an external host artifact that may
add instructions, tools, dialogue, compression or substitutions. A
`ContextFingerprint` identifies the finished provider-neutral `Context`; it is
not proof of the payload actually delivered to a provider.

W0 is a contract for a future host/runtime adapter, not a new core
`checkpointer`, conversation journal, scheduler or `KnowledgeUnitKind`. A
working-context checkpoint or receipt is a conceptual record whose fields are
owned by the runtime integration layer and may be materialized in existing
runtime/session records. At minimum it binds:

- runtime/session/trace identity and phase of the operation;
- normalized `RetrievalPlan`, policy revision and source/read frontier;
- selected unit occurrences, envelope revisions and projection generations;
- context-pack digest, tokenizer/budget policy, omissions and coverage;
- summary/compression derivation and model/policy identity when used;
- idempotency key, attempt/step and the last durable transition;
- external invocation status and receipts when the host reports them.

The checkpoint is a resumable view, not a new canonical fact. Candidate lists,
tokenizer caches and other RAM-only intermediates need not be persisted unless
the declared replay mode requires them. Baseline retrieval uses the ordinary
usage-accounting contract; a hypothetical scenario overlay has no usage state
of its own.

The crash boundary is explicit:

| Boundary | Required recovery meaning |
|---|---|
| Before a working checkpoint commits | No durable working state is promised. |
| Checkpoint committed before provider call | Resume from that frontier/pack after revalidation. |
| Provider call may have been sent but no receipt exists | Outcome is `Unknown`; do not blindly repeat a non-idempotent effect. |
| Provider receipt or idempotency result is known | Reconcile by receipt/key, then append the observed outcome. |
| Host reports effective context | Store a host-owned artifact linked to the provider-neutral pack; do not infer it locally. |
| Memory admission after the response | Use the ordinary write/admission/provenance path. |

Resuming a checkpoint must revalidate the source frontier, selected revisions,
projection generations, access decision, policy/model revision, budget and
idempotency key. A stale or incomplete binding fails closed or returns an
explicit unavailable/needs-review result; it must not silently use the current
baseline as a substitute. The external model/provider call is outside the
memory transaction. A memory commit cannot claim that the call happened merely
because a request object was constructed.

The runtime may keep an append-only transition history for phases such as
`retrieved`, `packed`, `egress_allowed`, `request_sent`, `effective_context`
and `outcome_recorded`. These observations are distinct from Task or Decision
state transitions and do not grant action authority. Repeated recovery of one
phase uses the same idempotency key or an explicit unknown-outcome policy; it
must not create duplicate durable commitments.

W0 acceptance fixtures should cover a crash at every boundary above, stale
frontier/revision rejection, duplicate resume with the same idempotency key,
provider-call unknown status, missing effective-context report, omitted context
items, and an ordinary retrieval whose baseline usage accounting is preserved.
This lane is complementary to `CompactionHandoff`: compaction checkpoints
resume maintenance jobs, while W0 records an application working-context
boundary. Neither mechanism turns `agent-memory-cpp` into an execution
orchestrator.

## Neutral Runtime References

```cpp
enum class RuntimeObjectKind : std::uint16_t {
    Runtime = 1,
    Agent = 2,
    Node = 3,
    Character = 4,
    Authority = 5,
    Focus = 6,
    Task = 7,
    Goal = 8,
    Action = 9,
    Capability = 10,
    Coalition = 11,
    Partition = 12,
    Replica = 13,
    Event = 14
};

struct RuntimeObjectRef {
    std::string adapter_id;           // e.g. "adelia"
    std::string runtime_instance_id;  // concrete world/runtime instance
    std::optional<std::string> replica_id;
    RuntimeObjectKind kind = RuntimeObjectKind::Runtime;
    std::string opaque_id;
    std::optional<std::uint64_t> revision;
};

// Canonical origin for an append-only runtime sequence. It deliberately does
// not reuse RuntimeObjectRef: a sequence belongs to a runtime/replica pair,
// not to a replica object with its own opaque_id and optional revision.
struct RuntimeOriginKey {
    std::string adapter_id;
    std::string runtime_instance_id;
    std::string replica_id;
};
```

An ADELIA adapter maps runtime-native node identifiers to neutral refs:

```text
native node identifier -> RuntimeObjectRef{"adelia", runtime_id, replica_id, Node, "...", revision}
```

The mapping lives in the adapter, not in core headers.

Stable object identity is `(adapter_id, runtime_instance_id, replica_id, kind,
opaque_id)`. `revision` is an optional observed-version/freshness value and is
never part of equality, ordering, a persisted key, a filter encoding, or an
origin comparison. `replica_id` is required when `opaque_id` is only
replica-local. If an adapter omits `replica_id`, it must guarantee that
`opaque_id` is globally unique within the runtime instance for that kind.
For `RuntimeObjectKind::Replica`, `opaque_id` is the replica identifier and
`replica_id` is always absent. A containing runtime object carries that replica
identifier in its `replica_id` field. This gives every replica exactly one
stable tuple and byte encoding; adapters normalize or reject the redundant
legacy form where `replica_id == opaque_id` before equality, persistence or
import/export validation.

Adapters must reject an empty `adapter_id`, `runtime_instance_id` or
`opaque_id`. `RuntimeOriginKey` has non-empty fields and is normalized once for
equality, keys, import/export validation and filters. A conversion from a
`RuntimeObjectRef` runtime/replica pair validates `Runtime` and `Replica` kinds,
matching adapter/runtime ids, and requires
`runtime_instance.replica_id == replica.opaque_id`. The optional object revision
may be exposed to callers for stale observation detection, but changing it must
not make a different runtime object or sequence origin.

## Replicated Identity And Runtime Time

`KnowledgeUnitId` remains the compact local MDBX key. It is valid only inside
one physical database/environment. The common `GlobalKnowledgeUnitId`,
`KnowledgeUnitRef`, and `GlobalIdentityComponent` contract is owned by the
[knowledge-unit roadmap](knowledge-units-roadmap.md#common-durable-knowledge-unit-identity),
not by this optional runtime integration. ADELIA adapters reuse that common
occurrence identity for causal records, import/export, and reconciliation; they
do not define a competing runtime-specific identity type.

Runtime log positions are origin-scoped:

```cpp
struct RuntimeSequence {
    RuntimeOriginKey origin;
    std::uint64_t value = 0;
};

struct RuntimeSequenceRange {
    RuntimeOriginKey origin;
    std::optional<std::uint64_t> from;
    std::optional<std::uint64_t> until;
};

struct RuntimeTraceRef {
    RuntimeOriginKey origin;
    std::string trace_id;
    std::optional<std::string> span_id;
};
```

`RuntimeSequenceRange` is the inclusive interval `[from, until]`. An absent
`from` is unbounded below, an absent `until` is unbounded above, and both absent
means all sequence values for the validated origin. When both bounds are
present, `from <= until` is required. Sequence values may be compared
numerically only when their `RuntimeOriginKey` values match; cross-origin order
requires causal edges or a separate vector-clock/HLC contract.

`RuntimeTraceRef` is an exact stable-identity reference. `trace_id` and
`span_id` are not globally unique strings: their equality and index encoding
always include `origin`.

```cpp
struct KnowledgeVisibilityReceipt {
    KnowledgeUnitRef unit;
    RuntimeOriginKey origin;
    std::uint64_t visible_at_sequence = 0;
    std::int64_t recorded_at_ms = 0;
    std::optional<KnowledgeUnitRef> import_or_reconciliation_evidence;
};
```

`KnowledgeVisibilityReceipt` is the one append-only first-visible fact for the
logical identity `(GlobalKnowledgeUnitId, RuntimeOriginKey)`. Its
`visible_at_sequence`, `recorded_at_ms` and import/reconciliation evidence are
immutable payload, not additional identity. `KnownAtSequence(origin, cutoff)`
includes a unit only when that receipt has `visible_at_sequence <= cutoff`;
unknown origin-local visibility is excluded. A producer sequence is not
substituted for another replica's receipt.

The A1 `runtime_sequence_index` is also the required physical path for these
receipts. Its key carries an explicit discriminator:

```text
(scope_id, VisibilityReceipt, encoded_origin, visible_at_sequence,
 GlobalKnowledgeUnitId) -> KnowledgeVisibilityReceipt
```

Producer event rows use the same range substrate with the `ProducerEvent`
discriminator. The physical DBI is mixed: `VisibilityReceipt` rows are durable
authoritative replay evidence, while `ProducerEvent` rows are rebuildable
acceleration derived from canonical units/components. Its logical adapter
exports and imports every receipt by `(GlobalKnowledgeUnitId, RuntimeOriginKey)`,
preserving `visible_at_sequence`, `recorded_at_ms` and
import/reconciliation evidence. A byte- or semantic-equivalent reimport is
idempotent. A receipt for the same logical pair with a different first-visible
sequence or incompatible evidence is a fail-closed import conflict; any later
resolution is a separate immutable reconciliation record, never a replacement
receipt. During import the local `KnowledgeUnitRef` must rebind through
`GlobalKnowledgeUnitId` and fail closed on an incompatible identity scheme. It
must not substitute a producer sequence for a receipt. A profile without this
index must reject `KnownAtSequence` as an indexed query; it may expose a
separately named scan-only experiment, but must not silently claim bounded
replay.

When a profile selects `SequenceReplay`, the profile-neutral
`WorkspaceBackupManifest` backup/export carries every `KnowledgeVisibilityReceipt`
as authoritative logical state, keyed by
`(GlobalKnowledgeUnitId, RuntimeOriginKey)`. `ProducerEvent` rows are omitted
from that closure because they are rebuildable accelerators after local unit
rebinding. Restore/import validates the complete receipt set before publishing
the workspace; a missing or incompatible receipt is fail-closed and cannot be
reconstructed from a producer sequence. This A1 backup path does not require
the optional M2 `ArtifactProvenance` catalog or BlobStore binding.

For normal replay, a unit is visible at a cutoff only if a receipt for that
origin is at or before the cutoff and no invalidation, reconciliation, or
superseding transition visible to the same origin is at or before that cutoff.
Later transitions do not alter an earlier replay. Audit mode may return the
historical unit together with its visible invalidation/reconciliation evidence;
ordinary context construction excludes it after the transition.

## Components

All A0-A2 components use the existing `unit_components`
`TypeDiscriminatedTable<ComponentKind, UnitId, TypedComponentValue>` substrate.
No new DBI is allocated for each component.

### RuntimeOriginComponent

```cpp
struct RuntimeOriginComponent {
    RuntimeObjectRef runtime_instance;
    std::optional<RuntimeObjectRef> producer_node;

    std::string run_id;
    std::optional<RuntimeTraceRef> trace;

    std::optional<RuntimeSequence> event_sequence;
    std::optional<RuntimeOriginKey> sequence_origin;

    std::optional<RuntimeObjectRef> partition;
    std::optional<RuntimeObjectRef> replica;
};
```

If `sequence_origin` or `event_sequence` is present, it must describe the same
normalized origin as the runtime/replica object observations. A mismatch is a
validation error, not a merge policy choice.

`validate_runtime_origin()` is the common validation rule for every A-lane
record. It requires non-empty stable identities and validates
`runtime_instance.kind == Runtime`, `replica.kind == Replica`, and
`producer_node.kind == Node` when present. Optional producer, partition and
replica references must belong to the same stable `(adapter_id,
runtime_instance_id, replica_id)` origin tuple; optional revisions are observed
state and never participate in equality. `RuntimeSequence` and
`RuntimeSequenceRange` use the same tuple. A cross-origin reference is explicit
causal evidence, not a valid local origin field.
When present, `RuntimeOriginComponent.trace.origin` must equal this normalized
origin.

### CausalContextComponent

```cpp
struct CausalContextComponent {
    std::vector<KnowledgeUnitRef> direct_cause_units;
    std::vector<RuntimeObjectRef> direct_cause_events;  // kind = Event

    std::string correlation_id;
    std::string causation_id;

    std::optional<RuntimeSequence> local_log_position;
};
```

### Authority Evidence

Persisted authority metadata is historical evidence, not a current permission
grant. The runtime must re-check live authorization before executing any
action, especially after replay, import or reconciliation.

```cpp
enum class AuthorityEvidenceKind : std::uint8_t {
    Claimed = 1,
    Observed = 2,
    RuntimeVerified = 3,
    OperatorGranted = 4
};

struct AuthorityEvidenceRef {
    RuntimeObjectRef authority;
    AuthorityEvidenceKind evidence_kind = AuthorityEvidenceKind::Observed;
    std::string historical_receipt_id;
    std::int64_t observed_at_ms = 0;
    std::optional<std::int64_t> expires_at_ms;
};
```

### External Host Governance And Tool Lifecycle

An external runtime may describe a capability's declared operational effects so
that planning, UI and policy can reason about them without treating discovery
as permission:

```cpp
struct EffectSemantics {
    bool read_only = false;
    bool destructive = false;
    bool reversible = false;
    bool external_world = false;
    bool creates_commitment = false;
};
```

`EffectSemantics` is provider-declared metadata, not authority evidence and not
a security proof. A host combines declared semantics, its provider profile,
live policy and current authority before it admits an action.

The durable model distinguishes this lifecycle:

```text
discoverable descriptor
  -> live availability
  -> action intent draft
  -> authority/policy admission or rejection
  -> execution attempt
  -> execution receipt or failure evidence
```

An external host may expose deterministic interception points such as
`BeforeAuthorityEvaluation`, `BeforeExecutionAttempt`,
`AfterExecutionAttempt`, `BeforeMemoryAdmission`, `BeforeProviderEgress` and
`BeforeProcedureActivation`. The interceptor is visible host-governance code:
it may reject or annotate a transition and attach evidence, but it is neither a
hidden graph node nor a substitute executor. The core stores declared
capability/procedure requirements and historical evidence only; it does not
discover live tools, run hooks, make authority decisions or invoke tools.

### Message And Provider Provenance

Runtime-facing inputs must preserve the difference between a sender assertion,
a verified principal and an observation reported by a provider. An adapter may
therefore retain a `MessageOriginKind`, an optional asserted sender, an optional
verified sender, a provider/source reference and a verification status. This
allows retrieval and presentation to say, for example, "a peer asserted X",
"the runtime observed X" or "verified principal P reported X" without silently
promoting any of them to an omniscient fact.

Provider-side context compaction, retries and other transformations are also
observations with provenance. They must not be reconstructed from an apparent
message shape or treated as equivalent to an authenticated identity claim.

### PerspectiveComponent

```cpp
enum class PerspectiveMode : std::uint8_t {
    Observer = 1,
    Participant = 2,
    Actor = 3,
    SelfModel = 4,
    OtherModel = 5,
    SystemReconstruction = 6
};

struct PerspectiveComponent {
    RuntimeObjectRef observer;
    std::optional<RuntimeObjectRef> represented_subject;
    std::optional<RuntimeObjectRef> character;
    std::optional<AuthorityEvidenceRef> authority_evidence;

    PerspectiveMode mode = PerspectiveMode::Observer;

    double coverage = 0.0;
    double confidence = 0.0;
};
```

`character` and `observer` are intentionally independent. Two partitions can
both represent the same character while remaining different observers.

Observer, perspective and access scope remain independent. Partial or
disconnected histories and incompatible interpretations may coexist without a
central observer; a reconciliation or schema upgrade cannot retroactively
grant another observer knowledge, endorsement or earlier visibility.

### EpistemicStatusComponent

```cpp
enum class EpistemicLayer : std::uint8_t {
    RawObservation = 1,
    LocalPresentation = 2,
    Interpretation = 3,
    Hypothesis = 4,
    ValidatedClaim = 5,
    NarrativeSummary = 6
};

struct EpistemicStatusComponent {
    EpistemicLayer layer = EpistemicLayer::RawObservation;
    std::optional<double> confidence;

    std::string producer_model_id;
    std::string producer_model_version;

    std::vector<KnowledgeUnitRef> supporting_units;
    std::vector<KnowledgeUnitRef> contradicting_units;
};
```

Retrieval must not automatically mix `Hypothesis` and `ValidatedClaim`.

### Epistemic Validation Matrix

No A-lane cognitive record may create privileged truth from an unbound local
projection. Validation is fail-closed before persistence:

| Record/layer | Required validation |
|---|---|
| Every A-lane cognitive record | `RuntimeOriginComponent` with a valid producer origin; every supplied confidence and coverage value is finite and in `[0, 1]` |
| `LocalPresentation`, `Interpretation`, `Hypothesis`, `NarrativeSummary` | `PerspectiveComponent`; non-empty producer id/version; at least one durable evidence or provenance reference; derived layers require supplied confidence |
| `SelfModel` / `OtherModel` perspective | `observer` and `represented_subject` are stored separately; they may not be inferred to be the same object |
| `ValidatedClaim` | non-empty validation policy id/version plus durable validation evidence; a hypothesis is not promoted merely by confidence |
| `SystemReconstruction` | remains a perspective-bound reconstruction and cannot auto-promote to `ValidatedClaim` |

Absent confidence or evidence never implies `confidence = 1.0`. A record that cannot satisfy
its required row is rejected or retained only as explicitly marked raw
ingestion data; it must not be persisted as a validated cognitive claim.

### Awareness and open-question audit (M2+)

The [memory-foundations audit](audits/2026-11-23-memory-foundations-corrective-audit.md#3-epistemic-awareness--knowledge-gaps)
tracks the gap between these perspective/epistemic contracts and a future
observer/context-qualified open-question or coverage model. Stored existence,
authorized visibility, retrievability, recognized relevance, belief and actual
use are independent. A missing hit is not proof of ignorance; denied records
must not leak through gap diagnostics. Known/unknown quadrants are analysis
vocabulary, not new `KnowledgeUnitKind` values or implemented components.
First test reuse of existing units, evidence and relations before proposing a
new representation. Live cognition and autonomous questioning remain external.

For optional domain schemas, distinguish an absent assertion, a declared
unknown value, explicit negation and an unsupported type/schema. In epistemic
notation, `not K_subject(P)` differs from `K_subject(not P)`; a retrieval miss
establishes neither. Open-world absence does not generate a negated fact, and
the system must not enumerate all possible negations. Reuse the
[typed-decision outcome separation](structured-data-retrieval-roadmap.md#optional-typed-ai-operators)
where applicable without coercing provider `Unsupported`/`Abstained` into
semantic false/unknown. These are future validation cases, not new enum values
or an implemented general epistemic reasoner.

### BiTemporalComponent

The canonical M2+ bi-temporal component lives in
[`memory-lifecycle-governance-roadmap.md`](memory-lifecycle-governance-roadmap.md)
AM-13. This roadmap does not define a second temporal source of truth. A-lane
runtime knowledge time uses that component's `recorded_at_ms`,
`invalidated_at_ms`, `recorded_sequence` and `invalidated_sequence` fields.

### FocusContextComponent

```cpp
enum class FocusTransitionKind : std::uint8_t {
    Acquired = 1,
    Suspended = 2,
    Resumed = 3,
    Completed = 4,
    Abandoned = 5
};

struct FocusContextComponent {
    RuntimeObjectRef focus;
    std::optional<RuntimeObjectRef> parent_focus;

    FocusTransitionKind transition = FocusTransitionKind::Acquired;

    std::optional<double> salience;
    std::optional<double> interruption_cost;
};
```

Memory stores focus context for an episode. The live focus controller belongs
to the runtime.

## Task, Decision And Procedure Payloads

`Task` and `Decision` are no longer merely handoff placeholders in the
A-lane. Their payloads are stored through `unit_components` until a measured
access pattern justifies dedicated DBIs.

```cpp
enum class TaskStatus : std::uint8_t {
    Proposed = 1,
    Accepted = 2,
    Running = 3,
    Suspended = 4,
    Completed = 5,
    Failed = 6,
    Cancelled = 7
};

struct TaskPayload {
    std::string title;
    std::string goal_text;

    std::optional<RuntimeObjectRef> requested_by;
    std::optional<RuntimeObjectRef> parent_task;

    std::vector<CapabilityRef> required_capabilities;
    std::vector<KnowledgeUnitRef> constraints;

    std::optional<std::int64_t> deadline_ms;
};

struct TaskAssignmentLeaseEvidence {
    KnowledgeUnitRef task;
    RuntimeObjectRef assignee;
    RuntimeOriginComponent origin;
    std::int64_t granted_at_ms = 0;
    std::int64_t expires_at_ms = 0;
    std::vector<KnowledgeUnitRef> evidence;
    std::optional<std::string> external_receipt;
};

struct TaskCancellationOutcome {
    KnowledgeUnitRef task;
    RuntimeObjectRef actor;
    RuntimeOriginComponent origin;
    std::string outcome_kind;
    std::vector<KnowledgeUnitRef> evidence;
    std::optional<std::string> external_receipt;
};

struct TaskStateComponent {
    TaskStatus current_status = TaskStatus::Proposed;
    std::uint64_t state_revision = 0;
    std::optional<std::int32_t> priority;
    std::optional<RuntimeObjectRef> assigned_to;
    std::optional<std::int64_t> assignment_lease_expires_at_ms;
    std::optional<KnowledgeUnitRef> assignment_lease_evidence;
    std::optional<KnowledgeUnitRef> cancellation_outcome;
    std::vector<KnowledgeUnitRef> produced_units;
    std::optional<KnowledgeUnitRef> last_transition;
};
```

`TaskPayload` is the stable task definition. Status transitions are append-only
events plus `TaskStateComponent`; they do not mutate the definition just to
record runtime progress.

```cpp
enum class StateMachineSubjectKind : std::uint8_t { Task, Procedure };

struct DurableStateTransition {
    KnowledgeUnitRef transition;
    KnowledgeUnitRef subject;
    StateMachineSubjectKind subject_kind = StateMachineSubjectKind::Task;
    std::uint64_t expected_state_revision = 0;
    std::uint64_t resulting_state_revision = 0;
    std::uint16_t from_status = 0;
    std::uint16_t to_status = 0;
    RuntimeObjectRef actor;
    RuntimeOriginComponent origin;
    std::optional<std::string> external_receipt;
    std::optional<std::string> external_state_revision;
    std::vector<KnowledgeUnitRef> evidence;
    std::vector<KnowledgeUnitRef> state_change_evidence;
};
```

The application/profile layer owns this durable task/procedure state-machine
contract: it validates the declared transition graph, compares
`expected_state_revision` with CAS semantics, and persists transition
provenance. It atomically appends `DurableStateTransition`, advances the
subject state component to `resulting_state_revision`, and updates
`last_transition`; a CAS conflict appends nothing. The transition's `subject`
must resolve to the same occurrence as the mutated task/procedure record, and
`resulting_state_revision == expected_state_revision + 1`. Every accepted
transition records durable runtime origin, actor, and any available external
receipt/revision. The memory library does not schedule work, grant authority,
invoke a capability or decide whether an external runtime should perform the
transition; those remain runtime/operator responsibilities.
`mdbx-containers` supplies only the generic transactional storage primitives
used by this application-owned contract.

Priority and assignment leases are durable application-owned observations, not
a scheduler: the application decides assignment, renewal, expiry handling and
queue ordering. A cancellation transition records its structured outcome and
evidence; the library never invokes or interrupts external work.

`TaskStateComponent` is valid only when `assigned_to`,
`assignment_lease_expires_at_ms`, and `assignment_lease_evidence` are either all
present or all absent. The referenced `TaskAssignmentLeaseEvidence` must name
the same task occurrence, assignee, expiry and normalized origin. `Cancelled`
requires `cancellation_outcome`; every other status has no active cancellation
outcome. Any priority, lease, or cancellation change is represented by the
accepted `DurableStateTransition.state_change_evidence`, yielding an immutable
audit/reconciliation history rather than a mutable observation alone.

```cpp
struct DecisionAlternative {
    std::string alternative_id;
    std::string description;

    std::optional<double> predicted_utility;
    std::optional<double> predicted_risk;

    std::vector<KnowledgeUnitRef> supporting_units;
    std::vector<KnowledgeUnitRef> opposing_units;
};

struct DecisionPayload {
    std::vector<DecisionAlternative> alternatives;
};

struct DecisionSelectionComponent {
    std::string selected_alternative_id;
    std::string rationale_summary;
    std::optional<double> confidence;

    std::optional<RuntimeObjectRef> committed_by;
    std::optional<AuthorityEvidenceRef> authority_evidence;
    std::vector<RuntimeObjectRef> resulting_actions;  // kind = Action or Event
};
```

`TaskPayload` and `DecisionPayload` are immutable definitions. Assignment,
status, produced units, selected alternative, rationale, committer and resulting
actions are mutable observed state and therefore live in `TaskStateComponent` or
`DecisionSelectionComponent` with append-only transition evidence. Identity and
content-digest recipes include only the immutable definition, envelope identity
and declared immutable references; they exclude state revisions and all mutable
components. LLM-generated rationale is not a complete causal explanation.
Canonical causes come from `CausalContextComponent` and supporting units.

`Procedure` is distinct from `Playbook`:

- `Playbook`: curated human-authored or reviewed guidance;
- `ProcedureCandidate`: learned/imported proposal from traces;
- `Procedure`: validated, versioned operational knowledge;
- `RuntimeCapability`: executable runtime function; memory stores references
  and requirements, not implementation.

```cpp
enum class ProcedureStatus : std::uint8_t {
    Candidate = 1,
    Validating = 2,
    Active = 3,
    Degraded = 4,
    Blocked = 5,
    Superseded = 6,
    Retired = 7
};

struct ProcedurePayload {
    std::string name;
    std::string description;

    std::uint64_t version = 1;

    std::vector<CapabilityRef> required_capabilities;
    std::vector<KnowledgeUnitRef> preconditions;

    std::string workflow_format;
    std::string workflow_reference;

    std::vector<KnowledgeUnitRef> source_episodes;
    std::vector<KnowledgeUnitRef> validation_cases;
};

struct ProcedureStateComponent {
    ProcedureStatus current_status = ProcedureStatus::Candidate;
    std::uint64_t state_revision = 0;
    std::optional<KnowledgeUnitRef> last_transition;
};

struct ProcedureStatsComponent {
    std::uint64_t activation_count = 0;
    std::uint64_t success_count = 0;
    std::uint64_t failure_count = 0;
    std::optional<double> estimated_success_probability;
    std::optional<double> mean_utility;
};
```

`ProcedureStateComponent` uses the same `DurableStateTransition` protocol with
`subject_kind = Procedure`. The application/profile layer owns durable state,
CAS and transition-history validation for the stored procedure record, while
the runtime owns execution, worker scheduling, capability invocation and
authority policy. A state transition without durable runtime provenance is a
validation error, not an invitation for the store to infer or execute work.

Do not persist function pointers, closures or ADELIA node handles in
`ProcedurePayload`.

## Prospective and expectation semantics

This section defines the semantic overlay for records that describe a future
action, condition or observation. It is a federated view over existing runtime
records, temporal components, provenance and resolution evidence. It does not
introduce a new `KnowledgeUnitKind`, a universal `ProspectiveComponent`, a
scheduler, a recurrence engine, a reservation service or a public C++/MDBX
schema.

The existing record owners remain distinct:

| Meaning | Existing owner |
|---|---|
| Commitment or intended action | `TaskPayload` and `TaskStateComponent` |
| Selected future course and rationale | `DecisionPayload` and `DecisionSelectionComponent` |
| Prediction or expected future condition | expectation/prediction semantics defined here, mapped to existing records and components by a later profile |
| Later evidence about what happened | existing observation/event/fact/runtime evidence records |

A statement in a prompt is not automatically a commitment. A task becomes a
durable commitment only through the host/runtime admission path. A `Decision`
is a selected course, not a generic planning container. A
`ProcedureCandidate` remains a learned or imported action proposal and does
not become a one-off plan merely because it has a future-oriented description.

### Expectation provenance

An expectation describes a proposition or condition that may be resolved by
later evidence. Its conceptual provenance includes:

- `asserted` or `derived` origin;
- immediate inputs and source/provenance references;
- derivation policy, rule or model identity and revision when derived;
- explicit assumptions;
- `generated_at`;
- the predicted interval and any observation/resolution window;
- confidence or calibration qualifiers when applicable;
- append-only resolution evidence references.

A derived expectation remains a derived claim. In particular:

```text
derivation              != independent observation
copying                 != corroboration
prediction              != observed fact
```

Confidence applies to a prediction or forecast; it does not turn a commitment
into a probability or grant authority. A resolved expectation remains a
historical expectation. A later observation is separate evidence linked by an
append-only resolution record; the expectation is not rewritten into a fact.

### Temporal and resolution semantics

These time concepts are deliberately separate:

```text
expected_from / expected_until
    predicted interval in which a condition is expected

observation_due_at / resolution_window
    when evidence is expected or when resolution is evaluated

valid_from / valid_until
    existing Temporal/BiTemporal source/world valid-time bounds when used
    by the mapped expectation profile; not the predicted interval or deadline

TaskPayload.deadline_ms
    obligation completion bound
```

The canonical temporal owner remains AM-13 in
[`memory-lifecycle-governance-roadmap.md`](memory-lifecycle-governance-roadmap.md#3-am-13-bi-temporal-knowledge).
Its source/world valid time is separate from recorded/knowledge time. This
profile does not redefine those fields or automatically copy the predicted
interval or observation deadline into them.

Therefore:

```text
deadline                  != valid_until
expectation window ended  != prediction refuted
missed observation        != proposition false
```

Resolution and window expiry are separate conceptual axes:

| Axis | Conceptual values |
|---|---|
| Resolution | Pending, Confirmed, Refuted, Withdrawn |
| Window | Open, Expired |

`ExpiredUnresolved` means an expired window with pending resolution; it is
not an irreversible epistemic verdict. Late evidence may resolve it as
`Confirmed` or `Refuted`, and an explicit withdrawal may resolve it as
`Withdrawn`. For example, evidence received on Saturday that a package arrived
on Friday can confirm a Friday expectation that was unresolved at expiry.
These are normative semantics, not new public enums or a replacement Task FSM.

Clock passage alone does not produce `Refuted`, `Violated` or `False`. Such a
transition requires resolution evidence or an explicitly declared
closed-world policy whose scope, frontier and evidence are recorded. An ended
expectation window may therefore remain unresolved. Any durable resolution is
append-only and preserves the original expectation, its revision/frontier and
the evidence used for the resolution. Late resolution records when the
evidence became known separately from when the observed event occurred;
it does not retroactively rewrite the earlier expired-unresolved view.

### Ephemeral scenario overlays

A what-if query is a read-only projection over a pinned baseline:

```text
durable baseline at a pinned frontier
    + ephemeral hypothetical overlay
    -> projected view
```

The overlay may contain hypothetical events, assumptions or deltas, but it is
not an observed event, commitment, decision or canonical fact. A scenario
evaluation identifies its pinned baseline, hypothetical inputs, assumptions,
policy/model revision, projection coverage and unknowns. When reproduction or
audit/replay of the view is promised, it must retain:

- a baseline revision/frontier/reference that can rematerialize the exact
  inputs, or a retained snapshot sufficient for that purpose, plus a baseline
  digest for verification;
- the overlay payload or a durable replay reference resolving to that payload,
  plus its digest;
- the assumptions and required computation provenance, including policy/model
  revision and any execution inputs or retained outputs needed by the declared
  replay mode.

A digest is integrity/identity evidence, not a snapshot or replay material.
An ephemeral scenario need not promise later replay. An audit-only retained
result may likewise declare replay unavailable; persistence alone does not
establish reproducibility. Missing or no-longer-resolvable replay inputs must
be reported as unavailable, not replaced with current baseline data or
reconstructed from a digest.

The overlay itself has no canonical identity, lifecycle state or usage counter.
Baseline retrieval follows the ordinary retrieval and usage contract; evaluating
a scenario must not create artificial usage feedback for the hypothetical
overlay. The projection does not publish a new memory revision, resolve an
expectation, alter current state or grant action authority.

If a scenario result is retained for audit or replay, it is explicitly a
derived/hypothetical artifact. Persistence for audit/replay is not admission
into factual retrieval:

```text
hypothetical artifact
    -> excluded from ordinary factual/current-state retrieval by default
    -> included only by an explicit scenario/history-of-reasoning profile
```

Promotion is an explicit host/runtime transition:

```text
scenario
  -> host decision/admission
  -> Task / Decision / Expectation
```

The memory library does not infer this promotion from repeated consideration,
prompt inclusion or a model-generated explanation.

### Projected availability and host boundary

A durable commitment or expected obligation may constrain a host's projected
capacity without changing the observed current resource state:

```text
resource exists
    != resource is currently available
```

The memory layer stores commitments, observations and their provenance. The
external runtime/planner owns reservations, capacity models, projected
availability, scheduling and effectful admission. A computed availability view
is derived output with a baseline frontier, assumptions and policy/model
identity; it is not a new unproven current fact.

### Recurrence materialization boundary

A recurrence rule is owned by the host/runtime. The host may materialize a
bounded horizon of expected occurrences into ordinary expectation records, or
the memory layer may retain those already-materialized occurrences with
lineage to the host-owned rule. Every materialized occurrence carries:

- rule provenance and rule revision;
- an explicit materialization horizon;
- stable occurrence identity within that rule generation;
- the policy/frontier used for materialization.

No unbounded or hidden generation is allowed. A changed recurrence rule creates
a new materialization generation or explicit supersession path; it does not
silently rewrite prior observations or expectations. Scheduler execution,
calendar expansion and reservation remain outside agent-memory-cpp.

### Acceptance fixtures

The future implementation/evaluation gate must cover at least:

| Fixture | Required result |
|---|---|
| Deadline vs validity vs predicted interval | `deadline`, `valid_from/valid_until` and `expected_from/expected_until` remain distinct |
| Expired expectation | no automatic refutation or false claim without resolution evidence/closed-world policy |
| Late resolution | late evidence can confirm/refute an expired-unresolved expectation; append-only resolution preserves the earlier knowledge-time view |
| Derived forecast | inputs, derivation identity and assumptions round-trip; it is not independent corroboration |
| Scenario isolation | overlay projection does not publish a memory revision, lifecycle transition or hypothetical usage state |
| Scenario replay | declared replay rematerializes pinned baseline and overlay inputs and verifies digests; digest-only or unavailable inputs do not establish replayability |
| Baseline usage | baseline retrieval follows the ordinary usage contract; the overlay creates no artificial usage event |
| Hypothetical retention | retained scenario artifact is excluded from ordinary factual/current-state retrieval |
| Explicit promotion | only host admission creates a durable Task, Decision or Expectation |
| Recurrence horizon | occurrences have rule lineage, bounded horizon and occurrence identity |
| Availability projection | projected capacity preserves assumptions, frontier and unknown/partial coverage |

This is a semantic and research contract. It does not claim that these records,
projections or fixtures are implemented in the current backend.

## Typed Relations

Causal and runtime relations use application-owned `EdgeKind` values and
typed graph edge payloads. Important semantics must not live only in
`primary_text = "A caused B"`.

The common `GraphEdge` is the one typed graph projection of its required
Relation `KnowledgeUnit`: `edge_id` equals `relation_unit.global_id`, whose
occurrence identity, lifecycle and provenance are authoritative. The edge holds
endpoint refs, kind, relation class, payload and evidence. The outgoing and
incoming graph DBIs are two physical orientations of this Relation-owned record.
Import/export carries the Relation unit and validates/remaps the edge with it;
packed adjacency is only a rebuildable traversal optimization.

Every application graph edge also carries the common `RelationClass` declared
by `memory-lifecycle-governance-roadmap.md`. The runtime relation vocabulary
below is `Semantic` unless a caller explicitly records an evidence,
supersession or technical-lineage relation; ordinary graph expansion therefore
cannot cross those non-semantic classes by accident.

Recommended relation vocabulary:

```text
OBSERVED_BY
PRESENTED_TO
INTERPRETED_BY
HYPOTHESIZED_BY
SUPPORTED_DECISION
OPPOSED_DECISION
SELECTED_ACTION
PRODUCED_OUTCOME
CAUSED
CORRELATED_WITH
SUPERSEDES_KNOWLEDGE
CONTRADICTS
MERGED_WITH
COMPILED_INTO
VALIDATED_BY
REQUIRES_CAPABILITY
EXECUTED_BY
```

## Retrieval Extensions

Additional `RetrievalPlan` fields are optional and must not be required by
ordinary RAG profiles:

```cpp
struct RuntimeRetrievalFilters {
    std::vector<RuntimeObjectRef> runtime_instance_filter;
    std::vector<RuntimeOriginKey> origin_filter;
    std::vector<RuntimeObjectRef> observer_filter;
    std::vector<RuntimeObjectRef> character_filter;
    std::vector<RuntimeObjectRef> producer_node_filter;
    std::vector<RuntimeTraceRef> trace_filter;

    std::vector<RuntimeSequenceRange> sequence_ranges;

    std::vector<EpistemicLayer> epistemic_layers;

    bool require_evidence = false;
    bool include_conflicts = true;
    bool include_superseded = false;
};
```

Every supplied runtime filter is an exact stable-identity predicate; optional
revisions are ignored. `runtime_instance_filter`, `origin_filter` and each
`RuntimeSequenceRange` intersect, and a sequence range is valid only for the
same runtime/replica origin selected by those filters. A plan that names
incompatible origins is invalid rather than an empty best-effort query.

Physical index mapping:

| Filter field | Canonical substrate | Logical key shape |
|---|---|---|
| `trace_filter` | `metadata_filters` | `(scope_id, RuntimeTrace, encoded_origin, trace_id, span_id) -> UnitId` |
| `runtime_instance` | `metadata_filters` | `(scope_id, RuntimeInstance, encoded_runtime_ref) -> UnitId` |
| `producer_node` | `metadata_filters` | `(scope_id, RuntimeProducer, encoded_runtime_ref) -> UnitId` |
| `observer` | `metadata_filters` | `(scope_id, RuntimeObserver, encoded_runtime_ref) -> UnitId` |
| `character` | `metadata_filters` | `(scope_id, RuntimeCharacter, encoded_runtime_ref) -> UnitId` |
| `epistemic_layer` | `metadata_filters` | `(scope_id, EpistemicLayer, layer) -> UnitId` |
| `procedure_status` | `metadata_filters` | `(scope_id, ProcedureStatus, status) -> UnitId` |
| `replica` | `metadata_filters` | `(scope_id, RuntimeReplica, encoded_runtime_ref) -> UnitId` |
| `event_sequence` | `runtime_sequence_index` profile delta | `(scope_id, ProducerEvent, encoded_origin, sequence, UnitId)` |
| visibility receipt | `runtime_sequence_index` profile delta | `(scope_id, VisibilityReceipt, encoded_origin, sequence, GlobalKnowledgeUnitId)` |

The metadata rows are generic secondary keys, not per-component DBIs.
Sequence rows are different: the A1 `runtime_sequence_index` profile delta owns
their range keys, because neither metadata filtering nor temporal wall-clock
indexes can implement origin-scoped sequence ranges. Its logical adapter treats
visibility receipts as durable records and producer-event rows as rebuildable
acceleration. A profile without that delta may not advertise
`KnowledgeAtSequence` as indexed or latency-bounded; it must reject the filter
or document a deliberately scan-backed experimental path.

New query classes:

```text
CausalWhy
DecisionRecall
TaskRecall
ProcedureLookup
PerspectiveLookup
KnowledgeAtSequence
UnresolvedProblemLookup
EvidenceDrillDown
```

## Progressive Disclosure

```cpp
enum class DetailLevel : std::uint8_t {
    Symbolic = 1,
    Summary = 2,
    Structured = 3,
    Evidence = 4,
    Raw = 5
};

struct DrillDownRef {
    KnowledgeUnitId target_unit;
    DetailLevel available_level = DetailLevel::Summary;
};
```

`DrillDownRef::target_unit` is an ephemeral local retrieval handle. It is valid
only inside the current database/session response and must not be serialized as
a durable cross-replica reference. Durable drill-down references use
`KnowledgeUnitRef`.

`RetrievalHit` may expose the current detail level, drill-down refs,
perspective summary and epistemic layer. This lets ADELIA first receive an
addressable outline and request raw evidence only when needed.

Context block labels must preserve perspective:

```text
User stated:
Planner believed:
RiskNode inferred:
System reconstruction estimates:
```

Do not collapse these into one omniscient statement.

## Procedure Activation

`ProcedureActivationCandidate` is a retrieval/planning artifact, not an
execution request. Its canonical value-type contract is owned by
[`knowledge-activation-roadmap.md`](knowledge-activation-roadmap.md); this
roadmap maps its `missing_capabilities` to neutral `RuntimeObjectRef` values and
keeps execution outside memory.

Memory stores capability id, version, declarative input/output schema, safety
metadata and procedure requirements. The runtime owns callable implementation,
live availability, authority, resource budget and the actual node providing a
capability.

Procedure learning flow:

```text
trace episodes
  -> ProcedureCandidate
  -> sandbox/runtime validation
  -> active Procedure
  -> runtime executions
  -> outcome statistics
  -> degradation or retirement
```

Memory records proposals and evaluations. Promotion to active procedure is a
runtime/operator policy decision.

### Procedural evidence and correction traces

Procedure mining consumes an explicit semantic evidence contract rather than
only a success counter. A `ProcedureEvidenceTrace` is an immutable or
revisioned record with these fields:

```text
initial_context, goal, relevant_inputs,
attempted_action, observed_result, failure_or_effect_class,
diagnostic_summary, corrective_action, verification_result,
final_outcome, cost_and_latency_effects, source_trace_refs
```

The contract does not require persisting model chain-of-thought. A diagnostic
summary is an externally produced, provenance-bearing explanation or error
classification. Both successful executions and failed-then-corrected
executions are eligible evidence; an unverified proposal remains a candidate.
Failure, rollback and unsuccessful verification are first-class evidence and
must not be collapsed into a successful outcome.

`ProcedureStatsComponent` is interpreted conditionally: outcome aggregates
are keyed by procedure version plus validated precondition and capability or
environment fingerprints. A global `P(success | procedure)` is not assumed
stationary. The smallest useful stored observation is the fingerprint,
outcome class, cost, and source trace reference; higher-level aggregates may
be rebuilt.

An optional `ProcedureTraceExport` may emit canonical traces as JSONL, Parquet
or an external callback for offline mining, imitation or evaluation. Training
frameworks, schedulers and executors remain outside the library. Importers
must preserve identity, sequence, causal links, outcomes, versioning and
provenance, and must fail closed on an omitted source revision.

Long-running runtime work may persist a problem, procedure state, checkpoint
and trajectory as durable evidence, while the active LLM session, scheduler and
executor remain ephemeral host concerns. A resumed run must bind its new
execution to the prior checkpoint/trajectory explicitly; no stored procedure
or trace is an implicit instruction to resume or execute work.

## Optional Graph-View Architecture Reference

If an external runtime later represents workflows, conversations or agent
state as graphs, use `mockturtle` as an architectural reference rather than a
core dependency. Prefer small capability/trait requirements and generic
algorithms over one virtual `IGraph` hierarchy, and layer read-only views such
as context, trace, cost, permission, cache or UI views over a base graph.
This keeps storage, execution, rendering and observability separately owned.

Graph rewrites that are sound for pure Boolean networks are unsafe by default
for LLM calls, tool calls, memory writes and external commits. Any external
runtime optimization pass must first require declared traits such as purity,
determinism, idempotence, side effects and cacheability; effectful nodes may be
removed, duplicated, reordered or retried only under the corresponding
host-governed semantics. This roadmap neither adds a graph executor nor adopts
`mockturtle` as a dependency.

## Partition And Reconciliation

Transport and consensus are out of scope, but memory needs neutral records for
semantic import/export and conflict preservation.

```cpp
struct ReplicaStamp {
    RuntimeObjectRef replica;
    std::uint64_t counter = 0;
};

enum class ConsistencyClass : std::uint8_t {
    Local = 1,
    MonotonicReplicated = 2,
    CausalReplicated = 3,
    LeasedSingleWriter = 4,
    QuorumRequired = 5,
    OperatorConfirmed = 6
};
```

```cpp
enum class ReconciliationRelation : std::uint8_t {
    Identical = 1,
    Compatible = 2,
    Complementary = 3,
    Superseding = 4,
    Contradictory = 5,
    Incomparable = 6
};

struct ReconciliationResolution {
    KnowledgeUnitRef left;
    KnowledgeUnitRef right;
    RuntimeObjectRef resolved_by;
    RuntimeOriginComponent origin;
    std::string policy_id;
    std::string policy_version;
    std::vector<KnowledgeUnitRef> evidence;
    std::optional<std::string> external_receipt;
};

struct ReconciliationConflict {
    KnowledgeUnitRef left;
    KnowledgeUnitRef right;

    ReconciliationRelation relation = ReconciliationRelation::Incomparable;
    std::vector<KnowledgeUnitRef> evidence;
    std::optional<KnowledgeUnitRef> resolution;
};
```

Duplicate content does not imply duplicate occurrence. Two records with the
same content hash may remain distinct if their `GlobalKnowledgeUnitId`,
runtime origin or causal context differs.

An unset `resolution` means the conflict remains retrieval-visible. A set value
must resolve to an immutable `ReconciliationResolution` for the same ordered
pair or explicitly documented symmetric pair, with resolver, policy version,
origin and evidence. The boolean state is derived from the presence of that
record and never overwrites the unresolved evidence.

Erase/tombstone merge is monotonic. If one partition carries an authorized
erase tombstone, merge must not resurrect the erased sensitive record. Derived
projections, embeddings, summaries and materialized states may be rebuilt
locally from canonical records; they do not have to be replicated as canonical
truth.

Without coordination, the monotonic core may append raw events, observations,
hypotheses, provenance and procedure candidates. Erase, final conflict
resolution, active procedure changes, identity-model changes and irreversible
external commits require runtime authority.

After merge, unresolved conflict is retrieval-visible:

```text
Partition A believed X.
Partition B believed Y.
X and Y are currently unresolved.
```

## DBI Budget

A0-A2 use existing substrate:

| Data | Existing substrate |
|---|---|
| runtime origin | `unit_components` |
| causal context | `unit_components` + graph edges |
| perspective | `unit_components` |
| epistemic status | `unit_components` |
| focus context | `unit_components` |
| task/decision/procedure payloads | `unit_components` initially |
| sequence filtering and durable visibility receipts | `runtime_sequence_index` profile delta with logical adapter |
| raw event payload | `ResourceBodyStore` |
| causal relations | `graph_edges_by_src` / `graph_edges_by_dst` |
| conflicts | units + graph relations |
| global knowledge-unit identity | `unit_components` + `global_unit_id_to_local_id` profile delta |

Do not add a separate `runtime_event_index` or revive `temporal_event_index`:
the only A-lane materialized range key is the explicitly budgeted
`runtime_sequence_index` profile delta. `global_unit_id_to_local_id` is an M1b
`DurableGlobalIdentity` capability reusable by A-lane profiles, rather than an
overloading of a scope-local metadata index. If partition support later needs more materialized
DBIs, `replica_frontiers` and `reconciliation_jobs` are the first candidates,
but they are not in the canonical or expanded budget until a concrete
implementation task updates `dbi-manifest.yaml`.

## Evaluation

Metrics:

```text
CausalPathFidelity
PerspectiveIsolationAccuracy
EpistemicLayerAccuracy
KnowledgeAtSequenceAccuracy
ProvenanceCompleteness
ConflictPreservationRate
ProcedureActivationPrecision
ProcedureActivationRecall
OutcomeCalibration
ReplayDeterminism
ReconciliationConvergence
DerivedDeletionClosure
ProgressiveDisclosureTokenEfficiency
```

Golden scenarios:

| Scenario | Expected protection |
|---|---|
| `SameEventDifferentPerspectives` | Several node interpretations remain distinct |
| `KnowledgeAtSequence` | A node does not retrieve knowledge learned later |
| `CausalWhy` | Decision, evidence and direct causal path are returned |
| `DecisionAlternatives` | Selected and rejected alternatives are preserved |
| `ProcedureActivation` | Procedure activates only with matching preconditions/capabilities |
| `ProcedureDegradation` | Repeated failures degrade procedure without deleting history |
| `PartitionAppendMerge` | Independent observations survive merge |
| `PartitionConflictPreserved` | Contradictory claims remain visible |
| `ImportLocalIdCollision` | Same local IDs from different workspaces bind to their distinct global occurrence IDs |
| `ImportLocalIdRemap` | Import remaps a local ID without changing the referenced global occurrence ID |
| `IdentitySchemeMismatch` | Incompatible identity scheme fails before reconciliation records are written |
| `VisibilityReceiptRoundTrip` | Export/import preserves the one origin-local receipt and `KnownAtSequence` cutoff; a producer event may not replace it |
| `VisibilityReceiptConflict` | Different first-visible sequences or incompatible evidence for one global unit/origin pair fail closed and preserve no replacement receipt |
| `RelationEdgeRoundTrip` | Relation unit and its one edge survive export/import with endpoint remap, matching edge/global ID, source refs and evidence |
| `RelationEdgeMismatch` | Edge ID, relation reference, endpoint or evidence mismatch fails before either physical orientation is published |
| `RelationLifecyclePropagation` | Erase or supersede of a Relation unit removes its edge from normal traversal while retaining audit evidence per policy |
| `EqualContentDistinctOccurrences` | Equal content with distinct global occurrence IDs remains distinct after import |
| `PerspectiveLeakage` | Local perspective does not leak without allowed projection |
| `EvidenceDrillDown` | Summary opens to structured record, then raw evidence |
| `DerivedErasePropagation` | Sensitive-source erase marks derived units stale/erased by policy |
| `ReplayDeterminism` | Same append-only corpus rebuilds same derived projection |

## A-Lane Readiness

The A-lane is orthogonal to M0/M1/M2. It does not change the normative scope
lock in `milestones.md`.

The [Early Opt-in Runtime Core proposal](early-runtime-core.md) is a separate
foundation lane. External reference mapping and retaining opaque owner records
or checkpoint evidence can start before these readiness milestones. This does
not implement A0 unit projections, A1 components/graph/sequence indexes, A2
activation, or W0 resume; each existing capability below retains its own gate.

| Lane | Name | Scope | Prerequisites |
|---|---|---|---|
| A0 | Adapter prototype | `Custom` units, typed metadata, example adapter | M0 raw/resource/projection substrate |
| A1 | Cognitive trace contracts | runtime origin, causal, perspective, epistemic components, sequence filters | M1b components, FullSourceRefs, graph substrate, DurableGlobalIdentity and identity-scheme validation; M2+ for bi-temporal |
| A2 | Task, Decision and Procedure | formal payloads, procedure activation, capability refs, outcome stats | M1b + activation metadata; M1c for background validation jobs |
| A3 | Partition and reconciliation | replica stamps, import/export, semantic conflicts, merge tests, identity/remap fixtures | M1b DurableGlobalIdentity and identity-scheme validation; M2/M2+ lifecycle governance |
| A4 | Plasticity support | procedure mining, topology mutation evidence, introspection snapshots, rollback records | external runtime policy; memory stores evidence only |

## ADELIA Reference Adapter

ADELIA integration should live in an adapter package. The adapter maps:

```text
ADELIA runtime/node/character/capability ids -> RuntimeObjectRef
ADELIA traces/spans                         -> RuntimeOriginComponent
ADELIA focus/task state                     -> FocusContextComponent / TaskPayload
ADELIA decisions/actions/outcomes           -> DecisionPayload + causal edges
ADELIA procedure proposals                  -> ProcedurePayload candidates
```

The adapter may depend on ADELIA. `agent-memory-cpp` core must not.

Reference patterns, not dependencies:

- Anthropic Agent SDK: https://github.com/anthropics/claude-agent-sdk-python
- Anthropic quickstarts (including the knowledge-wiki example):
  https://github.com/anthropics/claude-quickstarts
- Anthropic skills and plugins: https://github.com/anthropics/skills and
  https://github.com/anthropics/claude-plugins-official
- mockturtle: https://github.com/lsils/mockturtle
