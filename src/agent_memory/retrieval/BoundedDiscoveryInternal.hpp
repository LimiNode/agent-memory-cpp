#pragma once
#ifndef AGENT_MEMORY_HEADER_RETRIEVAL_BOUNDED_DISCOVERY_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_RETRIEVAL_BOUNDED_DISCOVERY_INTERNAL_HPP_INCLUDED

#include <agent_memory/domain/Artifact.hpp>
#include <agent_memory/domain/KnowledgeUnit.hpp>
#include <agent_memory/domain/SearchProjection.hpp>
#include <agent_memory/lexical/Lexical.hpp>
#include <agent_memory/retrieval/Retrieval.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

// Private research slice. A discovery order is not authority or evidence.
namespace agent_memory::bounded_discovery {

enum class Route { Postings, Flat, PrIvf, ModernR4, TypedReferences };
enum class Scorer {
    Bm25, Bm25Plus, Bm25L, Bm25F, RoleMatch, Dot, Cosine, Int8Direct, Int8Cosine,
    Tq1Cosine, Tq1Pq8, Lsq32, Lsq48, Plsq4, Plsq6, Rslm1ScaledDot
};
enum class Prefilter { IntervalAdcThq4 };
enum class Codec { Fp32, Int8Direct, Int8WithNorm, Thq4, Tq1, Tq1Pq8, Lsq32, Lsq48, Plsq4, Plsq6, Rslm1 };
enum class LayerId : std::uint32_t {};
enum class Layout { Blocks, DocMajor, RowKv };
enum class Fusion { None, Rrf60, BestRank };
enum class Coverage { Exhaustive, Approximate, Incomplete, Unknown };
enum class Failure {
    UnsupportedInput, UnsupportedProfile, BudgetExceeded, AuthorityUnavailable, InconsistentSnapshot, SourceUnavailable
};

// Review-only lowering of the roadmap types. The request owns all inputs.
// QueryVariant (text, transformer, weight) becomes one labelled branch, not
// a second retrieval API or independent evidence about the answer.
enum class Derivation { Original, Rewrite, Decomposition, Hyde, GraphDerived };
struct QueryBranch {
    std::string id, text;
    Derivation derivation;
    std::string parent;
    std::size_t candidates;
};
struct BoundedQueryPlan {
    std::vector<QueryBranch> branches;
    std::size_t max_branches, total_candidates;
};
struct Space {
    EmbeddingModelInfo model;
    std::string recipe;
    BlobDigest model_digest, preprocessing_digest;
};

struct QualifiedEmbedding {
    std::string request_id, branch, source_text;
    Space space;
    Embedding value;
};
struct SearchRequest {
    std::string request_id;
    RetrievalQuery query;
    BoundedQueryPlan plan;
    std::vector<QualifiedEmbedding> external_embeddings;
};

struct ThqRecipe {
    BlobDigest producer, transform, thresholds;
    std::uint32_t ordinal_version;
};
struct EncodedLayer {
    LayerId id;
    Codec codec;
    Space space;
    std::uint32_t row_bytes;
    BlobDigest producer; // recipe/version and required fitted artifact set
    std::optional<ThqRecipe> thq;
    std::optional<LayerId> base;
};
struct LayerStorage {
    LayerId layer;
    Layout layout;
    std::uint32_t rows_per_value, wire_version;
    // Absent: resident layer. Present: require this independent FP32 snapshot.
    std::optional<BlobDigest> exact_source = {};
};
// Only the specific addressing controls in the paired routing study.
// Changing address representation never silently changes the final layer.
enum class Coarse { Fp32Dot, ThqInterval, Tq1Pq8RawDot };
enum class Fine { SharedInt8Dot, SharedFp16Dot, SharedFp32Dot };
struct RoutingScores {
    BlobDigest topology, coarse_parameters;
    Coarse coarse;
    std::optional<Fine> fine; // R4 only: maximum over up to 32 document rows
    std::optional<BlobDigest> fine_parameters;
};
struct FilterStage {
    Prefilter scorer;
    LayerId layer;
    std::size_t shortlist;
    BlobDigest parameters;
};
struct Arm {
    std::string branch, index;
    Route route;
    std::optional<Space> input_space;
    std::optional<FilterStage> prefilter;
    std::optional<LayerId> final_layer;
    Scorer final_scorer;
    std::optional<BlobDigest> field_schema = {};
    std::size_t candidates = 32;
    BlobDigest parameters = {}; // scorer-specific identity, not a row codec
    std::optional<RoutingScores> routing = {};
    std::optional<Bm25Options> bm25 = {};
    std::optional<double> delta = {}; // Required for Plus or L only.
};
struct IndexBuild {
    std::vector<EncodedLayer> layers;
    std::vector<LayerStorage> storage;
};
struct FusionGroup {
    std::vector<std::size_t> arms; // positions in the selected profile
    Fusion fusion;
    std::size_t candidates;
};
struct ConfiguredProfile {
    std::vector<Arm> arms;
    Fusion fusion;
    IndexBuild build;
    std::size_t hydration_limit;
    std::optional<std::size_t> external_reranker_limit;
    // Last arm consumes the bounded fused window; it cannot add a candidate.
    std::size_t rerank_window = 0;
    // Empty groups and zero fused_limit preserve the flat control.
    std::vector<FusionGroup> groups = {};
    std::size_t fused_limit = 0;
};

struct Generation {
    std::string index, incarnation;
    std::uint64_t number;
    BlobDigest profile, manifest, ordinal_map;
    std::vector<LayerId> installed;
    std::optional<BlobDigest> topology = {};
};

// A stage declares its simultaneous live set, including LUTs retained from
// previous stages. Work is cumulative; stage peaks are not summed over time.
enum Work : std::size_t {
    Postings, Addresses, Representatives, UniqueCandidates, ScoredRows, ScoreCoordinates, CodeBytes,
    DecodedBytes, MetadataBytes, CasOpens, OutputBytes, FusionVotes, WorkCount
};
using WorkVector = std::array<std::size_t, WorkCount>;
struct OperationBudget {
    WorkVector remaining;
    std::size_t capacity, peak = 0;
    bool charge(const WorkVector& work, std::size_t scratch, std::size_t live_models);
};

// The trusted side is supplied separately. Equality to these owned fixtures
// is a control for substitution, not proof of producer or host authority.
struct ResolvedRetrievalPlan {
    std::uint64_t operation, frontier;
    std::string request_id, scope;
    std::vector<Generation> indexes;
    ConfiguredProfile profile;
    SearchRequest bound_request;
};

using Unit = std::uint64_t;
// Published separately from the grant partition. An explicitly empty
// postings population is different from not providing its membership.
struct PostingBinding { ProjectionVersionRef version; ContentHash content; };
struct PostingMembers {
    std::vector<Generation> indexes;
    std::map<Unit, PostingBinding> rows;
};

struct SelectionEvidence {
    const ResolvedRetrievalPlan approved;
    const std::optional<PostingMembers> postings;
    bool consume() { return !std::exchange(m_consumed, true); }
    explicit SelectionEvidence(ResolvedRetrievalPlan proof, std::optional<PostingMembers> members = {})
        : approved(std::move(proof)), postings(std::move(members)) {}
    SelectionEvidence(const SelectionEvidence&) = delete;
    SelectionEvidence& operator=(const SelectionEvidence&) = delete;
private:
    bool m_consumed = false;
};

// Window owned by a trusted read fixture, not user-supplied access flags.
// Positions and float scores never cross an index boundary as identities.
using Order = std::vector<Unit>;
struct InputRow {
    KnowledgeUnitEnvelope unit;
    SearchProjection projection;
    std::map<LayerId, Embedding> vectors;
};
struct Grant { ProjectionVersionRef version; ContentHash content; bool allowed; };
// Selected independently of the payload and of permission to read it.
// The digest covers this process's FP32 bytes, not a persisted encoding.
struct VectorBinding {
    ProjectionVersionRef version;
    ContentHash content;
    BlobDigest bytes;
};
struct LayerBindings {
    BlobDigest producer;
    std::vector<Generation> owners; // independent publication, one per installing index
    std::map<Unit, VectorBinding> rows;
    std::optional<BlobDigest> exact_source = {};
};
struct Population {
    std::uint64_t frontier;
    std::vector<Generation> indexes;
    std::vector<InputRow> rows;
    std::map<Unit, Grant> grants;
    std::map<LayerId, LayerBindings> bindings;
    std::map<LayerId, std::map<Unit, Embedding>> detached = {};
};
// In live.profile.arms order, including a downstream reranker. Never
// forward these local floats as a public or cross-route relevance score.
struct RankedUnit { Unit id; float score; std::uint32_t rank; };
struct Discovery {
    Order order;
    Coverage coverage;
    std::vector<std::vector<RankedUnit>> ranks;
    std::vector<Order> groups = {}; // clipped, in profile order
    Order before_rerank = {}; // retained for a grouped downstream pass only
};
using Attempt = std::variant<Discovery, Failure>;

[[nodiscard]] bool valid_layer_map(const ConfiguredProfile& p);
[[nodiscard]] std::set<LayerId> needed(const ConfiguredProfile& p, const std::string& index);
[[nodiscard]] std::optional<Failure> check_shape(const ConfiguredProfile& p,
    const SearchRequest& request, const ResolvedRetrievalPlan& active, SelectionEvidence& selected);

// Uses one operation-scoped selection and cumulative caller budget. An
// unsuccessful attempt returns no identities. Only the exact in-memory
// routes execute; the remaining profiles are shape checks.
[[nodiscard]] Attempt discover(const SearchRequest& request, const ResolvedRetrievalPlan& live,
    SelectionEvidence& selected, const Population& window, OperationBudget& budget);

} // namespace agent_memory::bounded_discovery

#endif
