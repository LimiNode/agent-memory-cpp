#include <agent_memory/domain/Artifact.hpp>
#include <agent_memory/domain/ByteView.hpp>
#include <agent_memory/domain/ExternalObjectRef.hpp>
#include <agent_memory/retrieval/RevisionBoundRetrieval.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <iterator>
#include <optional>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

// Review-only shapes. Nothing here opens an index, authorizes or returns a hit.
namespace {

namespace am = agent_memory;

struct DocumentOrdinal { std::uint32_t value; };
struct PrototypeId { std::uint32_t value; };
enum class Route { Postings, Flat, PrIvf, ModernR4 };
enum class Scorer { Bm25, Dot, Cosine, Int8Cosine, Tq1, Tq1Pq8, Lsq32 };
enum class Prefilter { IntervalAdcThq4 };
enum class Codec { Fp32, Int8, Thq4, Tq1, Tq1Pq8, Lsq32 };
enum class LayerId : std::uint32_t {};
enum class Layout { Blocks, DocMajor, RowKv };
enum class Fusion { None, Rrf60 };
enum class Coverage { Exhaustive, Approximate, Incomplete, Unknown };
enum class Failure {
    UnsupportedInput, UnsupportedProfile, BudgetExceeded, AuthorityUnavailable, InconsistentSnapshot, SourceUnavailable
};

bool same_digest(const am::BlobDigest& left, const am::BlobDigest& right) {
    return left.algorithm == right.algorithm && left.value == right.value;
}

am::BlobDigest fixture_digest(std::uint8_t marker) {
    am::BlobDigest digest;
    digest.value[0] = marker;
    return digest;
}

struct Space {
    am::EmbeddingModelInfo model;
    std::string_view recipe;
    am::BlobDigest model_digest;
    am::BlobDigest preprocessing_digest;
};

bool same_space(const Space& left, const Space& right) {
    return left.model.model_id == right.model.model_id && left.model.dimension == right.model.dimension &&
           left.model.normalized == right.model.normalized && left.recipe == right.recipe &&
           same_digest(left.model_digest, right.model_digest) &&
           same_digest(left.preprocessing_digest, right.preprocessing_digest);
}

struct QualifiedEmbedding {
    const am::Embedding& value;
    const Space& space;
};

struct SearchRequest {
    const am::RetrievalQuery& query;
    std::vector<QualifiedEmbedding> external_embeddings;
};

struct EncodedLayer {
    LayerId id;
    Codec codec;
    std::uint32_t codec_version;
    std::uint32_t row_bytes;
    am::BlobDigest codec_config;
    std::vector<am::BlobDigest> model_artifacts;
    std::vector<LayerId> dependencies;
};

struct LayerStorage {
    LayerId layer;
    Layout layout;
    std::uint32_t rows_per_value;
    std::uint32_t wire_version;
};

struct FilterStage {
    Prefilter scorer;
    LayerId layer;
    std::size_t shortlist;
};

struct Arm {
    Route route;
    const Space* input_space;
    std::optional<FilterStage> prefilter;
    std::optional<LayerId> final_layer;
    Scorer final_scorer;
};

struct ConfiguredProfile {
    Arm first;
    std::optional<Arm> second;
    Fusion fusion;
    std::vector<EncodedLayer> layers;
    std::vector<LayerStorage> storage;
    am::BlobDigest identity{};
};

struct Generation {
    std::string_view index_incarnation;
    std::uint64_t number;
    am::BlobDigest profile;
    am::BlobDigest manifest;
};

bool same_generation(const Generation& left, const Generation& right) {
    return left.index_incarnation == right.index_incarnation && left.number == right.number &&
           same_digest(left.profile, right.profile) && same_digest(left.manifest, right.manifest);
}

// Reservation units are separate. Target, overshoot, and K are not allowances.
enum Work : std::size_t {
    Postings, Addresses, Representatives, UniqueCandidates, ScoredRows, ScoreCoordinates, CodeBytes,
    DecodedBytes, MetadataBytes, CasOpens, OutputBytes, ScratchBytes, WorkCount
};
using WorkVector = std::array<std::size_t, WorkCount>;
struct OperationBudget {
    WorkVector remaining;

    bool charge(const WorkVector& required) {
        for(std::size_t i = 0; i != WorkCount; ++i)
            if(required[i] > remaining[i]) return false;
        for(std::size_t i = 0; i != WorkCount; ++i)
            remaining[i] -= required[i];
        return true;
    }
};

// One host-issued authorization and operation allowance across arms. This
// placeholder tests equality of evidence, not validity of a real host grant.
struct SelectionEvidence {
    Generation generation;
    am::ScopeId scope;
};

bool input_matches(const Arm& arm, const SearchRequest& request) {
    if(!arm.input_space) return !request.query.text.empty();
    for(const auto& input : request.external_embeddings) {
        if(same_space(*arm.input_space, input.space) && input.value.values.size() == input.space.model.dimension)
            return true;
    }
    return false;
}

bool valid_layer_map(const ConfiguredProfile& profile) {
    if(profile.layers.size() != profile.storage.size()) return false;
    for(auto layer = profile.layers.begin(); layer != profile.layers.end(); ++layer) {
        const auto seen = [&](LayerId id) {
            return std::any_of(profile.layers.begin(), layer, [id](const EncodedLayer& row) { return row.id == id; });
        };
        if(seen(layer->id) || !layer->row_bytes || !layer->codec_version ||
           !std::all_of(layer->dependencies.begin(), layer->dependencies.end(), seen)) return false;
        // A dependency must be an earlier layer; cycles and forward references
        // cannot be accepted by this small descriptor, without a graph executor.
        if(std::count_if(profile.storage.begin(), profile.storage.end(), [&](const LayerStorage& layout) {
               return layout.layer == layer->id && layout.rows_per_value != 0 && layout.wire_version != 0 &&
                      (layout.layout != Layout::RowKv || layout.rows_per_value == 1);
           }) != 1) return false;
    }
    const auto codec_for = [&](LayerId id) -> std::optional<Codec> {
        const auto found = std::find_if(profile.layers.begin(), profile.layers.end(),
                                        [id](const EncodedLayer& layer) { return layer.id == id; });
        return found == profile.layers.end() ? std::nullopt : std::optional<Codec>{found->codec};
    };
    const auto binds_arm = [&](const Arm& arm) {
        if(arm.prefilter && (codec_for(arm.prefilter->layer) != Codec::Thq4 || !arm.prefilter->shortlist))
            return false;
        if(arm.final_scorer == Scorer::Bm25) return !arm.final_layer;
        if(!arm.final_layer) return false;
        const auto codec = codec_for(*arm.final_layer);
        switch(arm.final_scorer) {
        case Scorer::Dot:
        case Scorer::Cosine: return codec == Codec::Fp32;
        case Scorer::Int8Cosine: return codec == Codec::Int8;
        case Scorer::Tq1: return codec == Codec::Tq1;
        case Scorer::Tq1Pq8: return codec == Codec::Tq1Pq8;
        case Scorer::Lsq32: return codec == Codec::Lsq32;
        default: return false;
        }
    };
    return static_cast<bool>(profile.second) == (profile.fusion != Fusion::None) &&
           binds_arm(profile.first) && (!profile.second || binds_arm(*profile.second));
}

std::optional<Failure> check_shape(const ConfiguredProfile& profile, const SearchRequest& request,
                                  const Generation& active, const SelectionEvidence& selected) {
    if(!valid_layer_map(profile)) return Failure::UnsupportedProfile;
    if(!same_digest(profile.identity, active.profile) || !same_generation(active, selected.generation))
        return Failure::InconsistentSnapshot;
    // Product execution would also bind the exact request, scope, profile,
    // routing influence and grants, and revalidate them at T1.
    if(!input_matches(profile.first, request) || (profile.second && !input_matches(*profile.second, request)))
        return Failure::UnsupportedInput;
    return std::nullopt;
}

// Keep ordinals local; resolve canonical/versioned identity before fusion.
template<class Score>
struct RankedRow { DocumentOrdinal ordinal; Score score; };
template<class Score>
struct CandidateBatch {
    Generation generation;
    Scorer scorer;
    Coverage coverage;
    std::vector<RankedRow<Score>> rows;
};

// The derived alternative models an exact dependency set, not a claim that
// durable storage alone proves episode admission or that a DTO is approved.
using Provenance = std::variant<am::ResourceRevisionRef, std::vector<am::ExternalObjectRef>>;
struct VerifiedHit {
    am::KnowledgeUnitId unit;
    am::ProjectionVersionRef projection;
    Provenance provenance;
    am::ByteBuffer bytes;
    std::optional<double> disclosed_score;
};
struct Success { Coverage coverage; std::vector<VerifiedHit> hits; };
struct Refused { Failure reason; };
using Response = std::variant<Success, Refused>;

static_assert(!std::is_convertible_v<DocumentOrdinal, am::KnowledgeUnitId>);
static_assert(!std::is_convertible_v<DocumentOrdinal, PrototypeId>);
static_assert(!std::is_constructible_v<Response, Refused, std::vector<VerifiedHit>>);

} // namespace

int main() {
    const Space space{{"model", 384}, "query/document", fixture_digest(1), fixture_digest(2)};
    auto other_model = space;
    other_model.model_digest = fixture_digest(3);
    auto other_recipe = space;
    other_recipe.preprocessing_digest = fixture_digest(4);
    const am::Embedding embedding{std::vector<float>(384)};
    const am::RetrievalQuery query{"search text", std::nullopt, 10, {}};
    const SearchRequest request{query, {{embedding, space}}};
    constexpr LayerId fp32_id{1}, thq_id{2}, tq_id{3}, pq_id{4}, int8_id{5}, lsq_id{6};
    const FilterStage filter{Prefilter::IntervalAdcThq4, thq_id, 128};
    const Arm bm25{Route::Postings, nullptr, std::nullopt, std::nullopt, Scorer::Bm25};
    const Arm dot{Route::Flat, &space, std::nullopt, fp32_id, Scorer::Dot};
    const Arm cosine{Route::Flat, &space, std::nullopt, fp32_id, Scorer::Cosine};
    const Arm ivf{Route::PrIvf, &space, filter, tq_id, Scorer::Tq1};
    const Arm r4{Route::ModernR4, &space, filter, pq_id, Scorer::Tq1Pq8};
    const Arm direct{Route::ModernR4, &space, std::nullopt, int8_id, Scorer::Int8Cosine};
    const Arm lsq{Route::Flat, &space, std::nullopt, lsq_id, Scorer::Lsq32};
    const EncodedLayer thq{thq_id, Codec::Thq4, 1, 96, fixture_digest(5), {fixture_digest(6)}, {}};
    const EncodedLayer tq{tq_id, Codec::Tq1, 1, 52, fixture_digest(7), {fixture_digest(8)}, {thq_id}};
    const EncodedLayer pq{pq_id, Codec::Tq1Pq8, 1, 64, fixture_digest(9),
                         {fixture_digest(8), fixture_digest(10)}, {thq_id}};
    const EncodedLayer compact_lsq{lsq_id, Codec::Lsq32, 1, 36, fixture_digest(11), {fixture_digest(12)}, {thq_id}};
    const LayerStorage with_thq{thq_id, Layout::DocMajor, 64, 1};
    ConfiguredProfile profiles[] {
        {bm25, std::nullopt, Fusion::None, {}, {}},
        {dot, std::nullopt, Fusion::None, {{fp32_id, Codec::Fp32, 1, 1536, fixture_digest(13), {}, {}}},
         {{fp32_id, Layout::Blocks, 64, 1}}},
        {cosine, std::nullopt, Fusion::None, {{fp32_id, Codec::Fp32, 1, 1536, fixture_digest(13), {}, {}}},
         {{fp32_id, Layout::Blocks, 64, 1}}},
        {ivf, std::nullopt, Fusion::None, {thq, tq}, {with_thq, {tq_id, Layout::RowKv, 1, 1}}},
        {r4, std::nullopt, Fusion::None, {thq, pq}, {with_thq, {pq_id, Layout::RowKv, 1, 1}}},
        {direct, std::nullopt, Fusion::None, {{int8_id, Codec::Int8, 1, 392, fixture_digest(14), {}, {}}},
         {{int8_id, Layout::Blocks, 64, 1}}},
        {lsq, std::nullopt, Fusion::None, {thq, compact_lsq}, {with_thq, {lsq_id, Layout::RowKv, 1, 1}}},
        {bm25, r4, Fusion::Rrf60, {thq, pq}, {with_thq, {pq_id, Layout::RowKv, 1, 1}}},
    };

    for(std::size_t i = 0; i < std::size(profiles); ++i) {
        auto& profile = profiles[i];
        profile.identity = fixture_digest(static_cast<std::uint8_t>(20 + i));
        const Generation active{"fixture-index-incarnation", 1, profile.identity,
                                fixture_digest(static_cast<std::uint8_t>(40 + i))};
        const SelectionEvidence allowed{active, {}};
        if(check_shape(profile, request, active, allowed)) return 1;
        auto wrong_generation = allowed;
        wrong_generation.generation.manifest = fixture_digest(60);
        if(check_shape(profile, request, active, wrong_generation) != Failure::InconsistentSnapshot) return 2;
        auto wrong_incarnation = allowed;
        wrong_incarnation.generation.index_incarnation = "replacement";
        if(check_shape(profile, request, active, wrong_incarnation) != Failure::InconsistentSnapshot) return 3;
        if(i != 0 && (check_shape(profile, {query, {{embedding, other_model}}}, active, allowed) !=
                         Failure::UnsupportedInput ||
                      check_shape(profile, {query, {{embedding, other_recipe}}}, active, allowed) !=
                         Failure::UnsupportedInput)) return 4;
    }

    auto invalid_layers = profiles[4];
    std::swap(invalid_layers.layers[0], invalid_layers.layers[1]);
    if(valid_layer_map(invalid_layers)) return 7;
    invalid_layers = profiles[4];
    invalid_layers.layers.front().dependencies.push_back(thq_id);
    if(valid_layer_map(invalid_layers)) return 8;
    invalid_layers = profiles[4];
    invalid_layers.storage.back().rows_per_value = 32;
    if(valid_layer_map(invalid_layers)) return 9;
    invalid_layers = profiles[4];
    invalid_layers.first.final_layer = thq_id;
    if(valid_layer_map(invalid_layers)) return 10;

    // Two instances of the same codec, not two aliases for one model or one
    // query input. The application-level request type does not change.
    constexpr LayerId other_fp32_id{7};
    auto other_dot = dot;
    other_dot.input_space = &other_model;
    other_dot.final_layer = other_fp32_id;
    auto two_spaces = profiles[1];
    two_spaces.second = other_dot;
    two_spaces.fusion = Fusion::Rrf60;
    two_spaces.layers.push_back({other_fp32_id, Codec::Fp32, 1, 1536, fixture_digest(15), {}, {}});
    two_spaces.storage.push_back({other_fp32_id, Layout::Blocks, 64, 1});
    const Generation split{"two-spaces", 1, two_spaces.identity, fixture_digest(61)};
    if(check_shape(two_spaces, request, split, {split, {}}) != Failure::UnsupportedInput ||
       check_shape(two_spaces, {query, {{embedding, space}, {embedding, other_model}}}, split, {split, {}}))
        return 11;

    OperationBudget shared{};
    shared.remaining[CodeBytes] = 1000000;
    shared.remaining[MetadataBytes] = 4096;
    WorkVector lexical_work{};
    lexical_work[MetadataBytes] = 3000;
    WorkVector dense_work{};
    dense_work[MetadataBytes] = 2000;
    dense_work[CodeBytes] = 384;
    if(!shared.charge(lexical_work) || shared.charge(dense_work) ||
       shared.remaining[CodeBytes] != 1000000 || shared.remaining[MetadataBytes] != 1096) return 5;

    const Response denied = Refused{Failure::BudgetExceeded};
    const Response approximate_empty = Success{Coverage::Approximate, {}};
    const VerifiedHit derived_shape{{}, {}, std::vector<am::ExternalObjectRef>{}, {}, std::nullopt};
    if(!std::holds_alternative<Refused>(denied) ||
       std::get<Success>(approximate_empty).coverage == Coverage::Exhaustive ||
       derived_shape.disclosed_score ||
       !std::holds_alternative<std::vector<am::ExternalObjectRef>>(derived_shape.provenance)) return 6;

    std::cout << "configured C++17 profile shapes and rejection controls passed; no search backend executed\n";
}
