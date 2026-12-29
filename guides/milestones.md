# milestones.md

Normative milestone and capability manifest for `agent-memory-cpp`.

This document is the conflict resolver for roadmap scope. If another guide
claims a capability belongs to a different milestone, this file wins until the
other guide is updated. Other roadmap documents may be `Normative`,
`Informational`, `Proposal`, `Experiment`, or `Superseded`; this file is
`Normative`.

## First product release: revisable knowledge (R1)

**Required, not qualified.** R1 denotes the next product release, not a version
or a change to an already published preview. This slice overrides later
milestone labels for these requirements only. The rest of AM-13 through AM-24
retains its own schedule. See the [owner and cases](memory-lifecycle-governance-roadmap.md#r1).

| Capability | Required API / profile | Acceptance | Exclusions / status |
|---|---|---|---|
| AM-13/T0, AM-18, AM-19 | Typed observation/claim revisions, scope-local cuts, reverse lookup, explanation | R1-01–08, R1-14; both orders and fresh-process reopen | No automatic acceptance or universal entity resolver; required |
| AM-14, AM-23, AM-24 | Exact supports, conditional publication, current access through delivery, lexical/vector/hybrid and context | R1-09–11, R1-14–16; stale worker, negative result and permission changes | No inference service; required |
| Retention and forgetting | Opt-in revision profile, current/history, cleanup and restore admission | R1-12–14, R1-16; installed C++17 consumer with MDBX and build without it | No physical media or independent backup deletion promise; required |

No release, migration, production Current or Product Search activation follows
from this contract. Measure cold/warm serving, changes, rebuilds and cleanup
separately before making any service-level claim.

## Milestone Ladder

Every row in a "Required capabilities" table is a release gate for that
milestone. A milestone is complete only when each required capability has a
normative owner, required public API, required DBI/profile delta, correctness
tests, reopen/crash tests where storage is involved, explicit exclusions and
performance gates when latency/throughput is claimed. The default status for
rows in this file is `Planned`; implementation PRs must update status to
`Implemented` only with passing tests and diagnostics.

Backend context/lifecycle, shared-connection and cross-backend atomicity rules
are cross-cutting contract scope owned by
[`storage-backend-integration-roadmap.md`](storage-backend-integration-roadmap.md).
This guide does not make that contract an implemented milestone capability;
milestone rows below still decide when a concrete backend/API may ship.

Dependency DAG:

```text
M0 -> M1a
M0 -> M1b
M0 -> M1c
M1a, M1b and M1c do not depend on one another unless an implementation profile
explicitly opts into a combined stack.
M1a/M1b/M1c -> M2
M2 -> M2+
```

The early opt-in Conversation Core profile below is a bounded exception to
waiting for the full M2 ladder. It depends on qualified identity, canonical
storage and backend composition, not completion of every M1 profile. It does
not add requirements to the default M0 document profile.

### M0 - Lexical Document Memory

Goal: ship a small, deterministic, local document memory that can ingest raw
files and answer retrieval requests without dense embeddings, graph expansion,
background compaction, sync, or agent orchestration.

Required capabilities:

| Capability | Required API | Required DBI | Required tests | Deferred dependencies | Owner |
|---|---|---|---|---|---|
| Raw resource ingest | `IResourceImporter`, `IResourceManifestStorage`, `ResourceBodyStore`, `ResourceManifest` | `resource_bodies` profile delta if MDBX-backed | import UTF-8 `.md`/`.txt`/logs, stable logical ResourceId across an update, re-open, reject derived text without extractor provenance | chunked body store optional | `resource-reindexing.md`, `mdbx-containers-extension-tz.md` |
| Chunk/Note units | `IKnowledgeUnitStore::create_or_get_unit` | `knowledge_units`, `content_key_to_unit_id`, `knowledge_units_by_kind` | create/get/reopen, duplicate content dedupe | Fact/QA rich payloads; optional `ChunkPayload` profile | `knowledge-base-roadmap.md` |
| Immutable identity | `KnowledgeUnitKey`, `supersede_unit`, `update_mutable_fields` | `content_key_to_unit_id` | identity-field update rejected, mutable patch accepted | merge policy | `knowledge-units-roadmap.md` |
| Source summaries | `SourceRefSummary` inline in envelope | `knowledge_units` | imported raw unit carries a revision-bound citation preview that survives reopen and resource update | full `source_refs` DBI | `knowledge-base-roadmap.md` |
| Original projection | `IProjectionStore` | `unit_projections` | stale revision skipped, projection regenerated | QA/Summary projections | `knowledge-base-roadmap.md` |
| Lexical retrieval | `ILexicalIndex`, `LexicalRetriever` | lexical dictionary/stats/postings from TZ | BM25F over `Original`, p95 target fixture | dense, learned sparse | `lexical-search-roadmap.md` |
| Scope isolation | `ScopeId` in every secondary/range key | all secondary DBIs | cross-scope leakage tests | distributed scope routing | `memory-stacks-roadmap.md` |
| Retrieval trace | `IRetrievalTrace` minimal events | none | trace contains query, candidate counts, filters | full metrics | `knowledge-base-roadmap.md` |

M0 must not require `IEmbedder`, graph expansion, persistent runtime queue,
compaction jobs, sync, translation, bi-temporal storage, speaker memory, or
compiled wiki profiles.

M0 is text-only: it does not natively ingest PDF/DOCX/image/audio/video, run
OCR/ASR, or claim original page/frame/media citations. An externally extracted
UTF-8 text may be imported only as explicitly derived text. Non-text connectors
must use the M2 artifact provenance profile.

### Early opt-in Conversation Core (Planned)

The [Foundation Closure Gate](audits/2026-11-foundation-closure.md) is a
pre-P4-1 review step, not a new capability or permission to deploy a journal.

Priority: the first practically useful **chat profile** for chat importers and
Efi dialogue memory must retain real conversations before expanding
experimental search algorithms. This is a planned, separately selected profile
over the minimal canonical-storage substrate; it is **not implemented**. This
adds no factory/capability flag, release authorization or declaration that M2
is complete. M0 remains the default lexical document profile. The Conversation
Core name assigns no persistent capability number or DBI schema.

The [Conversation/Event proposal](conversation-event-contract.md) owns the
proposed domain invariants and small-PR plan; its
[ADR](adr/2026-11-conversation-event-identity.md) records Phase 1 values integrated
in `main@386e26fe9176d268722894cd9f48df33f3b7bf72`. Standalone AMXR v1 passed its
integration gate and is CLOSED within that scope. Phase 2 Event Codec v1 is
integrated with the qualified Phase 3A/3B stack through #698 at
`main@77a278be`. The
[Phase 3A reference store](conversation-reference-store.md) implements instance-local
immutable exact history, deterministic current views, CAS correction and bounded
snapshot paging. The dependent [Phase 3B source importer](conversation-source-import.md)
adds authored source-shaped normalization, instance-local idempotence and
coordinated key/ID admission, not upstream SDK or durable recovery qualification.
Durable ID allocation/persistence (4) has private P4-1/P4-2/P4-3 implementation
and qualification integrated through #703 at `main@8a092d51`; full Phase 4, Core
qualification (5) and the derived bridge (6) remain Planned. The separate
[Phase 4 implementation brief](conversation-durable-store-phase4-plan.md)
defines durable slices and gates. The owner authorized guarded #702/#703
integration on 2026-11-26; the
[integration receipt](audits/2026-11-26-conversation-p4-2-p4-3-integration.md)
preserves exact source/main trees and post-main CI/Packaging. Historical
local/independent evidence remains in the
[P4-2 note](experiments/2026-11-25-conversation-durable-p4-2.md) and
[P4-3 correction/frontier slice](experiments/2026-11-26-conversation-durable-p4-3.md)
note. Full P4-5 and public durable activation remain open.
The [P4-4 admission audit](audits/2026-11-26-conversation-p4-4-admission-gate.md)
records the resolved contract gate: coordinated Edit/Tombstone/Restore requires
the [exact DTO/witness2/read-only delta](conversation-durable-admission-v2-proposal.md).
The owner approved exact delta `aa0bae40`: fresh opt-in witness2 without
dual-reader/migration and read-only API extraction. P4-4 implementation is
authorized on fresh experimental environments, not existing-data activation.
The [P4-4 qualification](experiments/2026-11-27-conversation-durable-p4-4.md)
now records randomized oracle/fault/crash coverage and measured full-fold/cache
Current results. The
[2026-12-10 acceptance boundary](conversation-durable-store-phase4-plan.md#2026-12-10-acceptance-boundary)
records #715 as the Functional Internal Canonical Durable Store integration,
including the opt-in 65,537-admission bounded read/reopen/replay fixture.
Optimized Current Serving remains HOLD: state-heavy fresh-process latency
exceeds the unchanged gate and the full screen is incomplete. This does not
close full P4-5. The public API separately integrated through #732; deployment
and release remain gated, with no activation against existing data.
Its concrete [P4-0 physical contract](conversation-durable-physical-contract.md)
and optional three-DBI manifest delta have a private P4-1 implementation, not a
deployed schema or complete installed API; the full profile remains Planned.
Review and qualify
each slice before advertising the complete profile. The revised
[AMCE envelope](conversation-event-contract.md#42-event-codec-v1-phase-2-review-contract)
supports independently versioned payloads, bounded default/extended consumer
profiles and lossless unsupported-data retention. Retention does not establish
canonical semantic admission, and a frame/header read is not a validated event.

Required gates **when this chat profile is selected** (full profile still `Planned`;
implemented values/codec/reference backend do not prove importer/durable recovery behavior):

| Capability | Required surface / profile delta | Required evidence | Owner |
| --- | --- | --- | --- |
| Stable Conversation/Entry identity | Domain-qualified local numeric values, exact Entry revisions and existing AMXR external refs; no legacy ID conversion | Namespace/parent collisions, typed keys, no-rebinding, source-reference remap/reopen | `identity-policy.md`, `conversation-event-contract.md` |
| Canonical message/change history | Domain store for messages, edits/deletes/restores, actors/roles and explicit reply/thread links; not a second knowledge store | Exact history, current fold, source/observed-time distinction, unresolved parents, textless content | `conversation-event-contract.md`, `canonical-content-storage-roadmap.md` |
| Idempotent bounded import/read | Explicit event key/revision recipe, conflict/NoChange, stable-frontier pagination and source anchors for later KnowledgeUnits | Identical replay versus conflicting duplicate, byte/record/depth/fanout limits, wrong-scope/access/frontier rejection | `conversation-event-contract.md`, `artifact-provenance-roadmap.md` |
| Numeric MDBX persistence | Reviewed event-specific mapping/history/index delta in the physical manifest; reuse backend context/transactions, not document IDs | Atomic history/mapping/dedupe/order, rollback/no-reuse, prefix isolation, fresh-process reopen and crash/recovery | `mdbx-containers-extension-tz.md`, `storage-backend-integration-roadmap.md` |
| First consumer vertical slice | Normalized chat/session import through durable store to bounded exact-source history reads | Replay, change, reopen and recover without graph or embedder; unchanged default/legacy profile tests | `conversation-event-contract.md` |

These gates are additive to this selected profile's storage/access/identity
prerequisites, not to every M0 installation. Exact source references prepare
the existing provenance/publication bridge; they do not claim that its event
frontier or derived admission already works. No new public wire/schema is
frozen by this table, and no implementation is authorized by a roadmap edit.

Automatic relation extraction, semantic graph reasoning, multi-aspect
embeddings, intelligent dialogue compaction, arbitrary episode reconstruction,
GraphRAG and general bi-temporal logic remain later M2/M2+ work. The R1
slice above requires valid-time and as-known decisions independently of
the conversation journal. The core journal and
later technical provenance must work without a graph backend. The separate
Phase 2 draft includes typed tool-call/result observations; future
Patch/Compaction schemas remain reserved and their illustrative artifact-only
fixtures prove no typed support or derived publication. Execution remains
outside the library.

### M1a - Hybrid Retrieval

Goal: add optional dense retrieval and hybrid fusion on top of the M0 document
memory.

Required capabilities:

| Capability | Required API | Required DBI | Required tests | Deferred dependencies | Owner |
|---|---|---|---|---|---|
| Embedder registration | `IEmbedder` / profile validation | none | fail-fast when dense requested without embedder | bundled model runtime | `embedding.md` |
| Exact vector baseline | `IEmbeddingStore`, exact vector index | `embedding_meta`, `embedding_vectors` | recall parity with in-memory exact baseline | ANN/HNSW | `optimization-roadmap.md` |
| Hybrid fusion | `HybridRetriever`, RRF | none | hybrid Recall@10 gate vs lexical baseline | learned fusion | `knowledge-base-roadmap.md` |
| Optional text-only external vector adapter | derived projection adapter with canonical-hit hydration | none in canonical MDBX manifest | stale revision, delete propagation and quality/latency comparison against library-owned baseline | non-text/media sources | `artifact-provenance-roadmap.md` |
| Benchmark harness | eval runner fixture schema | none | reproducible warm/cold run JSON | external comparisons | `build-and-test.md` |

`BasicLexicalRag()` is the default factory. `BasicHybridRag(IEmbedder&)` or an
equivalent explicit opt-in is required for dense vectors.

An optional M1a compact-vector preview may add a descriptor-bound FP32-free
scorer (for example INT8, LSQ, TQ or another validated format) without making
FP32 mandatory or changing M0. Its release gate is separate from the research
closure: codec quality/native parity, persisted bytes, reopen/update/crash
behavior, stale/access admission and rollback must all be demonstrated. The
historical THQ/R4/compact-code studies are research evidence; they do not
select a production default by themselves. See
[`derived-representations-and-codecs.md`](derived-representations-and-codecs.md).

### M1b - Structured Knowledge

Goal: add curated knowledge objects and single-axis temporal validity without
requiring the runtime maintenance system.

Required capabilities:

| Capability | Required API | Required DBI | Required tests | Deferred dependencies | Owner |
|---|---|---|---|---|---|
| QA units | `QAPayload`, QA retriever | `qa_payloads` | lookup, no-answer, citation fidelity | frequency ranking | `knowledge-units-roadmap.md` |
| Fact units | `FactPayload`, fact retriever | `fact_payloads` | fact lookup, supersedence | bi-temporal history | `knowledge-units-roadmap.md` |
| Operational components | `IComponentStore` | `unit_components` with physical key `(ComponentKind, UnitId)` | multiple components per unit, tag scan, stable type ids | separate typed DBIs if needed | `knowledge-base-roadmap.md`, `mdbx-containers-extension-tz.md` |
| Full source refs | `ISourceRefStore` | `source_refs` | detail citation lookup | source reverse lookup | `knowledge-base-roadmap.md` |
| Single-axis temporal validity | `TemporalComponent` | `temporal_unit_index` | valid-at lookup, stale fact exclusion | AM-13 bi-temporal | `memory-lifecycle-governance-roadmap.md` |
| Knowledge activation metadata | `ActivationMetadataComponent` or equivalent payload fields | existing `metadata_filters`, `graph_edges_by_*`, `unit_projections` | domain/intent/playbook activation fixtures | learned planner | `knowledge-activation-roadmap.md` |
| Durable global identity (optional) | `GlobalKnowledgeUnitId`, `KnowledgeUnitRef`, identity-scheme declaration | `global_unit_id_to_local_id` profile delta | import/export binding and incompatible-scheme rejection | cross-workspace federation | `knowledge-units-roadmap.md`, `dbi-manifest.yaml` |
| Common blob digest value contract | algorithm-tagged `BlobDigest` equality/encoding | none; value type only | digest round-trip and cross-adapter fingerprint fixtures | catalog/blob-store operations | `artifact-provenance-roadmap.md`, `translation-adapters-roadmap.md` |
| Persisted translation projection (optional) | adapter-owned `TranslationPolicy`, `TranslatedCanonical` projection and provenance | existing `unit_projections` | original citation, adapter fingerprint drift, deterministic fake translator | query routing/pivoting | `translation-adapters-roadmap.md` |
| Canonical text content and editing foundation | `ICanonicalContentStore`, `ICanonicalContentEditor`, read/materialize/edit, `ContentChangeSet` | profile-selected body/content-block stores; any MDBX DBI delta must be owned by the physical TZ | canonical normalized UTF-8 document body, stable block identity, structured/Markdown materialization, random section/segment reads, optimistic edit, stale-edit conflict, COW generation, targeted invalidation foundation | PDF/media adapters, non-text artifact-retention implementation, dictionary trainer | `canonical-content-storage-roadmap.md` |

M1b may add domain maps and playbooks as `KnowledgeUnitKind` values, but they
must be canonical, versioned objects that cite evidence; they are not just
chunks from source documents.

An optional M1b Linked Knowledge preview profile may stage durable
`Note`/`Summary`/`Playbook` authoring, revision-qualified multi-input
derivation, typed Relation publication, reverse lookup and bounded evidence
drill-down without claiming the rest of M1b complete. Its conformance gates are
owned by [`linked-derived-knowledge.md`](linked-derived-knowledge.md). M0 does
not acquire a graph, hierarchy or LLM dependency, and MemWalker/RAPTOR-style
construction and routing remain later research until benchmark-gated.

The canonical-content contract is shared across domain forms, but this M1b row
covers only the normalized-text `Document` vertical slice. Conversation /
`SessionEventStream` starts with the separately planned opt-in Conversation
Core above; advanced conversation memory remains M2/M2+. This does not expand
the M1b document row. Perspective/epistemic-rich `AgentMemory` integration remains
governed by the later M2/A-lane milestones. M1b retention semantics and reprocessing-frontier
types are part of the contract; non-text artifact retention and adapters are
implementation work deferred to the artifact/multimodal profile.

### M1c - Runtime Maintenance

Goal: add bounded background work after identity, projections, and core indexes
are stable.

Required capabilities:

| Capability | Required API | Required DBI | Required tests | Deferred dependencies | Owner |
|---|---|---|---|---|---|
| Persistent task queue | `TaskQueue`, `JobRecord`, `TableSequence` | runtime queue DBIs from TZ | lease, cancel, priority, restart, abort | multi-node queue | `runtime-services-roadmap.md` |
| Async indexer | `IAsyncIndexer` | queue + affected indexes | bounded batch size, crash recovery | unbounded rebuild | `runtime-services-roadmap.md` |
| Basic compaction | `CompactionWorker` | queue + `compaction_handoffs` | Decay/Dedupe/ArchiveCold crash safety | merge/summary promotion | `compaction-roadmap.md` |
| Usage range indexes | decay/cooldown query contracts | `usage_by_last_access`, `usage_by_cooldown` | bounded range scans | learned decay | `policies-roadmap.md` |
| Operational limits | write transaction policy | none | max batch, max txn time, backpressure | multi-env sharding | `mdbx-containers-extension-tz.md` |

Operational limits are part of the M1c contract, not tuning notes. The runtime
must define maximum records per write transaction, maximum encoded batch bytes,
maximum foreground write transaction duration, maximum read transaction
lifetime, incremental reindex page size, compaction priority/backpressure
rules, and map growth policy. No M1c job may perform an unbounded full-index
rebuild inside one transaction.

### M2 - Advanced Profiles

Goal: broaden from the stable M1 substrate to advanced memory systems.

M2 may include graph expansion, speaker-aware chat, compiled wiki, query-time
multilingual routing/pivoting and evaluation, richer context planning, CLI, migration tools, ANN backends,
advanced mutation policies, artifact provenance profiles, and profile-specific
golden datasets. An artifact provenance profile adds stable Source/Revision
identity, source/artifact retention policy, canonical normalized representations,
typed evidence locators and segment-to-Chunk materialization. It is optional for M2, but a
public non-text source connector must not bypass this contract.

Advanced speaker-aware retrieval and episode reasoning remain here; the early
Conversation Core exception covers only qualified canonical history/import and
bounded reading, not those advanced capabilities.

Graph expansion may enter M2 only after its Relation-owned graph substrate
passes atomic two-orientation write/reopen, endpoint remap, edge/global-ID
mismatch rejection, immutable-edge-patch rejection, replacement through a new
Relation plus supersede lineage, and lifecycle/provenance round-trip fixtures.
Packed adjacency remains an M2+ rebuildable optimization, not this substrate's
source of truth.

M2 retrieval engineering may add projection-exact fallback routes,
`CandidateSet` filter pushdown, physical I/O budgets/tracing, tiered encoded
rerank, compressed lexical posting segments with conservative dynamic pruning,
and immutable derived-vector blob deduplication. These are benchmark-gated
optimisations over the canonical M1 storage contracts, not alternate sources of
truth.

Structured SQL/AI retrieval is an optional M2+ route, not an M0/M1 dependency.
Its `structured-data-retrieval-roadmap.md` ladder must first establish typed
read-frontier contracts and bounded relational execution; SQLite and PostgreSQL
are adapters, and provider/runtime integrations remain optional.

### M2+ - Research / Optional

Beyond the required R1 decision profile, general bi-temporal storage,
abstraction graphs, causal relations, automatic entity resolution,
the optional `TemporalContextGraphMemory` profile, logical sync adoption, late
interaction, learned sparse backends, and advanced binary document encoders
live here until they receive DBI budget rows, acceptance tests, and explicit
profile owners. The temporal-context-graph lane must also pass the Graphiti
comparison parity/evidence suite defined in
`memory-lifecycle-governance-roadmap.md`; Graphiti remains an external
benchmark, not a dependency.

M2+ physical-profile experiments include time-partitioned temporal segments,
packed graph adjacency, hierarchical episode blocks, and multi-vector
`VectorSetProjection` retrieval. Their code work follows only after the shared
candidate/I/O contracts and profile-specific baselines exist.

## Orthogonal A-Lane: Agent Runtime Integration

The A-lane is optional readiness for ADELIA-like cognitive runtimes. It does
not change M0/M1/M2 scope and is not required by ordinary RAG or document
memory profiles.

| Lane | Name | Scope | Prerequisites |
|---|---|---|---|
| A0 | Adapter prototype | `Custom` units, typed metadata, neutral runtime refs, example adapter | M0 raw/resource/projection substrate |
| A1 | Cognitive trace contracts | runtime origin, causal, perspective, epistemic components, sequence filters | M1b components, FullSourceRefs, graph substrate, DurableGlobalIdentity and identity-scheme validation; M2+ for bi-temporal |
| A2 | Task, Decision and Procedure | formal payloads, procedure activation, capability refs, outcome stats | M1b + activation metadata; M1c for background validation jobs |
| A3 | Partition and reconciliation | replica stamps, import/export, semantic conflicts, merge tests, local-ID remap/collision and identity-scheme rejection tests | M1b DurableGlobalIdentity and identity-scheme validation; M2/M2+ lifecycle governance |
| A4 | Plasticity support | procedure mining, topology mutation evidence, introspection snapshots, rollback records | external runtime policy; memory stores evidence only |

ADELIA integration is a reference adapter, not a core dependency. Core stores
durable cognitive records; the external runtime owns live cognition,
scheduling, authority and execution.

### Early Opt-in Runtime Core (proposed 2026-12-10)

The [Runtime R0 proposal](early-runtime-core.md#dependency-dag-and-release-profiles)
defines a separate development path for neutral immutable records, expected-head
CAS, atomic batches and bounded exact/frontier reads. Binary, scoped identity
and digest primitives suffice to start a reference conformance implementation.
It does not depend on Conversation Core, BM25, ANN, graph, bi-temporal reasoning,
or the full A-lane. A0/A1/A2/W0's original projections and runtime-readiness
claims retain their own prerequisites. Raw Markdown and Normalized-First
release profiles retain their existing scope. A production physical profile
or release requires independent acceptance; no implementation is claimed here.

## Cross-Cutting Invariants

- One logical corpus may expose many domain views. Do not split physical
  storage by topic unless a technical isolation requirement exists.
- `KnowledgeUnitKey` is immutable. Updates that touch identity fields create a
  new unit and supersede the old one.
- Dense retrieval is optional. Profiles requesting dense retrieval fail fast if
  no embedder/vector backend is registered.
- Bi-temporal semantics are not M1. M1 temporal validity has one authoritative
  validity axis.
- Background jobs are bounded. No M1 path may rebuild an unbounded index in one
  write transaction.
- Derived search/vector/graph indexes are rebuildable from canonical storage.
- Strict filters may exclude results only for safety or tenancy: scope, access,
  status, language, jurisdiction, trust threshold. They use the deny-by-default
  `AccessPolicy` enforcement contract in `policies-roadmap.md` before candidate
  creation and again before context materialization. Domain, role, stage, topic,
  platform, and audience are soft routing signals by default.

## Reproducible Benchmark Contract

Any ship-it latency/quality claim must publish a JSON report plus a dataset
manifest/hash, hardware snapshot, compiler and build flags, cold/warm cache
procedure, query mix, index state, top-k, concurrency, lexical/dense/hybrid
mode, embedding-generation inclusion policy, filter mix, median/p95/p99,
peak RSS/map size, and write-amplification counters where writes are measured.
Cross-project comparisons, including TencentDB-Agent-Memory, Graphiti/Zep or
Mem0-style systems, require a compatibility matrix that states which workloads
and guarantees are actually comparable.

Every comparative run additionally stores a `ComparisonParityManifest`:

```cpp
struct ComparisonParityManifest {
    std::string corpus_digest;
    std::string relevance_qrels_digest;
    std::string chunking_configuration_digest;
    std::string tokenizer_configuration_digest;
    std::string embedding_artifact_id;
    std::string adapter_or_engine_version;
    std::size_t candidate_depth = 0;
    std::size_t final_limit = 0;
    std::string filter_policy_id;
    std::string cache_state;       // cold | warm | declared mixed procedure
    bool embedding_generation_included = false;
};
```

The own MDBX engine is the primary implementation under test. A text-only
Qdrant adapter is allowed as an early compatibility and comparison baseline,
never as the source of truth for artifacts or provenance. Benchmark suites use
the same corpus/chunking/embedding/filter contract for both engines; they record
adapter overhead separately. Retrieval quality starts with BEIR-compatible
text tasks and a maintained local provenance fixture. Multilingual claims add
MIRACL language slices. Long-horizon memory, multimodal evidence and lifecycle
claims are reported as separate workload families rather than folded into an
incomparable vector-search score.

## Document Status Registry

| Guide | Status | Notes |
|---|---|---|
| `milestones.md` | Normative | Scope and ship-it conflict resolver |
| `architecture.md` | Normative, except duplicated milestone summaries | High-level boundaries |
| `memory-stacks-roadmap.md` | Normative for profiles and ADRs; milestone split delegated here | Capability model |
| `knowledge-base-roadmap.md` | Normative for retrieval/store contracts | Must follow this file for M0/M1 scope |
| `artifact-provenance-roadmap.md` | Normative for M2 artifact profiles | Required before public non-text connectors; defines a narrow M1a text-only derived-index exception |
| `canonical-content-storage-roadmap.md` | Normative design contract; implementation staged by this file | Domain-specific canonical content, stable blocks, read/materialize/edit and physical encoding generations |
| `storage-backend-integration-roadmap.md` | Normative architecture contract; implementation staged by this file | Backend context/lifecycle ownership, shared connections, transaction boundaries and semantic conformance |
| `knowledge-activation-roadmap.md` | Normative for activation/planning concepts; implementation staged by this file | Domain maps, playbooks, soft routing |
| `agent-runtime-integration-roadmap.md` | Proposal / A-lane | Cognitive runtime integration without core execution |
| `mdbx-containers-extension-tz.md` | Normative for physical DBI manifest and upstream primitive contracts | Must track exact upstream compatibility snapshots |
| `memory-lifecycle-governance-roadmap.md` | Required R1 slice above; otherwise proposal / M2+ | No promotion of general AM-13..AM-24 to M1 scope |
| `evaluation-roadmap.md` | Normative | Evidence required for retrieval and index claims; no mandatory runtime dependency |
| `index-lifecycle-roadmap.md` | Proposal | Generation, publication, tombstone, rebuild, and crash contracts for derived indexes |
| `source-trust-roadmap.md` | Normative | Provenance and trust propagation for raw and derived memory |
| `retrieval-explainability-roadmap.md` | Proposal | Optional diagnostic records; not on the fast path by default |
| `retrieval-roadmap-coverage.md` | Informational | Conservative audit of implementation versus contract versus roadmap status |
| `structured-data-retrieval-roadmap.md` | Roadmap only | Optional SQL/AI route; no core SQL engine or LLM dependency |
| `memory-architectures-roadmap.md` | Informational | External architecture mapping |
| `usage-memory-models.md` | Informational | Usage guidance and examples |
| `advanced-binary-techniques-roadmap.md` | Experiment / M3 research | Not M0/M1/M2 ship-it scope |
