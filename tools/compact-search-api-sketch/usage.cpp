#include <agent_memory/domain/Artifact.hpp>
#include <agent_memory/domain/ByteView.hpp>
#include <agent_memory/domain/ExternalObjectRef.hpp>
#include <agent_memory/retrieval/RevisionBoundRetrieval.hpp>
#include <agent_memory/storage/IDerivedPublicationStore.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <cmath>
#include <string>
#include <utility>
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
enum class Route { Postings, Flat, PrIvf, ModernR4, TypedReferences };
enum class Scorer {
    Bm25, Bm25Plus, Bm25L, Bm25F, RoleMatch, Dot, Cosine, Int8Direct, Int8Cosine,
    Tq1Cosine, Tq1Pq8, Lsq32, Lsq48, Plsq4, Plsq6, Rslm1ScaledDot
};
enum class Prefilter { IntervalAdcThq4 };
enum class Codec { Fp32, Int8Direct, Int8WithNorm, Thq4, Tq1, Tq1Pq8, Lsq32, Lsq48, Plsq4, Plsq6, Rslm1 };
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
    am::EmbeddingModelInfo model;
    std::string recipe;
    am::BlobDigest model_digest, preprocessing_digest;
};

bool same_space(const Space& a, const Space& b) {
    return a.model.model_id == b.model.model_id && a.model.dimension == b.model.dimension &&
           a.model.max_tokens == b.model.max_tokens && a.model.normalized == b.model.normalized &&
           a.model.similarity_metric == b.model.similarity_metric && a.model.pooling_mode == b.model.pooling_mode &&
           a.recipe == b.recipe && same_digest(a.model_digest, b.model_digest) &&
           same_digest(a.preprocessing_digest, b.preprocessing_digest);
}

struct QualifiedEmbedding {
    std::string request_id, branch, source_text;
    Space space;
    am::Embedding value;
};
struct SearchRequest {
    std::string request_id;
    am::RetrievalQuery query;
    BoundedQueryPlan plan;
    std::vector<QualifiedEmbedding> external_embeddings;
};

struct ThqRecipe {
    am::BlobDigest producer, transform, thresholds;
    std::uint32_t ordinal_version;
};
bool compatible(const ThqRecipe& a, const ThqRecipe& b) {
    return a.ordinal_version && a.ordinal_version == b.ordinal_version &&
           same_digest(a.producer, b.producer) && same_digest(a.transform, b.transform) &&
           same_digest(a.thresholds, b.thresholds);
}
struct EncodedLayer {
    LayerId id;
    Codec codec;
    Space space;
    std::uint32_t row_bytes;
    am::BlobDigest producer; // recipe/version and required fitted artifact set
    std::optional<ThqRecipe> thq;
    std::optional<LayerId> base;
};
struct LayerStorage {
    LayerId layer;
    Layout layout;
    std::uint32_t rows_per_value, wire_version;
};
struct FilterStage {
    Prefilter scorer;
    LayerId layer;
    std::size_t shortlist;
};
struct Arm {
    std::string branch, index;
    Route route;
    std::optional<Space> input_space;
    std::optional<FilterStage> prefilter;
    std::optional<LayerId> final_layer;
    Scorer final_scorer;
    std::optional<am::BlobDigest> field_schema = {};
};
struct ConfiguredProfile {
    std::vector<Arm> arms;
    Fusion fusion;
    std::vector<EncodedLayer> layers;
    std::vector<LayerStorage> storage;
    std::size_t hydration_limit;
    std::optional<std::size_t> external_reranker_limit;
};

struct Generation {
    std::string index, incarnation;
    std::uint64_t number;
    am::BlobDigest profile, manifest;
};
bool same_generation(const Generation& a, const Generation& b) {
    return a.index == b.index && a.incarnation == b.incarnation && a.number == b.number &&
           same_digest(a.profile, b.profile) && same_digest(a.manifest, b.manifest);
}

// A stage declares its simultaneous live set, including LUTs retained from
// previous stages. Work is cumulative; stage peaks are not summed over time.
enum Work : std::size_t {
    Postings, Addresses, Representatives, UniqueCandidates, ScoredRows, ScoreCoordinates, CodeBytes,
    DecodedBytes, MetadataBytes, CasOpens, OutputBytes, WorkCount
};
using WorkVector = std::array<std::size_t, WorkCount>;
struct OperationBudget {
    WorkVector remaining;
    std::size_t capacity, peak = 0;
    bool charge(const WorkVector& work, std::size_t scratch, std::size_t live_models) {
        if(scratch > capacity || live_models > capacity - scratch) return false;
        for(std::size_t i = 0; i != WorkCount; ++i)
            if(work[i] > remaining[i]) return false;
        for(std::size_t i = 0; i != WorkCount; ++i) remaining[i] -= work[i];
        peak = std::max(peak, scratch + live_models);
        return true;
    }
};

bool valid_plan(const SearchRequest& request) {
    const auto& plan = request.plan;
    if(request.request_id.empty() || request.query.embedding || plan.branches.empty() ||
       plan.max_branches > 8 || plan.branches.size() > plan.max_branches) return false;
    auto remaining = plan.total_candidates;
    for(auto b = plan.branches.begin(); b != plan.branches.end(); ++b) {
        const auto seen = [&](const std::string& id) {
            return std::any_of(plan.branches.begin(), b, [&](const auto& earlier) { return earlier.id == id; });
        };
        if(b->id.empty() || b->text.empty() || seen(b->id) || !b->candidates || b->candidates > remaining)
            return false;
        remaining -= b->candidates;
        if(b == plan.branches.begin()) {
            if(b->derivation != Derivation::Original || !b->parent.empty() || b->text != request.query.text)
                return false;
        } else if(b->derivation == Derivation::Original || !seen(b->parent)) return false;
    }
    return true;
}

bool present(const am::BlobDigest& digest) {
    return digest.algorithm == am::BlobDigestAlgorithm::Sha256 &&
           std::any_of(digest.value.begin(), digest.value.end(), [](auto byte) { return byte != 0; });
}

const EncodedLayer* find_layer(const ConfiguredProfile& p, LayerId id) {
    for(const auto& layer : p.layers) if(layer.id == id) return &layer;
    return nullptr;
}

bool valid_layer_map(const ConfiguredProfile& p) {
    if(p.layers.size() > 32 || p.layers.size() != p.storage.size() || p.arms.empty() ||
       p.arms.size() > 16 || (p.arms.size() > 1) != (p.fusion == Fusion::Rrf60)) return false;
    for(const auto& l : p.layers) {
        if(find_layer(p, l.id) != &l || l.id == LayerId{} || !present(l.producer) ||
           l.space.model.dimension != 384 || l.space.recipe.empty() || !present(l.space.model_digest) ||
           !present(l.space.preprocessing_digest)) return false;
        if(std::count_if(p.storage.begin(), p.storage.end(), [&](const LayerStorage& layout) {
               return layout.layer == l.id && layout.rows_per_value && layout.wire_version &&
                      (layout.layout != Layout::RowKv || layout.rows_per_value == 1);
           }) != 1) return false;
        // These are the D=384 historical side widths, not independent payloads.
        std::size_t width = 0;
        switch(l.codec) {
        case Codec::Fp32: width = 1536; break;
        case Codec::Int8Direct: width = 384; break;
        case Codec::Int8WithNorm: width = 392; break;
        case Codec::Thq4: width = 96; break;
        case Codec::Tq1: width = 60; break; // sign + scale + independent binary64 norm
        case Codec::Tq1Pq8: width = 64; break;
        case Codec::Lsq32:
        case Codec::Plsq4: width = 36; break;
        case Codec::Lsq48:
        case Codec::Plsq6:
        case Codec::Rslm1: width = 52; break;
        }
        const bool residual = l.codec != Codec::Fp32 && l.codec != Codec::Thq4 &&
                              l.codec != Codec::Int8Direct && l.codec != Codec::Int8WithNorm;
        if(!width || width != l.row_bytes || residual != l.base.has_value() ||
           (residual || l.codec == Codec::Thq4) != l.thq.has_value()) return false;
        if(l.thq && (!l.thq->ordinal_version || !present(l.thq->thresholds) ||
                     !present(l.thq->producer) || !present(l.thq->transform))) return false;
        if(l.codec == Codec::Thq4 && !same_digest(l.producer, l.thq->producer)) return false;
        if(l.base) {
            const auto* base = find_layer(p, *l.base);
            if(!base || base >= &l || base->codec != Codec::Thq4 || !base->thq ||
               !same_space(l.space, base->space) || !compatible(*l.thq, *base->thq)) return false;
        }
    }
    for(const auto& arm : p.arms) {
        if(arm.index.empty()) return false;
        if(arm.route == Route::Postings || arm.route == Route::TypedReferences) {
            const auto scorer = arm.final_scorer;
            const bool lexical = scorer == Scorer::Bm25 || scorer == Scorer::Bm25Plus ||
                                 scorer == Scorer::Bm25L || scorer == Scorer::Bm25F;
            if(arm.route == Route::Postings ? !lexical : scorer != Scorer::RoleMatch) return false;
            if((scorer == Scorer::Bm25F) != arm.field_schema.has_value() ||
               (arm.field_schema && !present(*arm.field_schema)) ||
               arm.final_layer || arm.input_space || arm.prefilter) return false;
            continue;
        }
        if(arm.field_schema || !arm.final_layer || !arm.input_space) return false;
        const auto* layer = find_layer(p, *arm.final_layer);
        if(!layer || !same_space(*arm.input_space, layer->space)) return false;
        if(arm.prefilter) {
            const auto* filter = find_layer(p, arm.prefilter->layer);
            if(!filter || filter->codec != Codec::Thq4 || !arm.prefilter->shortlist ||
               !same_space(filter->space, layer->space) || (layer->base && *layer->base != filter->id))
                return false;
        }
        switch(arm.final_scorer) {
        case Scorer::Dot:
        case Scorer::Cosine: if(layer->codec != Codec::Fp32) return false; break;
        case Scorer::Int8Direct: if(layer->codec != Codec::Int8Direct) return false; break;
        case Scorer::Int8Cosine: if(layer->codec != Codec::Int8WithNorm) return false; break;
        case Scorer::Tq1Cosine: if(layer->codec != Codec::Tq1) return false; break;
        case Scorer::Tq1Pq8: if(layer->codec != Codec::Tq1Pq8) return false; break;
        case Scorer::Lsq32: if(layer->codec != Codec::Lsq32) return false; break;
        case Scorer::Lsq48: if(layer->codec != Codec::Lsq48) return false; break;
        case Scorer::Plsq4: if(layer->codec != Codec::Plsq4) return false; break;
        case Scorer::Plsq6: if(layer->codec != Codec::Plsq6) return false; break;
        case Scorer::Rslm1ScaledDot: if(layer->codec != Codec::Rslm1) return false; break;
        default: return false;
        }
    }
    return true;
}

// A separately resolved snapshot owns the full configuration. A valid
// alternative with the same storage layout is not the selected one.
bool same_profile(const ConfiguredProfile& a, const ConfiguredProfile& b) {
    const auto arm = [](const Arm& x, const Arm& y) {
        return x.branch == y.branch && x.index == y.index && x.route == y.route &&
               x.final_scorer == y.final_scorer && x.final_layer == y.final_layer &&
               bool(x.field_schema) == bool(y.field_schema) &&
               (!x.field_schema || same_digest(*x.field_schema, *y.field_schema)) &&
               bool(x.input_space) == bool(y.input_space) &&
               (!x.input_space || same_space(*x.input_space, *y.input_space)) &&
               bool(x.prefilter) == bool(y.prefilter) &&
               (!x.prefilter || (x.prefilter->layer == y.prefilter->layer &&
                 x.prefilter->scorer == y.prefilter->scorer && x.prefilter->shortlist == y.prefilter->shortlist));
    };
    const auto layer = [](const EncodedLayer& x, const EncodedLayer& y) {
        return x.id == y.id && x.codec == y.codec && same_space(x.space, y.space) &&
               x.row_bytes == y.row_bytes && same_digest(x.producer, y.producer) && x.base == y.base &&
               bool(x.thq) == bool(y.thq) && (!x.thq || compatible(*x.thq, *y.thq));
    };
    const auto layout = [](const LayerStorage& x, const LayerStorage& y) {
        return x.layer == y.layer && x.layout == y.layout && x.rows_per_value == y.rows_per_value &&
               x.wire_version == y.wire_version;
    };
    return a.fusion == b.fusion && a.hydration_limit == b.hydration_limit &&
           a.external_reranker_limit == b.external_reranker_limit &&
           std::equal(a.arms.begin(), a.arms.end(), b.arms.begin(), b.arms.end(), arm) &&
           std::equal(a.layers.begin(), a.layers.end(), b.layers.begin(), b.layers.end(), layer) &&
           std::equal(a.storage.begin(), a.storage.end(), b.storage.begin(), b.storage.end(), layout);
}

// The trusted side is supplied separately. Equality to these owned fixtures
// is a control for substitution, not proof of producer or host authority.
struct ResolvedRetrievalPlan {
    std::uint64_t operation, frontier;
    std::string request_id, scope;
    std::vector<Generation> indexes;
    ConfiguredProfile profile;
    SearchRequest bound_request;
};

bool same_inputs(const SearchRequest& request, const SearchRequest& bound_request) {
    const auto& q = request.query;
    const auto& approved = bound_request.query;
    const auto& branches = request.plan.branches;
    if(request.request_id != bound_request.request_id || q.text != approved.text || q.limit != approved.limit ||
       approved.embedding || request.plan.max_branches != bound_request.plan.max_branches ||
       request.plan.total_candidates != bound_request.plan.total_candidates ||
       branches.size() != bound_request.plan.branches.size() ||
       !std::equal(branches.begin(), branches.end(), bound_request.plan.branches.begin(),
                   [](const QueryBranch& a, const QueryBranch& b) {
           return a.id == b.id && a.text == b.text && a.derivation == b.derivation &&
                  a.parent == b.parent && a.candidates == b.candidates;
       }) || !std::equal(q.metadata_filters.begin(), q.metadata_filters.end(),
                         approved.metadata_filters.begin(), approved.metadata_filters.end(),
                         [](const auto& a, const auto& b) { return a.key == b.key && a.value == b.value; }))
        return false;
    const auto& expected = bound_request.external_embeddings;
    if(request.external_embeddings.size() != expected.size() || expected.size() > 16) return false;
    for(std::size_t i = 0; i != expected.size(); ++i) {
        const auto& input = request.external_embeddings[i];
        const auto& bound = expected[i];
        if(input.request_id != request.request_id || input.request_id != bound.request_id ||
           input.branch != bound.branch || input.source_text != bound.source_text ||
           !same_space(input.space, bound.space) || input.value.values.size() != input.space.model.dimension ||
           input.value.values != bound.value.values ||
           !std::all_of(input.value.values.begin(), input.value.values.end(),
                        [](float v) { return std::isfinite(v); })) return false;
    }
    return true;
}

bool matches(const SearchRequest& request, const Arm& arm) {
    for(const auto& branch : request.plan.branches) {
        if(branch.id != arm.branch) continue;
        if(arm.prefilter && arm.prefilter->shortlist > branch.candidates) return false;
        if(!arm.input_space) return true;
        return std::count_if(request.external_embeddings.begin(), request.external_embeddings.end(),
                             [&](const QualifiedEmbedding& e) {
            return e.branch == branch.id && e.source_text == branch.text && same_space(e.space, *arm.input_space);
        }) == 1;
    }
    return false;
}

struct SelectionEvidence {
    const ResolvedRetrievalPlan approved;
    bool consume() { return !std::exchange(consumed, true); }
    explicit SelectionEvidence(ResolvedRetrievalPlan proof) : approved(std::move(proof)) {}
    SelectionEvidence(const SelectionEvidence&) = delete;
    SelectionEvidence& operator=(const SelectionEvidence&) = delete;
private:
    bool consumed = false;
};

std::optional<Failure> check_shape(const ConfiguredProfile& p, const SearchRequest& request,
                                  const ResolvedRetrievalPlan& active, SelectionEvidence& selected) {
    if(!selected.consume()) return Failure::AuthorityUnavailable;
    if(!valid_layer_map(p)) return Failure::UnsupportedProfile;
    const auto& proof = selected.approved;
    if(!valid_plan(request) || !same_inputs(request, proof.bound_request) ||
       !same_inputs(request, active.bound_request)) return Failure::UnsupportedInput;
    if(!active.operation || active.operation != proof.operation || active.scope.empty() ||
       active.scope != proof.scope || active.request_id != request.request_id ||
       active.request_id != proof.request_id || !active.frontier || active.frontier != proof.frontier ||
       active.indexes.size() != proof.indexes.size() || active.indexes.size() > p.arms.size() ||
       !std::equal(active.indexes.begin(), active.indexes.end(), proof.indexes.begin(), same_generation))
        return Failure::InconsistentSnapshot;
    for(const auto& gen : active.indexes) {
        if(gen.incarnation.empty() || !gen.number || !present(gen.profile) || !present(gen.manifest) ||
           std::none_of(p.arms.begin(), p.arms.end(), [&](const Arm& arm) { return arm.index == gen.index; }))
            return Failure::InconsistentSnapshot;
    }
    for(const auto& arm : p.arms) {
        if(!matches(request, arm)) return Failure::UnsupportedInput;
        if(std::count_if(active.indexes.begin(), active.indexes.end(),
                         [&](const Generation& g) { return g.index == arm.index; }) != 1)
            return Failure::InconsistentSnapshot;
    }
    for(const auto* chosen : {&proof, &active}) {
        if(!same_profile(p, chosen->profile)) return Failure::InconsistentSnapshot;
    }
    if(request.query.limit > p.hydration_limit ||
       (p.external_reranker_limit && request.query.limit > *p.external_reranker_limit))
        return Failure::BudgetExceeded;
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
using Provenance = std::variant<am::ResourceRevisionRef, std::vector<am::ExternalObjectRef>, am::DerivedPublication>;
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
    const auto d = fixture_digest;
    const Space a{{"model", 384}, "query/document", d(1), d(2)};
    Space b = a;
    b.model_digest = d(3);
    const ThqRecipe recipe{d(4), d(5), d(6), 1};
    constexpr LayerId fp{1}, thq{2}, tq{3}, pq{4}, i8{5}, lsq{6}, fp_b{7};
    const FilterStage filter{Prefilter::IntervalAdcThq4, thq, 128};
    const Arm bm25{"q", "lex", Route::Postings, {}, {}, {}, Scorer::Bm25};
    const Arm dot{"q", "dense-a", Route::Flat, a, {}, fp, Scorer::Dot};
    const Arm cosine{"q", "dense-a", Route::Flat, a, {}, fp, Scorer::Cosine};
    const Arm ivf{"q", "ivf", Route::PrIvf, a, filter, tq, Scorer::Tq1Cosine};
    const Arm r4{"q", "r4", Route::ModernR4, a, filter, pq, Scorer::Tq1Pq8};
    const Arm direct{"q", "r4", Route::ModernR4, a, {}, i8, Scorer::Int8Direct};
    const Arm flat{"q", "lsq", Route::Flat, a, {}, lsq, Scorer::Lsq32};
    const EncodedLayer shared{thq, Codec::Thq4, a, 96, d(4), recipe, {}};
    const EncodedLayer residual{pq, Codec::Tq1Pq8, a, 64, d(7), recipe, thq};
    const EncodedLayer additive{lsq, Codec::Lsq32, a, 36, d(8), recipe, thq};
    const EncodedLayer plain{fp, Codec::Fp32, a, 1536, d(9), {}, {}};
    const auto profile = [](std::vector<Arm> arms, std::vector<EncodedLayer> layers) {
        const auto fusion = arms.size() > 1 ? Fusion::Rrf60 : Fusion::None;
        ConfiguredProfile p{std::move(arms), fusion, std::move(layers), {}, 64, 32};
        for(const auto& l : p.layers) p.storage.push_back({l.id, Layout::RowKv, 1, 1});
        return p;
    };
    const auto input = [](const Space& space, std::string branch, std::string text, float marker) {
        return QualifiedEmbedding{"id", std::move(branch), std::move(text), space, {std::vector<float>(384, marker)}};
    };
    SearchRequest request{"id", {"search", {}, 10, {}}, {{{"q", "search", Derivation::Original, "", 5000}}, 8, 5300},
                          {input(a, "q", "search", 1)}};
    const auto resolve = [&](const ConfiguredProfile& p) {
        ResolvedRetrievalPlan plan{23, 15, "id", "scope", {}, p, request};
        for(const auto& arm : p.arms) {
            if(std::none_of(plan.indexes.begin(), plan.indexes.end(),
                            [&](const Generation& g) { return g.index == arm.index; })) {
                const auto n = static_cast<std::uint8_t>(plan.indexes.size() + 1);
                plan.indexes.push_back({arm.index, arm.index + "-incarnation", n, d(20 + n), d(50 + n)});
            }
        }
        return plan;
    };
    for(const auto& p : {
            profile({bm25}, {}), profile({dot}, {plain}), profile({cosine}, {plain}),
            profile({ivf}, {shared, {tq, Codec::Tq1, a, 60, d(10), recipe, thq}}),
            profile({r4}, {shared, residual}),
            profile({direct}, {{i8, Codec::Int8Direct, a, 384, d(11), {}, {}}}),
            profile({flat}, {shared, additive}), profile({bm25, r4}, {shared, residual})}) {
        const auto plan = resolve(p);
        SelectionEvidence selection(plan);
        if(check_shape(p, request, plan, selection) ||
           check_shape(p, request, plan, selection) != Failure::AuthorityUnavailable) return 1;
    }
    for(auto method : {Scorer::Bm25Plus, Scorer::Bm25L, Scorer::Bm25F}) {
        auto arm = bm25;
        arm.final_scorer = method;
        const bool fields = method == Scorer::Bm25F;
        if(valid_layer_map(profile({arm}, {})) == fields) return 34;
        arm.field_schema = d(99);
        if(valid_layer_map(profile({arm}, {})) != fields) return 35;
    }
    auto normalized = direct;
    normalized.final_scorer = Scorer::Int8Cosine;
    const auto unscaled = profile({normalized}, {{i8, Codec::Int8Direct, a, 384, d(11), {}, {}}});
    const auto scaled = profile({normalized}, {{i8, Codec::Int8WithNorm, a, 392, d(12), {}, {}}});
    if(valid_layer_map(unscaled) || !valid_layer_map(scaled)) return 36;
    struct Side { Codec codec; Scorer scorer; std::uint32_t width; };
    for(const auto side : {Side{Codec::Lsq48, Scorer::Lsq48, 52}, Side{Codec::Plsq4, Scorer::Plsq4, 36},
                           Side{Codec::Plsq6, Scorer::Plsq6, 52}, Side{Codec::Rslm1, Scorer::Rslm1ScaledDot, 52}}) {
        auto arm = flat;
        arm.final_scorer = side.scorer;
        auto p = profile({arm}, {shared, {lsq, side.codec, a, side.width, d(42), recipe, thq}});
        const auto bound = resolve(p);
        SelectionEvidence selection(bound);
        if(check_shape(p, request, bound, selection)) return 37;
        p.layers.back().base.reset();
        if(valid_layer_map(p)) return 38;
    }
    const auto compact = profile({r4, flat}, {shared, residual, additive});
    for(std::size_t i : {1, 2}) {
        auto wrong = compact;
        wrong.layers[i].base.reset();
        if(valid_layer_map(wrong)) return 2;
        wrong = compact;
        wrong.layers[i].thq->transform = d(71);
        if(valid_layer_map(wrong)) return 3;
        wrong = compact;
        wrong.layers[i].thq->thresholds = d(72);
        if(valid_layer_map(wrong)) return 4;
        wrong = compact;
        wrong.layers[i].thq->producer = d(73);
        if(valid_layer_map(wrong)) return 5;
        wrong = compact;
        wrong.layers[i].space = b;
        if(valid_layer_map(wrong)) return 6;
        wrong = compact;
        wrong.layers[i].base = wrong.layers[i].id;
        if(valid_layer_map(wrong)) return 7;
    }
    auto invalid = compact;
    std::swap(invalid.layers[0], invalid.layers[1]);
    if(valid_layer_map(invalid)) return 8;
    invalid = compact;
    invalid.storage.back().rows_per_value = 32;
    if(valid_layer_map(invalid)) return 9;
    invalid = compact;
    invalid.arms.front().final_layer = thq;
    if(valid_layer_map(invalid)) return 10;

    request.plan.branches.insert(request.plan.branches.end(), {
        {"r", "rewrite", Derivation::Rewrite, "q", 100},
        {"h", "hypothesis", Derivation::Hyde, "q", 50},
        {"d", "aspect", Derivation::Decomposition, "q", 100},
        {"g", "entity", Derivation::GraphDerived, "d", 50}});
    request.external_embeddings.push_back(input(a, "r", "rewrite", 2));
    request.external_embeddings.push_back(input(b, "h", "hypothesis", 3));
    const auto hybrid = profile({bm25, dot,
        {"r", "dense-a", Route::Flat, a, {}, fp, Scorer::Dot},
        {"h", "dense-b", Route::Flat, b, {}, fp_b, Scorer::Dot},
        {"d", "lex", Route::Postings, {}, {}, {}, Scorer::Bm25},
        {"g", "typed", Route::TypedReferences, {}, {}, {}, Scorer::RoleMatch}},
        {plain, {fp_b, Codec::Fp32, b, 1536, d(12), {}, {}}});
    const auto plan = resolve(hybrid);
    const auto check = [&](const SearchRequest& req, const ResolvedRetrievalPlan& live) {
        SelectionEvidence selection(plan);
        return check_shape(hybrid, req, live, selection);
    };
    if(plan.indexes.size() != 4 || check(request, plan)) return 11;
    auto wrong_input = request;
    std::swap(wrong_input.external_embeddings[0].value, wrong_input.external_embeddings[1].value);
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 12;
    wrong_input = request;
    wrong_input.external_embeddings[0].request_id = "another";
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 13;
    wrong_input = request;
    wrong_input.external_embeddings[2].space = a;
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 14;
    wrong_input = request;
    wrong_input.external_embeddings[0].space.preprocessing_digest = d(70);
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 15;
    wrong_input = request;
    wrong_input.plan.branches.back().parent = "g";
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 16;
    wrong_input = request;
    wrong_input.plan.branches[1].candidates++;
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 17;
    wrong_input = request;
    wrong_input.query.metadata_filters.push_back({"revision", "other"});
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 27;
    wrong_input = request;
    wrong_input.plan.branches.back().text = "different entity";
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 28;
    wrong_input = request;
    wrong_input.external_embeddings.pop_back();
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 29;
    auto changed = plan;
    changed.indexes[1].incarnation = "replacement";
    if(check(request, changed) != Failure::InconsistentSnapshot) return 18;
    changed = plan;
    changed.indexes[2].manifest = d(80);
    if(check(request, changed) != Failure::InconsistentSnapshot) return 19;
    changed = plan;
    ++changed.indexes[3].number;
    if(check(request, changed) != Failure::InconsistentSnapshot) return 20;
    changed = plan;
    ++changed.operation;
    if(check(request, changed) != Failure::InconsistentSnapshot) return 21;
    changed = plan;
    changed.profile.storage.front().layout = Layout::Blocks;
    if(check(request, changed) != Failure::InconsistentSnapshot) return 22;

    const auto rejects_profile_change = [&](const ConfiguredProfile& candidate) {
        SelectionEvidence selection(plan);
        return check_shape(candidate, request, plan, selection) == Failure::InconsistentSnapshot;
    };
    auto changed_profile = hybrid;
    changed_profile.layers.front().producer = d(91);
    if(!rejects_profile_change(changed_profile)) return 30;
    changed_profile = hybrid;
    changed_profile.arms[1].final_scorer = Scorer::Cosine;
    if(!rejects_profile_change(changed_profile)) return 31;
    changed_profile = hybrid;
    changed_profile.external_reranker_limit.reset();
    if(!rejects_profile_change(changed_profile)) return 32;
    if(valid_layer_map(profile({ivf}, {shared, {tq, Codec::Tq1, a, 52, d(10), recipe, thq}}))) return 33;

    OperationBudget shared_budget{{}, 1024};
    shared_budget.remaining[MetadataBytes] = 300;
    WorkVector stage{};
    stage[MetadataBytes] = 100;
    for(int branch = 0; branch != 3; ++branch)
        if(!shared_budget.charge(stage, 768, 256)) return 23;
    if(shared_budget.charge(stage, 1, 0) || shared_budget.peak != 1024 ||
       shared_budget.charge({}, 769, 256) || shared_budget.charge({}, 1, std::size_t(-1))) return 24;
    stage = {};
    stage[CodeBytes] = 1;
    shared_budget.remaining[CodeBytes] = 1;
    if(shared_budget.charge(stage, 1024, 1) || shared_budget.remaining[CodeBytes] != 1) return 25;

    const Response denied = Refused{Failure::BudgetExceeded};
    const Response approximate_empty = Success{Coverage::Approximate, {}};
    const VerifiedHit derived_shape{{}, {}, am::DerivedPublication{}, {1, 2}, {}};
    const am::ByteView borrowed{derived_shape.bytes.data(), derived_shape.bytes.size()};
    if(!std::holds_alternative<Refused>(denied) || borrowed.size != 2 ||
       std::get<Success>(approximate_empty).coverage == Coverage::Exhaustive ||
       derived_shape.disclosed_score ||
       !std::holds_alternative<am::DerivedPublication>(derived_shape.provenance)) return 26;
    std::cout << "C++17 profile shapes: 8 controls, policy and residual variants + 6-arm hybrid, 5 branches / 4 indexes; no backend executed\n";
}
