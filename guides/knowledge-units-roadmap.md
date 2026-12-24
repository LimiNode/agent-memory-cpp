# knowledge-units-roadmap.md

Cross-cutting identity categories, external namespace issuance and standalone
AMXR encoding are owned by [identity policy](identity-policy.md). This guide
retains KnowledgeUnit occurrence/content-key, ScopeId, source binding and
recipe-version semantics. The new reference does not replace KnowledgeUnitId,
select a canonical revision, alter recipe v0/v1/v2 or silently normalize existing
ScopeId bytes. Broader typed metadata and portable store profiles remain separate.

Спецификация per-kind payload-компонентов и lifecycle FSM для подсистемы памяти `agent-memory-cpp`. Документ конкретизирует компонентную модель, описанную в `guides/memory-stacks-roadmap.md` (ADR-001), и согласована с retrieval-флоу в `guides/knowledge-base-roadmap.md`.

> В будущем планируется переименование файла в `knowledge-payloads-roadmap.md` после завершения всех изменений; текущее имя сохранено для совместимости cross-references.

> C++17 compliance: кодовые сниппеты используют явные конструкторы вместо designated initializers, `const std::vector<T>&` вместо `std::span`, builder-методы где уместно. Компилируемые примеры — в `examples/` (отдельная задача).

## 1. Purpose

Этот документ описывает:

- `KnowledgeUnitKind` (canonical enum) и kind → payload mapping (какой kind использует какой payload).
- Per-kind правила генерации `primary_text` и `SearchProjection`.
- `SourceRef` contract и migration mapping.
- Generic raw document import: как `.md`, `.txt`, extracted `.pdf`,
  transcripts and logs становятся searchable units без предварительной
  curated-card конвертации.
- `KnowledgeUnitId` monotonic-uint64 scheme (opaque, никогда не reused; content-addressing через отдельный `KnowledgeUnitKey`).
- Lifecycle FSM (4 durable states: Active / Superseded / Deprecated / Erased) и anti-loop подсвинок через `UsageStatsComponent.cooldown_until_ms`.
- Manifest integration через `DerivedRecordKind`.
- Storage pattern: per-component DBI allocation и capability-aware DBI creation.
- Migration plan от старого монолитного `KnowledgeUnit` к новой envelope + components модели.

Cross-references:

- `guides/memory-stacks-roadmap.md` — ADR-001 (envelope + components), `MemoryProfileSpec`, `MemoryStack`, physical manifest ownership, maturity levels.
- `guides/knowledge-base-roadmap.md` — envelope shape, retrieval flow, decay-aware scoring, evaluation pipeline.
- `guides/lexical-search-roadmap.md` — BM25F по `SearchProjection`s, field-weighted indexing.
- `guides/optimization-roadmap.md` — vector/binary storage, multi-projection embeddings.

Non-goals: BM25F scoring internals, embedding model адаптеры, compaction job types (см. `compaction-roadmap.md`, future).

## 2. KnowledgeUnitKind (canonical enum)

Канонический enum фиксирован в `memory-stacks-roadmap.md` (см. ADR-001, ADR-004) и используется в `KnowledgeUnitEnvelope.kind` как дискриминатор per-kind semantics. Изменение значений или имён — breaking change.

```cpp
enum class KnowledgeUnitKind : uint16_t {
    Chunk = 0,
    QAPair = 1,
    Fact = 2,
    Event = 3,
    Entity = 4,
    Relation = 5,
    Summary = 6,
    CompiledArticle = 7,
    ConversationEpisode = 8,
    Note = 9,
    Task = 10,
    Decision = 11,
    Custom = 12,      // escape hatch через metadata_typed["payload"]
    Playbook = 13,
    DomainMap = 14,
    CapabilityMap = 15,
    Procedure = 16,
    // NUM_KINDS = 17
};
```

Ссылка на `memory-stacks-roadmap.md` секцию 6.3 для размещения `kind` в envelope.

### 2.1. Kind → Payload mapping

Numeric kind values are append-only wire ids. `Custom = 12` is preserved even
though `Playbook`, `DomainMap`, `CapabilityMap` and `Procedure` are specified
later in the roadmap; stable ids are more important than grouping.

| Kind | Primary payload | Optional additional | Notes |
|---|---|---|---|
| Chunk | ChunkPayload | — | default kind для indexed retrieval |
| QAPair | QAPayload | — | short-circuit через QALookup slot |
| Fact | FactPayload | — | для temporal/bi-temporal knowledge |
| Event | (no specific payload) | Embedded в primary_text | lightweight, декларативный |
| Entity | (no specific payload) | Embedded в primary_text | name + type |
| Relation | Relation `KnowledgeUnit` plus exactly one `GraphEdge` | Optional primary_text narration; the Relation occurrence owns lifecycle/provenance while its edge carries endpoints, kind and evidence | |
| Summary | (no specific payload) | Embedded в primary_text | компрессированное представление |
| CompiledArticle | CompiledArticlePayload | — | Karpathy-style wiki articles |
| ConversationEpisode | ConversationEpisodePayload | — | multi-utterance bundle |
| Note | (no specific payload) | Embedded в primary_text, `ResourceBodyStore` source | generic free-form / raw document entrypoint |
| Playbook | (no specific payload in M1b) | activation metadata + graph edges | procedure with triggers, prerequisites, steps, outputs |
| DomainMap | CompiledArticlePayload initially | graph edges + activation metadata | materialized domain view for context planning |
| CapabilityMap | (no specific payload in M1b) | activation metadata | compact registry of tools/playbook families |
| Task | immutable `TaskPayload` + `TaskStateComponent` | runtime origin + causal/perspective components | durable task memory, not scheduler |
| Decision | immutable `DecisionPayload` + `DecisionSelectionComponent` | alternatives + causal/evidence links | decision recall and causal why |
| Custom | metadata_typed["payload"] | — | escape hatch через JSON-like value |
| Procedure | ProcedurePayload component initially | activation metadata + outcome stats | learned/imported versioned procedure |

Примечание: для kinds без dedicated payload (Event, Entity, Summary, Note,
Playbook, CapabilityMap) основная информация содержится в
`envelope.primary_text`/`display_text`, activation metadata, graph edges and/or
operational components (`SpeakerComponent`, `TemporalComponent` и т.д.).
Dedicated `PlaybookPayload`, `DomainMapPayload` or `ActivationRules` DBIs are
not canonical until `mdbx-containers-extension-tz.md` adds explicit profile
deltas.

### 2.2. Runtime integration kinds

`Task`, `Decision` and `Procedure` are specified by
[`agent-runtime-integration-roadmap.md`](agent-runtime-integration-roadmap.md).
They store durable cognitive records and procedure knowledge; they do not
execute tasks, actions or procedures. Their first storage mapping is
`unit_components` with stable component tags (`TaskPayload`, `TaskState`,
`DecisionPayload`, `DecisionSelection`, `ProcedurePayload`) so no dedicated DBI
is added to the default profile.


Expectation/prediction semantics are an overlay on existing runtime and temporal
records; they do not add an `Expectation` `KnowledgeUnitKind`, a
`ProspectiveComponent` or a dedicated DBI. See
[`agent-runtime-integration-roadmap.md`](agent-runtime-integration-roadmap.md)
for asserted/derived expectations, append-only resolution, scenario overlays,
and the host-owned recurrence boundary.

Introspection snapshots, unresolved problems and reconciliation conflicts start
as `Custom` prototypes until their fields stabilize.

`Playbook`, `DomainMap` and `CapabilityMap` are specified by
[`knowledge-activation-roadmap.md`](knowledge-activation-roadmap.md). They are
canonical, versioned knowledge objects that cite evidence; they must not be
treated as ordinary source chunks.

### 2.3. Generic raw document units

Raw files do not have to arrive as curated cards. M0 import accepts UTF-8 text
resources such as `.md`, `.txt` and logs. It creates a minimal generic unit
when no stronger domain mapping is available:

- `kind = KnowledgeUnitKind::Note` for one document-level unit, or
  `kind = KnowledgeUnitKind::Chunk` when the importer materializes each chunk
  as a separate retrieval unit;
- `ResourceId` is allocated from a stable application-provided logical identity
  or a connector-owned locator registry; path/URI and content hash never form
  its identity. They belong to `SourceLocator` and `ResourceRevision`;
- `title` comes from metadata, H1, first meaningful heading, or filename;
- `trust_level` defaults to profile policy (`C`/`D`) unless supplied by source
  metadata;
- tags come from frontmatter/sidecar metadata when available;
- original language is detected when possible and stored on the payload or
  translation metadata;
- every imported raw `Note`/`Chunk` carries an inline `SourceRefSummary` back
  to the raw resource and byte/text range;
- `SearchProjection::Original` is generated from extracted text immediately;
- `SearchProjection::TranslatedCanonical` may be generated later when the
  `TranslationProjection` capability is enabled;
- curated Facts/QAPairs/Summaries may be derived later by compaction or
  application normalizers.

This is intentionally different from a curated card. A generic raw document
unit is searchable and citeable, but carries weaker semantics. It should not be
forced to pretend to be `Fact`, `QAPair`, `CompiledArticle` or any other
curated kind until an explicit normalizer/extractor produces those units.

Native PDF/DOCX/image/audio/video ingestion, OCR and ASR are not M0 text
fallbacks. They begin with the M2 artifact profile, which admits source/revision
and artifact provenance and emits typed evidence locators. The profile may
retain original bytes or intentionally promote a verified normalized
representation under an explicit retention policy. An application may import
externally extracted text into M0, but it must label it as derived text and
must not claim an original PDF/page/media citation that the M0 contract cannot
validate. See [`canonical-content-storage-roadmap.md`](canonical-content-storage-roadmap.md)
for the normalized-body and reprocessing-frontier contract.

## 3. Common Identity And SourceRef

### Common Durable Knowledge-Unit Identity

`GlobalKnowledgeUnitId` and `KnowledgeUnitRef` are common knowledge-layer
primitives. They are not owned by an ADELIA adapter or any other runtime lane:
provenance, lifecycle, activation, import/export and runtime integrations all
use the same contract when a profile enables durable cross-environment unit
identity.

```cpp
struct GlobalKnowledgeUnitId {
    std::array<std::uint8_t, 16> value;
};

struct KnowledgeUnitRef {
    GlobalKnowledgeUnitId global_id;
    std::optional<KnowledgeUnitId> local_id;
};

struct GlobalIdentityComponent {
    GlobalKnowledgeUnitId global_id;
};

struct KnowledgeUnitIdentityScheme {
    std::string scheme_id;
    std::uint32_t scheme_version = 1;
    std::string occurrence_id_derivation;
};
```

`GlobalKnowledgeUnitId` is occurrence identity, not a content hash. It may be
a random 128-bit id or a hash over immutable occurrence material such as
`(origin_replica, origin_sequence, provenance, nonce)`; content dedupe remains
the separate responsibility of `KnowledgeUnitKey` / `ContentHash`. The optional
`global_unit_id_to_local_id` profile delta maps it uniquely to
`(ScopeId, KnowledgeUnitId)` in one storage environment. A profile that does
not enable this mapping may use local `KnowledgeUnitId` handles, but must not
emit a durable `KnowledgeUnitRef` as locally resolvable. When a local id is
present, it must resolve to the same global id; import validates or creates the
mapping atomically with the unit and its provenance records.

`KnowledgeUnitIdentityScheme` is declared by every workspace/export manifest
that enables `DurableGlobalIdentity`. Import accepts only an identical scheme or
an explicit registered migration, and otherwise fails closed before it writes a
global-to-local binding. The first generic profile capability is independent of
the A-lane; ADELIA is one consumer of it, alongside provenance and ordinary
cross-environment import/export.

### SourceRef (M0 compatibility contract)

> **Artifact-aware extension.** The M0 text-only layout below remains the
> compact compatibility subset. Before any public source connector or
> non-text ingestion API is released, the normative source model is
> [`artifact-provenance-roadmap.md`](artifact-provenance-roadmap.md):
> `Source -> SourceRevision -> Artifact -> Representation -> Segment`, with
> typed `EvidenceAnchor` locators. `TextRange` maps to `TextLocator`; it is not
> a sufficient universal locator for pages, images, audio, video, slides or
> spreadsheets. `ResourceId` is the stable local identity of a changing logical
> source in one environment. Its local `ResourceRevision`/generation identifies
> the current indexed version. Artifact-aware profiles map this pair to durable
> `SourceId` and immutable `SourceRevisionId`; they do not redefine M0
> `ResourceId`.

`SourceRef` — first-class provenance для всех retrieval-eligible units. It is
required for Fact, QAPair, Relation, Event, every GraphNode available through
expansion, and every `Note`/`Chunk` imported from a `ResourceBodyStore` or
connector. It remains optional only for application-native units whose policy
explicitly records no external source.

В M0 contract разделяется на два слоя: `SourceRefSummary` (inline, ≤256 байт preview, всегда присутствует в envelope) и полная `SourceRef` (с `excerpt_text`, хранится в отдельной `source_refs` DBI, появляется в M1).

```cpp
struct TextRange {
    uint64_t byte_offset;
    uint64_t byte_length;
};

struct ResourceRevisionRef {
    ResourceId resource_id;
    uint64_t generation;
    ResourceBodyDigest body_digest;  // SHA-256 baseline over the full retained body
};

enum class SourceTextOrigin : uint8_t {
    OriginalText,
    DerivedExtraction
};

struct DerivedTextProvenance {
    std::string source_media_type;
    std::string extractor_id;
    std::string extractor_version;
    std::optional<std::string> upstream_locator;
};

enum class SourceReferenceMode : uint8_t {
    RevisionBoundQuote,
    LegacyPreviewOnly
};

struct SourceRefSummary {
    ResourceId resource_id;          // обязательно
    SourceReferenceMode reference_mode = SourceReferenceMode::RevisionBoundQuote;
    std::optional<ResourceRevisionRef> resource_revision;
    std::string uri;                 // обязательно (для citations)
    TextRange excerpt;
    std::array<uint8_t, 16> quote_hash;
    double confidence;               // [0.0, 1.0]
    SourceTextOrigin text_origin = SourceTextOrigin::OriginalText;
    std::optional<KnowledgeUnitRef> anchor_unit;    // durable parent-unit binding
    std::optional<uint64_t> observed_at_ms;
    std::string preview;             // inline excerpt, ≤256 байт
};

struct SourceRef {
    SourceRefId id;
    SourceRefSummary summary;        // обязательно: ссылка на inline summary
    std::string excerpt_text;        // полный текст цитаты (verbatim UTF-8)
    std::array<uint8_t, 32> excerpt_hash; // SHA-256(excerpt_text UTF-8)
    std::optional<DerivedTextProvenance> derived_text_provenance;
    std::vector<EvidenceAnchorId> evidence_anchor_ids;
};

struct CitationHandle {
    SourceRefSummary summary;
    std::optional<SourceRefId> full_source_ref_id;
    std::vector<EvidenceAnchorId> evidence_anchor_ids;
};
```

### 3.1. Required Fields And Invariants

`SourceReferenceMode` is a canonical wire field and must be serialized with
the summary:

| Mode | `resource_revision` | `excerpt` | `quote_hash` | Write policy |
| --- | --- | --- | --- | --- |
| `RevisionBoundQuote` | Required; resource ID and digest must validate | Non-empty range | First 16 raw bytes of SHA-256 over UTF-8 `preview` | Default for all new citation writes |
| `LegacyPreviewOnly` | Absent | `offset == 0` and `length == 0` | All zero bytes | Only explicit compatibility import; never emitted by new importers |

- `resource_revision` is required for every newly imported quote-based summary.
  Its resource id must equal `resource_id`, and its generation/body digest must
  identify the retained body revision from which `excerpt` was measured. A
  legacy migration may leave it absent only for an explicitly `preview-only`
  citation; such a citation cannot re-read or materialize its original range.
- `DerivedExtraction` requires `DerivedTextProvenance` during ingestion and on
  a full reference when one is materialized. It is rendered as derived text and never as a direct
  original PDF, image, audio or video quotation.

**Canonical quote-hash rule:** for `RevisionBoundQuote`,
`SourceRefSummary::quote_hash` is exactly the first 16 raw bytes of SHA-256
over the UTF-8 `preview`. It is neither hex text nor a hash of an arbitrary
excerpt prefix. `LegacyPreviewOnly` has an all-zero `quote_hash`, because it is
not a quote. `SourceRef::excerpt_hash` is the full 32 raw bytes of SHA-256 over
the exact UTF-8 `excerpt_text`. The two fields serve different purposes and are
never substituted for one another. This rule supersedes older SHA-1/hex wording
in legacy migration notes.

- `resource_id` — обязателен для reverse lookup по ресурсу.
- `uri` — обязателен для citation fidelity (`preview + uri` = stable short citation; `excerpt_text + uri` = stable full citation).
- `quote_hash` follows the mode-specific canonical rule above. `excerpt_hash` is required in every materialized full reference and covers the exact full excerpt.
- `preview` (≤256 байт) — обязателен в summary; используется в UI, short citations, projection и не требует обращения к `source_refs` DBI.
- Imported raw `Note`/`Chunk` units must have at least one inline summary. A
  `ContextBuilder` must reject such a raw block when its required summary is
  absent, or emit it only with the explicit `provenance-incomplete` label under
  a caller-selected diagnostic policy; it must not present the block as cited
  source material.
- `id` and `evidence_anchor_ids` are optional only for M0 compatibility. In an
  artifact-aware full reference, `SourceRefId` is durable and every listed
  `EvidenceAnchorId` resolves through the artifact catalog without rewriting its
  source/revision/locator coordinates.
- `CitationHandle` is the retrieval/context transport form. M0 carries the
  inline summary only. M1 carries `full_source_ref_id` when the detail exists.
  Artifact-aware profiles copy only the durable anchor ids already bound by
  that full reference. A handle must not synthesize an anchor or bind a summary
  to a different source revision.

### 3.2. Storage

**M0 (без `source_refs` DBI):**
- В envelope: `vector<SourceRefSummary>`, **максимум 3 summary на unit** (budget: ≤3 × ~256 байт ≈ 768 байт на envelope).
- Полные цитаты не хранятся; `preview` используется как для UI, так и для BM25F indexing (через search projection).

The envelope budget permits up to three summaries in the general roadmap
contract. The current narrow M0 `IKnowledgeUnitStore` admission is stricter:
`create_or_get_unit` and `upsert` require exactly one non-empty,
revision-bound summary. Legacy preview-only and multi-source requests are
reserved for a future migration/import contract and are rejected by this
store.

**M1 (добавление `source_refs` DBI):**
- В envelope остаётся `vector<SourceRefSummary>` (≤3).
- Полные `SourceRef` с `excerpt_text` хранятся в отдельной `source_refs` DBI (key = `KnowledgeUnitId` → `vector<SourceRef>`).
- Public create/update path: `CreateUnitRequest::full_source_refs` /
  `MutableUnitPatch::full_source_refs` writes full refs
  atomically with the unit when `enable_full_source_refs=true`. Migration/admin
  tools may also call `SourceRefStore::replace_for_unit(unit_id, refs, txn)`;
  this API replaces the entire vector for that unit and must be used in the
  same transaction as envelope summary updates when both change.
- Reverse lookup по `resource_id` строится через `metadata_filters` (DBI) — см. canonical physical manifest `mdbx-containers-extension-tz.md` §5.5.
- При необходимости быстрого reverse lookup добавляется отдельный DBI
  `source_refs_by_resource` (опциональный +1 profile delta; см.
  `mdbx-containers-extension-tz.md` §5.5.1).

Пример создания envelope с inline summary (M0):

```cpp
SourceRefSummary summary;
summary.resource_id = imported_resource.resource_id;  // allocated by IResourceImporter
summary.resource_revision = ResourceRevisionRef{
    summary.resource_id,
    /*generation=*/7,
    /*body_digest=*/ResourceBodyDigest{/*algorithm=*/ResourceBodyDigestAlgorithm::Sha256,
                                       /*bytes=*/sha256_of_retained_body}
};
summary.uri = "https://docs.example.com/spec#section-3";
summary.excerpt = TextRange{/*byte_offset=*/1024, /*byte_length=*/512};
summary.preview = "first ~256 bytes of the excerpt...";
summary.quote_hash = compute_quote_hash(summary.preview);
summary.confidence = 0.92;

KnowledgeUnitEnvelopeBuilder env_builder;
// id is assigned by storage inside the create_or_get transaction
env_builder.set_kind(KnowledgeUnitKind::Fact);
env_builder.set_scope(ScopeId::global());
env_builder.add_source_summary(summary);  // inline, ≤3 на unit
auto env = env_builder.build();
```

## 4. KnowledgeUnitId (monotonic scheme) и KnowledgeUnitKey

`KnowledgeUnitId` — opaque strong-typedef wrapper над `uint64_t`. Используется исключительно как **primary key** для storage layer и для cross-reference между units (anchor, supersedes, derived_from). Аллоцируется **монотонно**, **никогда не reused** после erase.

The envelope's singular optional `derived_from` is the narrow compatibility
form for one immediate parent. It is not the multi-input derivation contract.
Summaries, compiled articles and other aggregate outputs bind all exact input
revisions through Relation-owned derivation records and full provenance, as
reconciled in [`linked-derived-knowledge.md`](linked-derived-knowledge.md).
Do not widen every envelope with an unbounded ancestry vector.

Content-addressing (дедупликация, миграция, idempotent upsert) выполняется через **отдельный** `KnowledgeUnitKey` (kind + scope + `ContentHash`). Это разделяет два разных понятия:

- **ID** = local storage/occurrence handle inside one storage environment; an opaque handle for map keys, cross-references and supersedence chains. It is never reused after erase. Monotonic uint64_t.
- **Key** = content-addressing handle, детерминированно вычисляется из payload. Один и тот же content → один и тот же key. Используется для dedupe (две записи одного контента), миграции и bulk import.

`KnowledgeUnitKey` is immutable for an existing `KnowledgeUnitId`: changing
`kind`, `scope` or content hash creates a new unit id and records
supersede/merge lineage instead of mutating the old id. Mutable updates may
change envelope metadata, lifecycle, summaries, components and projections, but
must preserve the original content-addressing key.

```cpp
class KnowledgeUnitId {
    uint64_t m_value;
public:
    uint64_t value() const noexcept;

    bool operator==(const KnowledgeUnitId& rhs) const noexcept {
        return m_value == rhs.m_value;
    }
    bool operator!=(const KnowledgeUnitId& rhs) const noexcept {
        return !(*this == rhs);
    }
    bool operator<(const KnowledgeUnitId& rhs) const noexcept {
        return m_value < rhs.m_value;
    }
};

class ContentHash {
    std::array<uint8_t, 16> m_bytes;
public:
    // NB: псевдокод; реальная имплементация принимает ByteView или const std::vector<uint8_t>&
    static ContentHash compute(const std::vector<uint8_t>& bytes);

    std::array<uint8_t, 16> bytes() const noexcept;

    bool operator==(const ContentHash& rhs) const noexcept {
        return m_bytes == rhs.m_bytes;
    }
    bool operator!=(const ContentHash& rhs) const noexcept {
        return !(*this == rhs);
    }
    bool operator<(const ContentHash& rhs) const noexcept {
        return m_bytes < rhs.m_bytes;  // lexicographic compare of std::array
    }
};

class KnowledgeUnitKey {
    KnowledgeUnitKind m_kind;
    ScopeId m_scope;
    ContentHash m_content_hash;
public:
    bool operator==(const KnowledgeUnitKey& rhs) const noexcept {
        return m_kind == rhs.m_kind &&
               m_scope == rhs.m_scope &&
               m_content_hash == rhs.m_content_hash;
    }
    bool operator!=(const KnowledgeUnitKey& rhs) const noexcept {
        return !(*this == rhs);
    }
    bool operator<(const KnowledgeUnitKey& rhs) const noexcept {
        return std::tie(m_kind, m_scope, m_content_hash) <
               std::tie(rhs.m_kind, rhs.m_scope, rhs.m_content_hash);
    }
};
```

`ContentHash` stored in `KnowledgeUnitEnvelope` is computed with a versioned,
kind-specific `ContentHashRecipeVersion`. Recipe input is canonical bytes, not
the current physical file path or importer-local location:

- `Chunk`: `ResourceBody` digest, chunk span/offset identity and normalized
  chunk text digest. If raw body storage is external, the stable body digest
  participates in identity; transient source path does not. The narrow M0
  implementation below is a bounded exception to this broader recipe: it
  hashes the `primary_text` bytes supplied by the caller and does not perform
  Unicode, whitespace, or line-ending normalization.
- `QAPair`: normalized question/answer payload fields and declared identity
  metadata.
- `Fact`: canonical subject/predicate/object/time identity.
- `ConversationEpisode`, `CompiledArticle`, `Note`, `Playbook`, `DomainMap`,
  `CapabilityMap`, `Procedure`: canonical payload text or a stable
  `ResourceBody` digest for large bodies. File path and domain membership are
  not identity fields.
- `Task`, `Decision`: stable task/decision identity metadata, runtime origin
  and declared payload digest; mutable status/outcome fields are not identity.
- `Event`, `Entity`, `Summary`, `Custom`: canonical primary text plus declared
  identity metadata/payload bytes.
- `Relation`: immutable endpoint occurrence identities, `EdgeKind`,
  `RelationClass`, declared payload/evidence digests and relation identity
  metadata. Its `GraphEdgeId` is the same 128-bit value as the Relation unit's
  `GlobalKnowledgeUnitId`; it is not a second allocation domain.

Changing recipe version without a migration preserving the old stored hash
creates a new `KnowledgeUnitId` plus supersede/merge lineage.

The normative computation entrypoint is:

```cpp
struct ContentHashResult {
    ContentHash hash;
    uint16_t recipe_version;
};

struct CanonicalIdentityInput {
    KnowledgeUnitKind kind;
    ScopeId scope;
    std::optional<ResourceDigest> resource_body_digest;
    std::optional<ChunkSpan> chunk_span;
    std::optional<ContentDigest> normalized_chunk_text_digest;
    std::optional<QAPairIdentity> qa_pair;
    std::optional<FactIdentity> fact;
    std::optional<TextBodyIdentity> text_body;
    std::optional<DeclaredMetadataIdentity> declared_metadata;
};

ContentHashResult compute_content_hash(
    KnowledgeUnitKind kind,
    const CanonicalIdentityInput& input);
```

`compute_content_hash` owns the algorithm/domain prefix, field order,
normalization and truncation rule. `kind` argument and `input.kind` MUST match.
Current recipe: encode `agent-memory.content-hash.v1`, `kind`, `scope`, then
recipe-defined identity fields; compute SHA-256 over those canonical bytes;
store the first 16 bytes as `ContentHash`. Legacy
`<kind>:<scope>:<sha256(content)>` databases migrate by decoding the 32-byte
SHA-256 from the old id, keeping the leftmost 16 bytes as `ContentHash`, and
writing `content_hash_recipe_version = 0` before any v1 re-hash migration.

Canonical wire grammar v1:

```text
stream        = domain kind scope fields
domain        = u16be byte_len + UTF-8 bytes "agent-memory.content-hash.v1"
kind          = u16be stable KnowledgeUnitKind value
scope         = u32be byte_len + normalized UTF-8 bytes
fields        = every field tag from the per-kind table, exactly once,
                strictly in the table order
field         = u16be field_tag + u8 presence + u32be byte_len + payload?
presence      = 0 absent, 1 present-empty, 2 present-non-empty
integer       = fixed-width big-endian two's-complement or unsigned
timestamp     = i64be milliseconds since Unix epoch
digest        = raw bytes with fixed length declared by the field tag
string        = UTF-8 NFC bytes after recipe normalization
value         = u8 type_tag + type-specific payload
list          = u32be item_count + value*
map           = u32be item_count + (normalized string key + value)*,
                sorted by encoded key
```

Absent optional and present-empty optional are distinct through `presence`:

- absent: `presence = 0`, `byte_len = 0`, payload absent;
- present-empty: `presence = 1`, `byte_len = 0`, payload absent;
- present-non-empty: `presence = 2`, `byte_len > 0`, payload present.

Duplicate, unknown or out-of-order field tags are encoding errors. Skipping an
absent field tag is also an encoding error; every tag in the per-kind table is
emitted exactly once. For fixed-width integers and digests, `byte_len` MUST
match the field's declared width. For maps, keys are normalized before sorting;
if two keys become equal after normalization, encoding fails instead of picking
one value. Concatenating raw strings is forbidden; all fields use tag +
presence + length framing. Unicode normalization and whitespace classes use
Unicode 15.1.0 for recipe v1; changing Unicode data version requires a new
recipe version.

The current narrow M0 C++ Chunk implementation uses its own recipe version 2
(`agent-memory.content-hash.v2`). It is a separate, intentionally smaller
contract than recipe v1 above. For the exactly-one revision-bound source
accepted by the M0 store, the canonical byte stream is:

```text
"agent-memory.content-hash.v2"
+ length-prefixed "chunk"
+ length-prefixed ScopeId.value()
+ length-prefixed "recipe_version"
+ u16 big-endian recipe version
+ length-prefixed "resource_id"
+ length-prefixed ResourceId.value()
+ length-prefixed "resource_generation"
+ u64 big-endian generation
+ length-prefixed "resource_body_digest_algorithm"
+ u8 algorithm value
+ length-prefixed "resource_body_digest"
+ 32 raw digest bytes
+ length-prefixed "chunk_offset"
+ u64 big-endian offset
+ length-prefixed "chunk_length"
+ u64 big-endian length
+ length-prefixed "normalized_text_digest"
+ 32 raw SHA-256(primary_text) bytes
```

Here `length-prefixed` means decimal byte length followed by `:` and then the
literal or byte sequence. The initial recipe identifier is a literal prefix,
not a length-prefixed value. Integer payloads are raw big-endian bytes; the
integer itself is not wrapped in another textual framing. `ScopeId.value()` and
`ResourceId.value()` are hashed exactly as supplied. `primary_text` is the
bounded retrieval seed and its supplied UTF-8 bytes are hashed as-is: M0 does
not apply Unicode NFC, whitespace, or line-ending normalization. The final
SHA-256 covers the complete stream and the stored `ContentHash` is its first
16 bytes. Recipe v2 is not equivalent to the roadmap recipe v1; changing this
stream requires a new recipe version, golden vectors, and a migration plan.

No-source and legacy preview-only requests are rejected before this identity is
computed. Moving ownership to locator-backed canonical text/chunks therefore
requires a separate versioned recipe and migration contract; see
[`canonical-content-storage-roadmap.md`](canonical-content-storage-roadmap.md)
and the future locator-backed chunk work. The full typed wire grammar above
remains the broader roadmap contract and is not claimed by M0.

`ScopeId::canonical_bytes()` is `UTF-8 NFC`, CRLF/CR -> LF, trim outer Unicode
whitespace, ASCII lower-case for `[A-Z]`, and forbids empty result, NUL bytes
and path traversal tokens (`..`, `.` as full path segment). Scope aliases must
be resolved before hashing; unresolved aliases are encoding errors.

Typed metadata value encoding:

| Type tag | Type | Payload |
|---:|---|---|
| `0x00` | null | empty |
| `0x01` | bool false | empty |
| `0x02` | bool true | empty |
| `0x03` | i64 | i64be |
| `0x04` | u64 | u64be |
| `0x05` | f64 | IEEE-754 binary64 big-endian; NaN forbidden |
| `0x06` | string | normalized string bytes |
| `0x07` | bytes | raw bytes |
| `0x08` | list | recursive `list` |
| `0x09` | map | recursive `map` |

Stable field-tag order:

| Kind | Field tags in order |
|---|---|
| `Chunk` | `0x0001 resource_revision_identity`, `0x0002 resource_body_digest`, `0x0003 span_start`, `0x0004 span_end`, `0x0005 normalized_chunk_text_digest` |
| `QAPair` | `0x0101 normalized_question`, `0x0102 normalized_answer`, `0x0103 identity_metadata_map` |
| `Fact` | `0x0201 subject`, `0x0202 predicate`, `0x0203 object`, `0x0204 valid_time`, `0x0205 observed_time` |
| imported `Note` | `0x0301 resource_revision_identity`, `0x0302 canonical_text_digest`, `0x0303 resource_body_digest`, `0x0304 title_identity` |
| `ConversationEpisode`, `CompiledArticle`, `Playbook`, `DomainMap`, `CapabilityMap`, `Procedure` | `0x0301 canonical_text_digest`, `0x0302 resource_body_digest`, `0x0303 title_identity` |
| `Task`, `Decision` | `0x0351 stable_runtime_identity`, `0x0352 runtime_origin_digest`, `0x0353 declared_payload_digest` |
| `Event`, `Entity`, `Summary`, `Custom` | `0x0401 primary_identity_text`, `0x0402 declared_identity_metadata_map`, `0x0403 declared_payload_digest` |
| `Relation` | `0x0451 from_global_unit_id`, `0x0452 to_global_unit_id`, `0x0453 edge_kind`, `0x0454 relation_class`, `0x0455 declared_payload_digest`, `0x0456 evidence_digest` |

Text normalization table for recipe v1:

| Field family | Normalization |
|---|---|
| `normalized_question` | UTF-8 decode, Unicode NFC, CRLF/CR -> LF, trim outer Unicode whitespace, collapse internal Unicode whitespace runs to one ASCII space, case preserved |
| `normalized_answer` | UTF-8 decode, Unicode NFC, CRLF/CR -> LF, trim outer Unicode whitespace, preserve internal whitespace except line-ending normalization, case preserved |
| `subject`, `predicate`, `object` | UTF-8 decode, Unicode NFC, CRLF/CR -> LF, trim outer Unicode whitespace, collapse internal Unicode whitespace runs to one ASCII space, case preserved |
| `canonical_text_digest` source text | UTF-8 decode, Unicode NFC, CRLF/CR -> LF, trim trailing whitespace on each line, trim outer blank lines, case preserved, then digest the normalized bytes |
| `title_identity` | UTF-8 decode, Unicode NFC, CRLF/CR -> LF, trim outer Unicode whitespace, collapse internal Unicode whitespace runs to one ASCII space, case preserved |
| `primary_identity_text` | UTF-8 decode, Unicode NFC, CRLF/CR -> LF, trim outer Unicode whitespace, collapse internal Unicode whitespace runs to one ASCII space, case preserved |
| metadata keys | UTF-8 decode, Unicode NFC, CRLF/CR -> LF, trim outer whitespace, ASCII lower-case for `[A-Z]`, collapse internal whitespace runs to one ASCII space |
| metadata string values | UTF-8 decode, Unicode NFC, CRLF/CR -> LF, trim outer whitespace, preserve case |
| tags used as identity metadata | same as metadata string values; tag identity is not translated |
| digests, timestamps, integer spans | no text normalization; encode fixed-width binary payloads |

Per-kind typed encoders build these fields inside the library. Callers provide
typed identity inputs or authoritative body digests, not opaque canonical byte
buffers. Golden vectors are part of the implementation gate, not optional test
coverage: for every kind family the repository must contain typed logical input,
exact canonical byte stream in hex, full SHA-256 and stored 16-byte
`ContentHash`. The minimum vector set covers every kind family in the field-tag
table, absent vs present-empty vs present-non-empty, Unicode NFC/NFD
equivalence, duplicate metadata keys after normalization, boundary
integer/timestamp values, legacy recipe v0 and C++11/C++17 cross-platform
equality. Implementations must refuse to enable v1 dedupe migration until those
vectors pass.

Identity vs mutable fields:

| Kind | Identity fields | Mutable fields (`revision++`) |
|---|---|---|
| `Chunk` | `ResourceRevisionRef`, resource body digest, span/offset identity, normalized chunk text digest in the broader recipe; the narrow M0 slice uses the supplied `primary_text` digest as specified above | display text, source summaries, retrieval projections, lifecycle |
| `QAPair` | normalized question/answer identity fields | display text, source summaries, usage/ranking metadata, projections, lifecycle |
| `Fact` | subject/predicate/object/time identity | confidence, display text, non-identity source summaries, projections, lifecycle |
| imported `Note` | `ResourceRevisionRef`, canonical payload text, stable `ResourceBody` digest | title/display summaries, source summaries, projections, lifecycle |
| `ConversationEpisode`, `CompiledArticle`, `Playbook`, `DomainMap`, `CapabilityMap`, `Procedure` | canonical payload text or stable `ResourceBody` digest | title/display summaries, source summaries, domains/facets/intents/agent_roles, activation rules, projections, lifecycle, outcome statistics |
| `Task`, `Decision` | stable runtime identity + declared payload digest | status, assigned runtime refs, rationale summary, produced units, projections, lifecycle |
| `Event`, `Entity`, `Summary`, `Custom` | canonical primary identity text plus declared identity metadata/payload bytes | display summaries, non-identity metadata, projections, lifecycle |
| `Relation` | immutable endpoint occurrence identities, edge kind/class, payload and evidence digests | display summaries, projections and lifecycle; lifecycle visibility also governs its GraphEdge |

### 4.1. Allocation и инварианты

- `KnowledgeUnitId` allocation is storage-owned. The canonical future adapter
  may use `TableSequence(knowledge_units).next(txn)`; the current M0 MDBX store
  uses an atomic `@next_id` frontier plus `@used:<id>` tombstones inside the
  same write transaction
  that installs the content-key mapping. There is no public
  static allocation API in the canonical path.
- Reuse id после erase запрещён (даже если соответствующий unit удалён).
- `KnowledgeUnitId` opaque для storage layer; не парсится ни во что.
- При экспорте в логи/traces допускается hex-форма `to_string()` (16 lowercase hex chars, zero-padded), но не должно влиять на routing.
- Strong typedef: нет implicit conversion в `std::string`, `ChunkId` или арифметические типы.

### 4.2. DBI mapping

Storage использует **два** DBI для разделения identity и content:

| DBI | Key | Value | Назначение |
|---|---|---|---|
| `knowledge_units` | `KnowledgeUnitId` | `KnowledgeUnitEnvelope` | primary storage; O(1) lookup по id |
| `content_key_to_unit_id` | `KnowledgeUnitKey` | `KnowledgeUnitId` | dedupe/migration; O(1) "есть ли уже unit с таким content?" |

Идемпотентный create-or-get через `content_key_to_unit_id`:

```cpp
return connection.multi_write([&](Transaction& txn) -> CreateOrGetResult {
    // 1. Build canonical identity input from authoritative fields/stores using
    // the same transaction snapshot as the later dedupe and write.
    CanonicalIdentityInput input =
        build_identity_input(unit, resource_body_store, txn);
    ContentHashResult identity = compute_content_hash(unit.kind, input);

    unit.envelope.content_hash = identity.hash;
    unit.envelope.content_hash_recipe_version = identity.recipe_version;

    KnowledgeUnitKey key{
        unit.kind,
        unit.scope,
        identity.hash
    };

    // 2. Dedupe check and no-overwrite insert are both inside the write txn.
    if (auto existing = content_key_to_unit_id.find(key, txn)) {
        return ExistingUnit{*existing};
    }

    auto new_id = TableSequence(knowledge_units).next(txn);
    unit.id = new_id;
    unit.envelope.id = new_id;

    auto cas = content_key_to_unit_id.insert_if_absent(key, new_id, txn);
    if (!cas.inserted) {
        return ExistingUnit{
            *cas.existing_value
        };
    }

    knowledge_units.put(new_id, unit.envelope, txn);
    write_payload_and_indexes(unit, txn);
    std::vector<JobId> enqueued_jobs =
        enqueue_post_write_jobs(unit.envelope, txn);
    return CreatedUnit{new_id, enqueued_jobs};
});
```

This path is create/dedupe only. If an existing mapping is found, the function
returns `ExistingUnit` and MUST NOT update envelope, payload,
components, projections or indexes of the existing unit.

For imported raw `Chunk` and `Note` units, the canonical identity input includes
the immutable `ResourceRevisionRef` as well as body/span/text material. Thus a
repeated import of one observed source revision is idempotent, while two
independent sources containing identical bytes receive distinct raw units and
retain independent citation, retention and deletion lifecycles. Byte-level
deduplication remains the responsibility of the artifact/body store, not the
knowledge-unit key. Curated Facts, QAPairs and application-native Notes retain
their semantic content-deduplication rules.

Mutable update is a separate revision-guarded operation:

```cpp
return connection.multi_write([&](Transaction& txn) -> UpdateUnitResult {
    auto old = knowledge_units.get(unit_id, txn);
    if (!old) {
        return UnitNotFound{};
    }
    if (old->revision != expected_revision) {
        return StaleUnitRevision{expected_revision, old->revision};
    }

    CanonicalIdentityInput input =
        build_identity_input_from_existing_identity(*old, txn);
    ContentHashResult identity = compute_content_hash(old->kind, input);
    KnowledgeUnitKey old_key{old->kind, old->scope_id, old->content_hash};
    KnowledgeUnitKey checked_key{old->kind, old->scope_id, identity.hash};
    if (old_key != checked_key ||
        old->content_hash_recipe_version != identity.recipe_version) {
        return ImmutableIdentityChanged{};
    }

    auto next = apply_mutable_patch(*old, patch);
    next.revision = old->revision + 1;
    knowledge_units.put(unit_id, next, txn);
    update_mutable_components_projections_and_indexes(unit_id, next, patch, txn);
    std::vector<JobId> enqueued_jobs =
        enqueue_post_update_jobs(unit_id, next.revision, patch, txn);
    return UpdatedUnit{unit_id, next.revision, enqueued_jobs};
});
```

`update_unit` may change only the mutable fields listed below. It must not
change `kind`, `scope_id`, `content_hash`, `content_hash_recipe_version` or the
content-addressing identity material. Every update uses optimistic revision
guarding; stale revision conflicts return without writes.

The generic `MutableUnitPatch` has no `GraphEdge` field. A Relation's one edge
encodes immutable endpoint identities, kind/class, payload and evidence, so it
cannot be cleared or replaced through `update_unit`. A relation-specific update
attempt (including one received from a legacy/widened API) returns
`ImmutableIdentityChanged` before writes. The caller creates a new Relation unit
and records supersede or erase lineage when the asserted relation changes.

All authoritative reads used to build `CanonicalIdentityInput` MUST belong to the
same transaction snapshot. MDBX-backed `ResourceBodyStore` reads receive `txn`.
External body stores must provide an immutable digest/version token, and
`create_or_get_unit` verifies that token before commit; otherwise the body is not valid
identity input for idempotent upsert.

### 4.3. Миграция с hash-based scheme

Переход от старого `<kind>:<scope>:<hash>` (где hash = SHA256(content)) к monotonic-uint64 — **breaking change**. При наличии существующих БД требуется migration script:

1. Прочитать все envelope из старой БД.
2. Для каждого envelope:
   - Прочитать `(kind, scope, content_hash, content_hash_recipe_version)` из
     envelope. Для legacy DB без persisted hash выполнить одноразовый recompute
     по legacy recipe и записать hash в envelope перед включением immutable-key
     enforcement.
   - Аллоцировать новый monotonic `KnowledgeUnitId`.
   - Перезаписать envelope с новым id в `knowledge_units`.
   - Записать `KnowledgeUnitKey → KnowledgeUnitId` в `content_key_to_unit_id`.
3. Rebind local handles in all cross-references (`anchor_unit.local_id`,
   `superseded_by`, `derived_from`) through the lookup table; a durable
   `anchor_unit.global_id` is not rewritten.
4. Перестроить `inverted_token_to_unit`, `field_to_postings`, secondary indexes.

Migration запускается отдельной утилитой (`agent-memory-cli migrate-ku-id-scheme`), не часть core API. Round-trip test обязателен.

`KnowledgeUnitId` обязателен для map key, `envelope.id`, `projection.unit_id`,
`RetrievalHit.unit_id` и local portions of cross-references
(`anchor_unit.local_id`, `superseded_by`, `derived_from`).

See [`usage-llm-wiki.md`](usage-llm-wiki.md) for how KnowledgeUnit storage can back an LLM Wiki's `raw/` and `wiki/` partitions.

## 5. Per-Kind Specifications

Детальная спецификация payload-компонентов для каждого kind с dedicated payload. Per-kind `primary_text` rules и projections.

### 5.1. ChunkPayload

See [`chunkers-roadmap.md`](chunkers-roadmap.md) for format-specialized chunker patterns: OpenAPI (resolves `$ref`), Markdown (heading tree + parent chain), AsciiDoc, PlantUML, HTML→MD, Legal-strukturalnyy (по «Статьям»), Docling multimodal, Smart3D-style decompiled-code entity cards. Plus contextual chunking (Anthropic) and two-stage indexing (chunks + synthetic questions).

Payload для `KnowledgeUnitKind::Chunk`. Chunk — default kind для indexed retrieval.

```cpp
struct ChunkPayload {
    uint64_t byte_offset;
    uint64_t byte_length;
    std::vector<HeadingPathItem> heading_path;  // ["Section 1", "Subsection 2", ...]
    std::vector<std::string> code_blocks;       // detected code fences
    std::vector<std::string> symbols;           // extracted identifiers
    std::optional<std::string> detected_language;
};
```

#### 5.1.0. Explicit construction (без designated initializers)

```cpp
ChunkPayload chunk;
chunk.byte_offset = 4096;
chunk.byte_length = 1024;
chunk.heading_path = {HeadingPathItem{"Chapter 1"}, HeadingPathItem{"Section 1.2"}};
chunk.code_blocks = {std::string{"void foo() { return; }"}};
chunk.symbols = {std::string{"foo"}, std::string{"bar"}};
chunk.detected_language = std::string{"cpp"};
```

#### 5.1.1. Per-kind primary_text generation rule

`[H1] > [H2] > first 500 chars of body`. Если `heading_path` пуст — только first 500 chars body. Generation выполняется в `generate_primary_text` (см. `knowledge-base-roadmap.md` секция 3.3).

#### 5.1.2. Per-kind projections

- Original: full body text.
- CodeSymbols: extracted identifiers через code-aware tokenizer (если Chunk содержит code).

#### 5.1.3. Storage

The future canonical/profile contract may use DBI `chunk_payloads` (key =
UnitId) for a locator-backed `ChunkPayload`. It must not duplicate canonical
normalized body bytes. The current M0 envelope store intentionally defers this
DBI: it stores only a bounded `primary_text` seed and one inline source/range
summary, rejects multi-source identity, and makes no claim that exact
canonical hydration is available. A profile may enable `chunk_payloads` only
after a resolver and fixture prove the locator-to-body mapping.

### 5.2. QAPayload

Payload для `KnowledgeUnitKind::QAPair`. Используется в QAKnowledgeBase stack и FullResearch stack.

Контракт разделён на два уровня зрелости: M1b (минимальный, достаточный для QAKnowledgeBaseStack через QALookup slot) и M2+ (расширенный, с variants, frequency ranking и форматом ответа).

#### 5.2.1. QAPayload минимальный (M1b)

Минимальный QAPayload для QAKnowledgeBaseStack:

```cpp
struct QAPayload {
    std::string canonical_question;
    std::string answer;
    std::optional<std::string> category;
    std::optional<uint64_t> last_verified_at_ms;
};
```

Достаточно для прямого QA matching через QALookup slot и basic storage. Без variants, без frequency ranking, без temporal validity.

#### 5.2.2. QAPayload расширенный (M2+)

Полный QAPayload для advanced use-cases:

```cpp
struct QAPayload {
    std::string canonical_question;
    std::vector<std::string> question_variants;  // aliases для matching
    std::string answer;
    std::string category;
    uint64_t last_verified_at_ms;
    uint64_t frequency = 0;                      // для ranking (UsageStats integration)
    std::optional<std::string> expected_format;  // "text", "json", "code"
};
```

M1 добавляет поверх M0:
- `question_variants` (regex/keyword matching для short-circuit QA lookup).
- `frequency` (через `UsageStatsComponent` integration для ranking).
- `expected_format` (для structured output agents — "text"/"json"/"code").
- Temporal validity (через `TemporalComponent`).

#### 5.2.3. Explicit construction (без designated initializers)

```cpp
QAPayload qa;
qa.canonical_question = "How does the KnowledgeUnitId allocator work?";
qa.question_variants = {"KU id allocation", "monotonic unit id"};
qa.answer = "KnowledgeUnitId is allocated from the storage sequence inside the write transaction ...";
qa.category = "architecture";
qa.last_verified_at_ms = 1700000000000;
qa.frequency = 0;
qa.expected_format = std::string{"text"};
```

#### 5.2.4. Per-kind primary_text

`canonical_question` + первые 200 chars из `answer` как preview. Полный текст хранится в `qa_payloads` DBI, retrieval работает через `SearchProjection`s.

#### 5.2.5. Per-kind projections

- Original: question + answer (full).
- QAQuestion: только `canonical_question` + variants (для matching).
- QAAnswer: только `answer` (для retrieval когда question уже matched).
- QACombined (M2+ experimental): a versioned, deterministic `Question + Answer`
  text view for a separately calibrated dense route. It is never the only
  retrieval representation of a QAPair.

#### 5.2.6. Storage

DBI `qa_payloads`. Включается через `enable_qa_payload=true`.

#### 5.2.7. Retrieval shortcut

QALookup slot — прямой lookup по `canonical_question` + variants до BM25F, для high-precision коротких запросов. Используется `QARetriever` (см. `knowledge-base-roadmap.md` секция 7.2).

#### 5.2.8. Canonical QAPair and derived retrieval projections

`QAPair` is not a separate `QAPairEnvelope` storage type. Its canonical
record is the composition of `KnowledgeUnitEnvelope` (`kind = QAPair`), the
`QAPayload` row keyed by the same `UnitId`, enabled components, and durable
`SourceRef`/evidence records when the provenance profile is enabled. Question
and answer bytes live only in that canonical record; a retrieval backend must
not become their second source of truth.

The existing projection layers have distinct ownership:

```text
qa_payloads(UnitId)                         canonical question/answer bytes
unit_projections(..., QAQuestion, revision) lexical question + variants
unit_projections(..., QAAnswer, revision)   lexical answer view
embedding_vectors(scope, model, version,
                  projection_kind, UnitId)  rebuildable dense projection
embedding_meta(same logical projection)     model/codec and complete projection freshness metadata
```

A dense record is addressed by the application-owned projection tuple
`(ScopeId, model_id, model_version, ProjectionKind, UnitId)`, never by a
vector backend's local numeric id. Its `EmbeddingProjectionMeta.projection_version`
must equal the active `ProjectionVersionRef` before a dense hit may be returned
as current. A backend hit is only a candidate: the retriever hydrates the active
`KnowledgeUnitEnvelope` + `QAPayload`, applies scope/authority/lifecycle
filters, and resolves provenance before constructing context or a citation.

When a QAPayload change affects question or answer text, the write transaction
updates both QA lexical projections and marks affected dense projections stale
or enqueues their regeneration. A stale vector may be retained as a rebuildable
artifact but cannot be presented as the active projection for the changed unit.

#### 5.2.9. QAPair dense retrieval and storage profile (M2+)

The default dense route for a QAPair is `QAQuestion`: a user query normally
matches the formulation of a question before the answer body is fetched. A
retrieval plan enables `QAAnswer` as a bounded second-stage rerank over
`QAQuestion` candidates by default. Corpus-wide `QAAnswer` search is a separate
explicit, benchmark-gated route; it is never inferred from a route name.
`QACombined` is a third, experimental route for cases where the joint wording
helps; it must be independently embedded, versioned, evaluated and budgeted.
It must not replace `QAQuestion`, because a long answer can otherwise drown out
the wording a user actually asks for.

Every enabled route has its own `(scope, unit, projection kind, model,
model-version)` identity, binary-signature descriptor and active-revision
validation. The retrieval plan declares corpus or parent-route input, bounded
input/output candidate limits, and the fusion rule
(for example calibrated weighted score or RRF). It records those choices and
their candidates in the retrieval trace. Default weights such as `0.7/0.3` are
profile parameters to calibrate against a QA golden dataset, not universal
constants embedded in a storage format.

The canonical `QAPayload` remains the semantic owner of the question, answer,
scope, lifecycle and evidence. A vector block or retrieval projection must not
copy answer text as a second source of truth. `question_variants` are the first
representation for paraphrases that share one answer assertion. Separate
QAPairs with equal answer bytes may have different evidence, authority,
retention or lifecycle; they therefore remain separate units. An optional
storage codec may intern identical immutable answer bytes, and may share a
derived answer-vector payload only when the projection bytes and full
model/codec descriptor match exactly. Each unit still retains its own
projection identity, metadata and evidence binding.

### 5.3. FactPayload

Payload для `KnowledgeUnitKind::Fact`. Используется в AgentLongTermMemory, TemporalFactStore, CompiledWiki и FullResearch stacks.

```cpp
struct FactPayload {
    std::string subject;
    std::string predicate;
    std::string object;
    std::string value_type;            // "string", "number", "date", "bool"
    std::optional<std::string> unit;   // "USD", "kg", "Celsius", ...
    std::vector<std::string> aliases;  // alternative formulations
};
```

#### 5.3.0. Explicit construction (без designated initializers)

```cpp
FactPayload fact;
fact.subject = "Einstein";
fact.predicate = "born_in";
fact.object = "Ulm";
fact.value_type = "string";
fact.unit = std::nullopt;
fact.aliases = {"Albert Einstein", "Альберт Эйнштейн"};
```

#### 5.3.1. Per-kind primary_text

`<subject> <predicate> <object> [<unit>]`. Пример: `Einstein born_in Ulm`. С aliases — через пробел: `Einstein born_in Ulm | Альберт Эйнштейн`.

#### 5.3.2. Per-kind projections

- Original: `"<subject> <predicate> <object> [<unit>]"`.

#### 5.3.3. Storage

DBI `fact_payloads`. Включается через `enable_fact_payload=true`.

#### 5.3.4. Temporal validity

Facts используют M1 `TemporalComponent.valid_from_ms` / `valid_until_ms` для
validity and supersedence chains. Устаревший fact помечается `Superseded`
через Lifecycle FSM; новый становится `Active`. Retrieval возвращает только
`Active` unless an explicit historical/temporal filter asks for older records.
Full valid-time vs recorded-time bi-temporal semantics are M2+ AM-13 in
`guides/memory-lifecycle-governance-roadmap.md`.

### 5.4. EventPayload (опциональный)

`KnowledgeUnitKind::Event` is knowledge about a domain event, not an entry or
change in a canonical conversation journal. The
[Conversation/Event proposal](conversation-event-contract.md#1-ownership-and-canonical-entities)
owns that distinct source history. An assertion extracted from a message is a
separate derived unit with exact source provenance, not a renamed journal row.

Для `KnowledgeUnitKind::Event` dedicated payload не обязателен — обычно достаточно `TemporalComponent` + `primary_text`. Если use-case требует structured event data, добавляется:

```cpp
struct EventPayload {
    std::vector<std::string> actors;
    std::string action;
    std::optional<std::string> location;
    uint64_t occurred_at_ms;          // когда произошло (≠ observed_at_ms)
    uint64_t observed_at_ms;          // когда записан в memory
};
```

Примечание: в M1 Event обходится без dedicated payload, используя `TemporalComponent` + `envelope.primary_text`. Если payload нужен — включается аналогично FactPayload, через `enable_event_payload` (M2+).

### 5.5. ConversationEpisodePayload

The [Conversation/Event contract proposal](conversation-event-contract.md)
separates canonical source events from this retrieval payload. Future episode
adapters must bind exact source entries/revisions and derivation provenance;
the proposal does not implement an event store or alter this payload's fields,
capabilities or DBIs.
Future adapters for Summary, Relation and independently retained
ConversationEpisode units must use the existing publication/provenance substrate
for exact Entry/source revisions,
evidence drill-down and reverse dependent lookup. Their search/aspect vectors
are rebuildable projections, not typed relation truth or independent evidence.
Conversation Core does not require automatic extraction or the episode store;
its planned early opt-in priority is owned by [milestones](milestones.md#early-opt-in-conversation-core-planned).

Payload для `KnowledgeUnitKind::ConversationEpisode`. Используется в SpeakerAwareChatStack и FullResearch stack.

```cpp
struct ConversationEpisodePayload {
    std::vector<UtteranceId> utterance_ids;
    uint64_t started_at_ms;
    uint64_t ended_at_ms;
    uint64_t turn_count;
    std::vector<SpeakerId> participants;
    std::optional<std::string> topic;
    std::optional<UnitId> previous_episode_id;  // chain в stream
};
```

#### 5.5.1. Per-kind primary_text

Первые 1-2 реплики (utterance excerpts) как seed для retrieval. Полный текст доступен через `episode_payloads` DBI.

#### 5.5.2. Per-kind projections

- Original: concat всех utterances до max 4000 chars (для context).

#### 5.5.3. Storage

DBI `conversation_episode_payloads`. Включается через `enable_conversation_episode=true`. Требует `SpeakerAttribution` capability (см. validation rules в `memory-stacks-roadmap.md` секция 10).

#### 5.5.4. Compaction

`episode_compaction` job (см. `compaction-roadmap.md`, future) сливает N соседних episodes в один SuperEpisode при превышении context budget или по retention policy.

#### 5.5.5. Hierarchical Episode Retrieval And Packing (M2+)

Episode retrieval first ranks summary/episode projections, then hydrates only
the selected utterance range; it does not treat every message as an independent
dense unit by default. A future immutable episode payload block may pack
utterance-id and timestamp deltas, speaker run-lengths, participant dictionary,
token offsets and compressed text bodies. `episode -> SuperEpisode -> summary`
is a retrieval hierarchy, not permission to drop source utterances or their
locators. Promotion requires recall/context-fidelity, segment-read, decoded
byte, p50/p95/p99, append/update and compaction benchmarks against the current
row-oriented payload.

### 5.6. CompiledArticlePayload

Payload для `KnowledgeUnitKind::CompiledArticle`. Используется в CompiledWikiStack и FullResearch stack.

```cpp
struct CompiledArticlePayload {
    std::string title;
    std::string owner;
    std::vector<std::string> readers;
    std::vector<std::string> keywords;
    std::string status;                       // "draft", "published", "archived"
    uint64_t last_compiled_at_ms;
    std::vector<UnitId> derived_from;         // source units
    uint64_t injection_count = 0;
    uint64_t last_injected_at_ms = 0;
};
```

#### 5.6.1. Per-kind primary_text

`title` + first paragraph (до 500 chars).

#### 5.6.2. Per-kind projections

- Original: full markdown body.
- Summary: first 1000 chars + status.

#### 5.6.3. Storage

DBI `compiled_article_payloads`. Включается через `enable_compiled_article=true`. Требует `enable_compaction=true` (для `SummaryPromotionJob`).

#### 5.6.4. Lifecycle

`status` field управляет lifecycle transitions: `draft` → `published` → `archived`. `archived` соответствует `Deprecated` lifecycle state; retrieval фильтрует по умолчанию.

### 5.7. Task, Decision and Procedure

`Task`, `Decision` and `Procedure` are formal A-lane kinds. Their payloads are
stored as typed components first; dedicated DBIs are deferred until measured
access patterns justify them.

Primary text rules:

- `Task`: title, current status and short goal summary.
- `Decision`: selected alternative, rationale summary and confidence.
- `Procedure`: name, status, version and short capability/precondition summary.

Projection rules:

- `Original`: perspective-safe one-paragraph summary.
- `Summary`: compact body for context assembly.
- `Structured`: future progressive-disclosure projection for typed fields.

Context rendering must keep perspective labels such as `User stated`,
`Planner believed`, `RiskNode inferred` or `System reconstruction estimates`.
Memory retrieval of a task/procedure never executes it.

See [`agent-runtime-integration-roadmap.md`](agent-runtime-integration-roadmap.md)
for `TaskPayload`, `DecisionPayload`, `ProcedurePayload`, runtime origin,
perspective and causal contracts.

### 5.8. Custom (escape hatch)

```cpp
// Custom unit: нет dedicated payload, всё через:
// - envelope.primary_text / display_text
// - metadata_typed["payload"] (typed JSON-like value)
// - components[] (любые operational components)
```

Используется для экспериментальных типов до добавления dedicated payload. Custom unit обязан нести `KnowledgeUnitId`, `KnowledgeUnitKind`, `SourceRef[]`, lifecycle fields и проходит стандартные validation rules. Custom payload хранится в `metadata_typed["payload"]` через typed value (variant).

`Custom` is a versioned experimental proposal schema, not an ungoverned
production extension point. It must declare an owner, stable schema id and
schema version, plus its introducing milestone/profile, in typed metadata. Its
introducing milestone is normally A0 or an explicitly named experimental lane;
canonical production profiles reject it unless that exact schema is explicitly
enabled by their capability manifest.
Promotion to a dedicated kind or component requires a migration and validation
fixtures; unknown `Custom` payloads fail closed on import/export.

The affective-memory roadmap uses this `Custom` escape hatch for E0
experiments with appraisal, affect snapshots, goal impacts, action outcomes,
salience, and relationship evidence before any dedicated component schema is
frozen.

### 5.9. Ontology profiles and internal elements

The [ontology-neutral representation owner](derived-representations-and-codecs.md#ontology-neutral-structured-representations)
defines the future schema/profile boundary and internal-element versus
independent-unit criteria. It extends the existing
[optional N-ary relational-fact proposal](knowledge-base-roadmap.md#optional-typed-relational-facts),
not a new mandatory kind. The existing binary `Relation`/`GraphEdge` projection
does not constrain the arity of every domain payload. Its identity, validation
and wire contract remain unchanged. `Custom` retains the experimental,
capability-enabled, fail-closed rules above; it is not evidence of a production
schema registry or arbitrary typed-payload persistence.

## 6. Lifecycle FSM

Lifecycle FSM определён в `memory-stacks-roadmap.md` ADR-011 и расширен здесь детальной семантикой durable transitions и anti-loop подсвинка (через `UsageStatsComponent`).

### 6.1. States

Lifecycle FSM имеет **4 durable states**. `SoftSuppressed` НЕ является LifecycleState — это runtime/usage state, хранится в `UsageStatsComponent.cooldown_until_ms` / `soft_suppression_until_ms`.

```cpp
enum class LifecycleState : uint8_t {
    Active = 0,       // active, retrieval-eligible
    Superseded = 1,   // заменён другим unit (bi-temporal chain)
    Deprecated = 2,   // помечен на удаление (compaction candidate)
    Erased = 3,       // физически удалён (или logical erase)
    // SoftSuppressed УДАЛЁН — это runtime state в UsageStatsComponent, не durable lifecycle.
};
```

### 6.2. Transitions

Только **durable transitions**. Anti-loop / cooldown / soft_suppression — runtime state в `UsageStatsComponent`, не FSM transitions (см. §6.4).

| From | To | Trigger | Action |
|---|---|---|---|
| (new) | Active | write | initial state |
| Active | Superseded | supersede operation (newer unit supersedes older) | старый unit помечается Superseded, новый становится Active |
| Active | Deprecated | manual deprecation | авторский сигнал через `MutableUnitPatch` |
| Active | Erased | manual erase | физическое удаление или logical remove (single-shot, минует Deprecated) |
| Superseded | Deprecated | compaction review | после N дней в Superseded |
| Superseded | Erased | compaction cleanup | cleanup Superseded chains (без Deprecated stage) |
| Deprecated | Erased | compaction job | физическое удаление или logical remove |

Durable lifecycle transitions инкрементят `envelope.revision` (см. `memory-stacks-roadmap.md` §16 Step 1.5, §18 Glossary).

### 6.3. Retrieval semantics

- **Active** + `usage.cooldown_until_ms <= now_ms` + не в `soft_suppression_until_ms`: применяется full scoring (BM25F + decay + boost). Участвует в RRF fusion с полным весом.
- **Active** + `usage.cooldown_until_ms > now_ms`: filtered out или score умножается на `cooldown_factor` (через `AntiLoopCooldown` filter) — runtime adjustment, не FSM transition.
- **Superseded**: filtered out by default, доступен только через явный filter (bi-temporal query).
- **Deprecated**: filtered out, доступен только через audit dump.
- **Erased**: не возвращается ни в одном retrieval; id не reuse'ится.

`SoftSuppressed` НЕ является retrieval-level state — это runtime attribute в `UsageStatsComponent`. Cooldown/soft_suppression проверяется через `UsageStatsComponent.cooldown_until_ms` / `soft_suppression_until_ms` в `DecayAwareRetriever` и `AntiLoopCooldown` filter.

### 6.4. Anti-loop подсвинок (runtime, не lifecycle)

Anti-loop реализуется через runtime state в `UsageStatsComponent`, НЕ через `LifecycleState`:

```cpp
struct UsageStatsComponent {
    uint64_t use_count = 0;
    uint64_t last_used_at_ms = 0;
    uint64_t last_injected_at_ms = 0;
    uint64_t injection_count = 0;

    // Anti-loop runtime state (NOT content-bearing, no revision++)
    uint64_t cooldown_until_ms = 0;
    // Optional: длинная soft-suppression при высокой частоте использования. M2+ feature.
    uint64_t soft_suppression_until_ms = 0;
};
```

Ключевые инварианты:

- `cooldown_until_ms` / `soft_suppression_until_ms` — runtime/usage state, **НЕ** `LifecycleState` value.
- Изменения этих полей **НЕ инкрементят** `envelope.revision`. Постинги/эмбеддинги остаются валидными.
- Anti-loop реализуется в `DecayAwareRetriever` + `AntiLoopCooldown` filter (см. `memory-stacks-roadmap.md` §16 Step 10).

### 6.4.1. DecayAwareRetriever + AntiLoopCooldown filter

```cpp
// В DecayAwareRetriever:
double apply_decay_and_boost(
    double base_score,
    const UsageStatsComponent& usage,
    const DecayPolicy& policy,
    uint64_t now_ms,
    uint64_t last_used_at_ms) {
    auto elapsed = now_ms >= last_used_at_ms ? now_ms - last_used_at_ms : 0;
    double factor = std::exp2(-double(elapsed) / policy.half_life_ms);
    return base_score * factor + policy.use_boost * std::log1p(double(usage.use_count));
}

// В AntiLoopCooldown filter (применяется ПОСЛЕ apply_decay_and_boost):
double apply_filters(
    double score,
    const UsageStatsComponent& usage,
    const SpeakerComponent* speaker,
    SpeakerId agent_self_id,
    uint64_t now_ms,
    const DecayPolicy& policy) {
    if (usage.cooldown_until_ms > now_ms) {
        return score * policy.cooldown_factor;        // default 0.1
    }
    if (usage.soft_suppression_until_ms > now_ms) {
        return score * policy.self_echo_suppression;  // default 0.3
    }
    if (speaker && speaker->speaker_id == agent_self_id) {
        return score * policy.self_echo_suppression;  // default 0.3
    }
    return score;
}
```

### 6.4.2. Delivery is not use

```cpp
// Pseudocode: explicit events only, not a retrieval hook.
if (delivered) usage.cooldown_until_ms = checked_add(now_ms, policy.cooldown_ms);
if (actually_used) usage.use_count = checked_add(usage.use_count, 1);
if (actually_used) usage.last_used_at_ms = now_ms;
// LifecycleState НЕ меняется.
// envelope.revision НЕ инкрементится.
// Постинги/эмбеддинги остаются валидными.
```

Self-echo suppression applies when `SpeakerComponent.speaker_id == agent_self_id` (см. `memory-stacks-roadmap.md` ADR-008).

### 6.4.3. Миграция с FSM SoftSuppressed

- Раньше: `LifecycleState::SoftSuppressed` value, изменение FSM state → `revision++` → stale postings/embeddings → система не стабилизируется.
- Теперь: `UsageStatsComponent.cooldown_until_ms` / `soft_suppression_until_ms` — runtime state, изменения не инкрементят revision. Postings/embeddings остаются валидными.
- Миграция: при `open_existing()` все units с `lifecycle_state == SoftSuppressed` (legacy) → `lifecycle_state = Active` + `usage.cooldown_until_ms = max(now_ms, legacy_soft_suppression_until_ms)`. После миграции FSM имеет только 4 durable states.

## 7. Manifest Integration

### 7.1. DerivedRecordKind

Enum расширяется новыми значениями для component-уровня записей:

```cpp
enum class DerivedRecordKind : uint32_t {
    // Existing kinds ...
    KnowledgeUnitEnvelope = 100,
    UsageStatsComponent = 101,
    SpeakerComponent = 102,
    TemporalComponent = 103,
    CompactionMetaComponent = 105,
    QAPayload = 110,
    FactPayload = 111,
    ChunkPayload = 112,
    ConversationEpisodePayload = 113,
    CompiledArticlePayload = 114,
    SearchProjection = 120,
    KnowledgeUnitKey = 121,
    SourceRefSummary = 122,
    SourceRef = 123,
    ActivationMetadataComponent = 124,
    RuntimeOriginComponent = 130,
    CausalContextComponent = 131,
    PerspectiveComponent = 132,
    EpistemicStatusComponent = 133,
    FocusContextComponent = 134,
    TaskPayload = 135,
    DecisionPayload = 136,
    ProcedurePayload = 137,
    TaskStateComponent = 138,
    ProcedureStateComponent = 139,
    ProcedureStatsComponent = 140,
    DecisionSelectionComponent = 141,
    GlobalIdentityComponent = 142,
    // NB: KnowledgeUnitRevision НЕ существует как отдельный manifest record —
    // revision — это поле KnowledgeUnitEnvelope.revision, не отдельный kind.
    // Per-record stale-check lives in LexicalPosting.projection_version and
    // the dedicated EmbeddingProjectionMeta store.
};
```

Значения 100-140 зарезервированы для новых типов. Расширение additive; старые manifests остаются валидными.

### 7.2. Resource Manifest Records

При write unit в `ResourceManifest` добавляются:

- 1 запись для envelope (`DerivedRecordKind::KnowledgeUnitEnvelope`).
- N записей для payload-компонентов (если payload задан для kind).
- M записей для operational components (`UsageStatsComponent`, `SpeakerComponent` и т.д.).
- P записей для `SearchProjection`s (по одной на projection_kind).

Это позволяет отслеживать происхождение каждого слоя через manifest и обеспечивает auditability при supersedence/compaction.

## 8. Storage Pattern

### 8.1. Per-Component DBI Allocation

| Component / Payload | DBI имя | Open when |
|---|---|---|
| KnowledgeUnitEnvelope | `knowledge_units` | always |
| KnowledgeUnit by kind | `knowledge_units_by_kind` | always (`KeyValueTable`; key = `(ScopeId, KnowledgeUnitKind, IndexSequence)`, value = one `UnitId` per append-only entry) |
| UsageStatsComponent | `unit_components` (tag=UsageStats) | UsageStats=true |
| SpeakerComponent | `unit_components` (tag=Speaker) | SpeakerAttribution=true |
| TemporalComponent | `unit_components` (tag=Temporal) | TemporalValidity=true |
| CompactionMetaComponent | `unit_components` (tag=CompactionMeta) | Compaction=true |
| ActivationMetadataComponent | `unit_components` (tag=ActivationMetadata) | KnowledgeActivation=true |
| RuntimeOriginComponent | `unit_components` (tag=RuntimeOrigin) | CognitiveTraceComponents=true |
| CausalContextComponent | `unit_components` (tag=CausalContext) | CognitiveTraceComponents=true |
| PerspectiveComponent | `unit_components` (tag=Perspective) | CognitiveTraceComponents=true |
| EpistemicStatusComponent | `unit_components` (tag=EpistemicStatus) | CognitiveTraceComponents=true |
| FocusContextComponent | `unit_components` (tag=FocusContext) | CognitiveTraceComponents=true |
| TaskPayload | `unit_components` (tag=TaskPayload) | CognitiveTraceComponents=true |
| DecisionPayload | `unit_components` (tag=DecisionPayload) | CognitiveTraceComponents=true |
| DecisionSelectionComponent | `unit_components` (tag=DecisionSelection) | CognitiveTraceComponents=true |
| ProcedurePayload | `unit_components` (tag=ProcedurePayload) | ProceduralActivation=true |
| TaskStateComponent | `unit_components` (tag=TaskState) | CognitiveTraceComponents=true |
| ProcedureStateComponent | `unit_components` (tag=ProcedureState) | ProceduralActivation=true |
| ProcedureStatsComponent | `unit_components` (tag=ProcedureStats) | ProceduralActivation=true |
| GlobalIdentityComponent | `unit_components` (tag=GlobalIdentity) | durable-global-identity profile |
| QAPayload | `qa_payloads` | QAPairs=true (enable_qa_payload) |
| FactPayload | `fact_payloads` | enable_fact_payload=true |
| ChunkPayload | `chunk_payloads` | Optional `ChunkPayload` profile; not opened by M0 |
| ConversationEpisodePayload | `conversation_episode_payloads` | ConversationMemory=true |
| CompiledArticlePayload | `compiled_article_payloads` | CompiledArticles=true |
| Full SourceRef vector | `source_refs` | `enable_full_source_refs=true` (M1) |
| SearchProjections | `unit_projections` | indexed retrieval (always для BasicRag+) |

The M0 key-value representation preserves observable insertion order by storing
one append-only entry per unit under a monotonic `IndexSequence`; the range
survives close/reopen and avoids rewriting the entire index value for each
insert. Existing serialized `UnitId[]` values are migrated lazily on the first
write to a scope/kind. Native `DUPSORT`, `DUPFIXED`, and `INTEGERDUP` layouts
remain future benchmark or migration candidates; they are not part of the
production M0 layout.

### By-kind index v1 to v2 upgrade policy

The v2 writer records its activation in the `knowledge_units` metadata key
`@knowledge_units_by_kind_schema_version` (`"2"`). A missing marker (or an
explicit `"1"`) denotes a legacy-compatible environment. The v2 store can
read a legacy group and upgrades that one scope/kind in a single writable
transaction; the marker and all replacement entries commit together. An
aborted transaction therefore leaves the legacy list intact. The marker is an
environment-level admission marker, so untouched legacy groups remain readable
until their first v2 write; they are not treated as mixed format.

This is a quiesced/offline upgrade, not a rolling-upgrade contract. A v1
binary must not write the environment after the v2 marker or append-only
entries have been published: v1 does not understand those entries and can
silently omit them from scans. Stop old writers before the first v2 write and
keep them stopped until all processes use v2. The v2 admission checks reject an
unsupported marker, v2 entries without the marker, and a legacy key coexisting
with v2 entries in the same scope/kind group; mixed-format state is fail-closed
rather than silently reordered or deduplicated.

Operational components живут в единой `unit_components` DBI через
`TypeDiscriminatedTable` (из `mdbx-containers-extension-tz.md`) with physical
key `(ComponentKind, UnitId)`. The tag is part of the key, so several
components for the same unit cannot overwrite each other. Per-kind payloads —
отдельные таблицы для изоляции schema и быстрого scan по kind.

Admission only probes the first v2 key with a bounded cursor walk; it does not
materialize the group's range on each append. Readers open one read-only MDBX
transaction for both the marker and the by-kind range, so format validation is
performed against one snapshot.

### 8.2. Capability-aware DBI Creation

При `MemoryStack::open(spec)`:

1. Core/default DBI берутся из canonical manifest
   `mdbx-containers-extension-tz.md` §5.5. Для knowledge-unit identity path это
   включает `knowledge_units`, `content_key_to_unit_id`,
   `knowledge_units_by_kind`, `unit_components`, `unit_projections`,
   `metadata_filters` и `schema_info`; capability DBI вроде `source_refs`
   открываются по профилю.
2. По capability флагам создаются дополнительные DBI (см. таблицу 8.1).
3. При drift detected (см. `memory-stacks-roadmap.md` секция 14): error или auto-migrate (per ADR-003, ADR-004).

DBI budget target follows the shared manifest: canonical count 29, expanded peak 61,
`Config::max_dbs = 96` by default, and at least 16 free DBI slots reserved for
future profiles.

### 8.3. Multi-Component Writes

При write unit с envelope + N components + M projections:

- Одна транзакция через `MultiTableWriter` (из `mdbx-containers-extension-tz.md`).
- Atomic commit: либо всё записано, либо ничего.
- Sequence: envelope → components → projections → secondary indexes → manifest records.

## 9. Migration Plan (от старого KnowledgeUnit к новой модели)

### 9.1. Breaking Refactor Strategy

В рамках v0.x — допустим breaking refactor (per ADR-004 в `memory-stacks-roadmap.md`):

1. Старый монолитный `KnowledgeUnit` struct удаляется.
2. Создаётся `KnowledgeUnitEnvelope` + Components.
3. Все references обновляются на envelope-centric API.

Если уже есть старые базы — отдельный migration script (`agent-memory-cli migrate-monolithic-ku`), не часть core API.

### 9.2. SourceRef Schema Migration (inline → separate DBI)

**M0 → M1 migration:** переход от inline `SourceRef[]` в envelope к разделению `SourceRefSummary` (inline, ≤3 на unit) + полная `SourceRef` в `source_refs` DBI.

```cpp
// Старый SourceRef → новый SourceRefSummary + SourceRef
struct OldSourceRef {
    std::string uri;
    std::string excerpt;            // полный excerpt (verbatim UTF-8)
    uint64_t byte_offset;
    uint64_t byte_length;
    std::optional<std::string> quote_hash;
};

// Mapping:
// - uri → SourceRefSummary.uri (kept)
// - byte_offset + byte_length → SourceRefSummary.excerpt (TextRange)
// - excerpt (first ≤256 байт) → SourceRefSummary.preview
// - excerpt (full) → SourceRef.excerpt_text (в source_refs DBI)
// - quote_hash (optional) → SourceRefSummary.quote_hash (required, вычисляется из preview если missing)
// - ResourceId добавляется через reverse lookup по uri
// - anchor_unit adds a durable KnowledgeUnitRef (default = nullopt)
// - observed_at_ms добавляется (default = nullopt)
```

The migration resolves a `ResourceRevisionRef` only when the historical
resource catalog can prove the exact retained generation and content hash. If it
cannot, the migrated summary is explicitly `preview-only`: it preserves its
inline preview and full stored excerpt where available, but does not claim that
the old byte range can still be materialized. A later verified import may bind
that legacy citation to a retained revision; it must never guess from the
current body of the logical resource.

Migration strategy:

1. Для каждого envelope: прочитать `sources: SourceRef[]`.
2. Для каждой SourceRef:
   - Создать `SourceRefSummary`: `preview = excerpt.substr(0, 256)`, остальные поля маппятся 1:1.
   - Создать полную `SourceRef` с `summary = <Summary>` и `excerpt_text = excerpt`.
3. Если unit имеет > 3 source refs: top-3 (по `confidence`) оставить как inline `SourceRefSummary`, остальные — только в `source_refs` DBI (полная версия).
4. Заменить `envelope.sources` на `vector<SourceRefSummary>` (≤3).
5. Записать все полные `SourceRef` в `source_refs` DBI под тем же `KnowledgeUnitId`.
6. Перестроить `metadata_filters` index по `resource_id` если требуется.

**M0 → M1 migration запускается отдельной утилитой** (`agent-memory-cli migrate-sourceref-inline-to-dbi`), не часть core API. Round-trip test обязателен: read all units, dump `source_refs` DBI, verify byte-for-byte equality excerpts.

### 9.3. KnowledgeUnitId Migration (hash-based → monotonic)

> **Breaking change:** KnowledgeUnitId migration от контент-хэша (`<kind>:<scope>:<hash>`) к монотонному `uint64_t` — breaking change, требует migration script для всех существующих БД.

Детальная процедура описана в секции 4.3 (DBI mapping → migration). Краткое summary:

1. Построить lookup-таблицу `old_id → new_id` через чтение всех envelope и
   persisted `KnowledgeUnitKey` (`kind`, `scope`, stored `content_hash`,
   `content_hash_recipe_version`). Для legacy DB без persisted hash сначала
   выполнить одноразовый recompute/backfill по legacy recipe.
2. Аллоцировать новый monotonic `KnowledgeUnitId` для каждого уникального key.
3. Перезаписать envelope с новым id в `knowledge_units`.
4. Записать `KnowledgeUnitKey → KnowledgeUnitId` в `content_key_to_unit_id`.
5. Rebind local portions of all cross-references (`anchor_unit.local_id`,
   `superseded_by`, `derived_from`) through the lookup table without rewriting
   durable anchor global ids.
6. Перестроить `inverted_token_to_unit`, `field_to_postings`, secondary indexes.

Запускается через `agent-memory-cli migrate-ku-id-scheme`.

### 9.4. Migration Steps

1. Сканировать все `knowledge_units`, прочитать envelope.
2. Для каждого unit:
   - Извлечь components из envelope (если были вшиты в старый monolithic struct).
   - Извлечь payload (если был).
   - Записать в новую структуру (envelope + components).
3. Создать projections по per-kind правилам (см. секцию 5).
4. Перестроить secondary indexes: `inverted_token_to_unit`, `field_to_postings`, `metadata_filters`.
5. Обновить `schema_info.profile_signature`.

Round-trip test обязателен: `basic_rag` → `agent_ltm` → `basic_rag` без потери данных и индексов.

## 10. Recommended Implementation Order

Шаги из `memory-stacks-roadmap.md` секция 16, конкретизированные для per-kind payloads и lifecycle FSM:

| Шаг | Что добавляется | Payload/component |
|---|---|---|
| 1 | KnowledgeUnitEnvelope + базовые DBI | envelope только |
| 5 | Component infrastructure | operational components (UsageStats, Speaker, Temporal, EmbeddingMeta, CompactionMeta, ActivationMetadata, runtime-integration components) |
| 5.5 | KnowledgeUnitKey DBI | `content_key_to_unit_id` DBI + `KnowledgeUnitKey`/`ContentHash` structs + storage-owned monotonic `KnowledgeUnitId` sequence (см. секцию 4) |
| 5.6 | SourceRefSummary inline + source_refs DBI (M1) | `SourceRefSummary` в envelope (≤3 на unit) + `source_refs` DBI для полных цитат (см. секцию 3) |
| 6 | Payload components per kind | QAPayload, FactPayload, ChunkPayload, ConversationEpisodePayload, CompiledArticlePayload |
| 9 | Lifecycle FSM (4 durable states) | Active / Superseded / Deprecated / Erased; lifecycle extension с anti-loop подсвинком через `UsageStatsComponent.cooldown_until_ms` (см. секцию 6) |
| 9.1 | Anti-loop подсвинок | self_echo_suppression в DecayAwareRetriever + AntiLoopCooldown фильтр; cooldown/soft_suppression хранятся в UsageStatsComponent (НЕ LifecycleState, НЕ инкрементит revision) |
| 12 | Round-trip тесты для default stacks | все payloads (write → close → reopen → verify) |

Дополнительные шаги (M2+): EventPayload (если потребуется), dedicated
Task/Decision/Procedure payload DBIs if measured access patterns justify them.

## 11. References

Внутренние документы:

- `guides/memory-stacks-roadmap.md` — ADR-001 (envelope + components), ADR-003 (profile/scope), ADR-004 (KnowledgeUnit миграция), ADR-005 (search text), ADR-008 (decay/anti-loop), ADR-011 (lifecycle FSM). `MemoryProfileSpec`, `MemoryStack`, physical manifest ownership, maturity levels.
- `guides/knowledge-base-roadmap.md` — `KnowledgeUnitEnvelope` contract, retrieval flow, `IComponentStore`/`IProjectionStore`, `SearchProjection` generation rules, `DecayAwareRetriever`, evaluation pipeline.
- `guides/lexical-search-roadmap.md` — BM25F по projections, field-weighted indexing, postings structure.
- `guides/optimization-roadmap.md` — vector storage per `(model_id, projection_kind)`, binary signature indexes, scope-aware secondary indexes.
- `guides/mdbx-containers-extension-tz.md` — `TypeDiscriminatedTable` для `unit_components`, `MultiTableWriter` для atomic coordinated writes, `ReverseIndexTable` для `metadata_filters`.
- `guides/compaction-roadmap.md` (future) — `episode_compaction`, `SummaryPromotionJob`, handoff structure.
- `guides/runtime-services-roadmap.md` (future) — PromptCache, AsyncIndexer, WriteGate.
- `guides/policies-roadmap.md` (future) — детальная спецификация DecayPolicy/WritePolicy/SpeakerScopePolicy с диапазонами и defaults.
- `guides/architecture.md` — 4-слойная модель, maturity levels.

External references (ai-agent-playbook):

- `concepts/rag-knowledge/Внешняя память LLM-агентов — система СВИНОПАС.md` — anti-loop / cooldown паттерны, lifecycle states.
- `concepts/llm-research/Сравнение подходов организации памяти и контекста LLM.md` — taxonomy memory levels (hot/warm/cold), retrieval composition.
- `concepts/ai-agents/AI-агенты и AI-VTuber — архитектурные паттерны из видео 2026.md` — hot/cold path separation, layered memory.
- `resources/llm-research/Memory for Autonomous LLM Agents survey — конспект.md` — write-read-manage loop, lifecycle management.
