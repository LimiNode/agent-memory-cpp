#include <agent_memory/domain/Artifact.hpp>
#include <agent_memory/domain/ByteView.hpp>
#include <agent_memory/domain/ExternalObjectRef.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/retrieval/RevisionBoundRetrieval.hpp>
#include <agent_memory/storage/IDerivedPublicationStore.hpp>

#include <agent_memory/index/ExactVectorIndex.hpp>
#include <agent_memory/lexical/ExactLexicalIndex.hpp>
#include <agent_memory/lexical/StandardTokenizer.hpp>

#include <stdexcept>
#include <map>
#include <set>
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

// Private review fixture. Discovery is not authorization or source verification.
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
// Only the specific addressing controls in the paired routing study.
// Changing address representation never silently changes the final layer.
enum class Coarse { Fp32Dot, ThqInterval, Tq1Pq8RawDot };
enum class Fine { SharedInt8Dot, SharedFp16Dot, SharedFp32Dot };
struct RoutingScores {
    am::BlobDigest topology, coarse_parameters;
    Coarse coarse;
    std::optional<Fine> fine; // R4 only: maximum over up to 32 document rows
    std::optional<am::BlobDigest> fine_parameters;
};
struct FilterStage {
    Prefilter scorer;
    LayerId layer;
    std::size_t shortlist;
    am::BlobDigest parameters;
};
struct Arm {
    std::string branch, index;
    Route route;
    std::optional<Space> input_space;
    std::optional<FilterStage> prefilter;
    std::optional<LayerId> final_layer;
    Scorer final_scorer;
    std::optional<am::BlobDigest> field_schema = {};
    std::size_t candidates = 32;
    am::BlobDigest parameters = {}; // scorer-specific identity, not a row codec
    std::optional<RoutingScores> routing = {};
    std::optional<am::Bm25Options> bm25 = {};
};
struct IndexBuild {
    std::vector<EncodedLayer> layers;
    std::vector<LayerStorage> storage;
};
struct ConfiguredProfile {
    std::vector<Arm> arms;
    Fusion fusion;
    IndexBuild build;
    std::size_t hydration_limit;
    std::optional<std::size_t> external_reranker_limit;
    // Last arm consumes the bounded fused window; it cannot add a candidate.
    std::size_t rerank_window = 0;
};

struct Generation {
    std::string index, incarnation;
    std::uint64_t number;
    am::BlobDigest profile, manifest, ordinal_map;
    std::vector<LayerId> installed;
    std::optional<am::BlobDigest> topology = {};
};
bool same_generation(const Generation& a, const Generation& b) {
    return a.index == b.index && a.incarnation == b.incarnation && a.number == b.number &&
           same_digest(a.profile, b.profile) && same_digest(a.manifest, b.manifest) &&
           same_digest(a.ordinal_map, b.ordinal_map) && a.installed == b.installed &&
           bool(a.topology) == bool(b.topology) && (!a.topology || same_digest(*a.topology, *b.topology));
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
    for(const auto& layer : p.build.layers) if(layer.id == id) return &layer;
    return nullptr;
}

bool valid_layer_map(const ConfiguredProfile& p) {
    if(p.build.layers.size() > 32 || p.build.layers.size() != p.build.storage.size() || p.arms.empty() ||
       p.arms.size() > 16) return false;
    const auto sources = p.arms.size() - (p.rerank_window != 0);
    if(!sources || (sources > 1 ? p.fusion != Fusion::Rrf60 : p.fusion != Fusion::None) ||
       (p.rerank_window && (p.arms.back().route != Route::Flat ||
                            p.arms.back().candidates != p.rerank_window))) return false;
    for(const auto& l : p.build.layers) {
        if(find_layer(p, l.id) != &l || l.id == LayerId{} || !present(l.producer) ||
           !l.space.model.dimension || l.space.model.dimension > 65536 ||
           l.space.model.model_id.empty() || l.space.recipe.empty() || !present(l.space.model_digest) ||
           !present(l.space.preprocessing_digest)) return false;
        if(std::count_if(p.build.storage.begin(), p.build.storage.end(), [&](const LayerStorage& layout) {
               return layout.layer == l.id && layout.rows_per_value && layout.wire_version &&
                      (layout.layout != Layout::RowKv || layout.rows_per_value == 1);
           }) != 1) return false;
        // Historical trained profiles qualify only D=384. FP32 and raw INT8
        // controls use the space width, not a global dimension.
        const auto dim = l.space.model.dimension;
        if(l.codec != Codec::Fp32 && l.codec != Codec::Int8Direct &&
           l.codec != Codec::Int8WithNorm && dim != 384) return false;
        std::size_t width = 0;
        switch(l.codec) {
        case Codec::Fp32: width = 4 * dim; break;
        case Codec::Int8Direct: width = dim; break;
        case Codec::Int8WithNorm: width = dim + 8; break;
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
        const bool ann = arm.route == Route::PrIvf || arm.route == Route::ModernR4;
        if(arm.index.empty() || !arm.candidates || !present(arm.parameters) ||
           ann != bool(arm.routing) ||
           (arm.final_scorer == Scorer::Bm25) != bool(arm.bm25) ||
           (arm.bm25 && !am::is_valid(*arm.bm25))) return false;
        if(arm.routing) {
            const auto& r = *arm.routing;
            if(!arm.input_space || !present(r.topology) || !present(r.coarse_parameters) ||
               (arm.route == Route::ModernR4) != r.fine.has_value() ||
               bool(r.fine) != bool(r.fine_parameters) ||
               (r.fine && !present(*r.fine_parameters)) ||
               (r.coarse != Coarse::Fp32Dot && (arm.route != Route::ModernR4 ||
                                                arm.input_space->model.dimension != 384))) return false;
        }
        for(const auto& other : p.arms) {
            if(&other == &arm) break;
            if(other.index != arm.index) continue;
            if(other.route != arm.route || bool(other.input_space) != bool(arm.input_space) ||
               (other.input_space && !same_space(*other.input_space, *arm.input_space)) ||
               (ann && !same_digest(other.routing->topology, arm.routing->topology))) return false;
        }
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
               !present(arm.prefilter->parameters) || arm.prefilter->shortlist > arm.candidates ||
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
               same_digest(x.parameters, y.parameters) && x.candidates == y.candidates &&
               bool(x.bm25) == bool(y.bm25) &&
               (!x.bm25 || (x.bm25->k1 == y.bm25->k1 && x.bm25->b == y.bm25->b)) &&
               bool(x.routing) == bool(y.routing) &&
               (!x.routing || (same_digest(x.routing->topology, y.routing->topology) &&
                   x.routing->coarse == y.routing->coarse && x.routing->fine == y.routing->fine &&
                   same_digest(x.routing->coarse_parameters, y.routing->coarse_parameters) &&
                   bool(x.routing->fine_parameters) == bool(y.routing->fine_parameters) &&
                   (!x.routing->fine_parameters ||
                    same_digest(*x.routing->fine_parameters, *y.routing->fine_parameters)))) &&
               bool(x.field_schema) == bool(y.field_schema) &&
               (!x.field_schema || same_digest(*x.field_schema, *y.field_schema)) &&
               bool(x.input_space) == bool(y.input_space) &&
               (!x.input_space || same_space(*x.input_space, *y.input_space)) &&
               bool(x.prefilter) == bool(y.prefilter) &&
               (!x.prefilter || (x.prefilter->layer == y.prefilter->layer &&
                 x.prefilter->scorer == y.prefilter->scorer && x.prefilter->shortlist == y.prefilter->shortlist &&
                 same_digest(x.prefilter->parameters, y.prefilter->parameters)));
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
    return a.fusion == b.fusion && a.rerank_window == b.rerank_window &&
           a.hydration_limit == b.hydration_limit &&
           a.external_reranker_limit == b.external_reranker_limit &&
           std::equal(a.arms.begin(), a.arms.end(), b.arms.begin(), b.arms.end(), arm) &&
           std::equal(a.build.layers.begin(), a.build.layers.end(), b.build.layers.begin(), b.build.layers.end(), layer) &&
           std::equal(a.build.storage.begin(), a.build.storage.end(), b.build.storage.begin(), b.build.storage.end(), layout);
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

std::set<LayerId> needed(const ConfiguredProfile& p, const std::string& index) {
    std::set<LayerId> required;
    for(const auto& arm : p.arms) {
        if(arm.index != index || !arm.final_layer) continue;
        required.insert(*arm.final_layer);
        const auto* final = find_layer(p, *arm.final_layer);
        if(final && final->base) required.insert(*final->base);
        if(arm.prefilter) required.insert(arm.prefilter->layer);
    }
    return required;
}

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
    std::map<LayerId, am::BlobDigest> owners;
    for(const auto& gen : active.indexes) {
        const auto expected = needed(p, gen.index);
        if(!present(gen.ordinal_map) ||
           !std::equal(gen.installed.begin(), gen.installed.end(), expected.begin(), expected.end()))
            return Failure::InconsistentSnapshot;
        for(auto id : gen.installed) {
            const auto prior = owners.emplace(id, gen.ordinal_map);
            if(!prior.second && !same_digest(prior.first->second, gen.ordinal_map))
                return Failure::InconsistentSnapshot;
        }
        if(gen.incarnation.empty() || !gen.number || !present(gen.profile) || !present(gen.manifest) ||
            std::none_of(p.arms.begin(), p.arms.end(), [&](const Arm& arm) {
                return arm.index == gen.index && bool(gen.topology) == bool(arm.routing) &&
                       (!gen.topology || same_digest(*gen.topology, arm.routing->topology));
            }))
            return Failure::InconsistentSnapshot;
    }
    if(owners.size() != p.build.layers.size()) return Failure::InconsistentSnapshot;
    for(const auto& branch : request.plan.branches) {
        auto remaining = branch.candidates;
        bool routed = false;
        for(const auto& arm : p.arms) {
            if(arm.branch != branch.id) continue;
            if(arm.candidates > remaining) return Failure::BudgetExceeded;
            remaining -= arm.candidates;
            routed |= !p.rerank_window || &arm != &p.arms.back();
        }
        if(branch.derivation == Derivation::Original && !routed) return Failure::UnsupportedProfile;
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

// Window owned by a trusted read fixture, not user-supplied access flags.
// Positions and float scores never cross an index boundary as identities.
using Unit = std::uint64_t;
using Order = std::vector<Unit>;
using Ranks = std::vector<Order>;
constexpr std::size_t window_limit = 256;

// Exact, equal-weight RRF60 for this bounded control only. Every divisor
// fits in nine bits. The common product fits in 9*256 bits and even
// sixteen rank-one contributions sum to less than that product. Words
// are most significant first so ordinary array comparison orders scores.
using Numerator = std::array<std::uint32_t, 9 * window_limit / 32>;

void add_rank(Numerator& score, std::size_t rank) {
    static const auto terms = [] {
        Numerator product{};
        product.back() = 1;
        for(std::uint32_t d = 61; d <= 60 + window_limit; ++d) {
            std::uint64_t carry = 0;
            for(auto i = product.size(); i-- > 0;) {
                carry += std::uint64_t(product[i]) * d;
                product[i] = std::uint32_t(carry);
                carry >>= 32;
            }
        }
        std::array<Numerator, window_limit> values{};
        for(std::size_t r = 0; r != values.size(); ++r) {
            std::uint64_t rest = 0;
            for(std::size_t i = 0; i != product.size(); ++i) {
                rest = (rest << 32) + product[i];
                values[r][i] = std::uint32_t(rest / (61 + r));
                rest %= 61 + r;
            }
        }
        return values;
    }();
    const auto& term = terms.at(rank - 1);
    std::uint64_t carry = 0;
    for(auto i = score.size(); i-- > 0;) {
        carry += std::uint64_t(score[i]) + term[i];
        score[i] = std::uint32_t(carry);
        carry >>= 32;
    }
}
struct InputRow {
    am::KnowledgeUnitEnvelope unit;
    am::SearchProjection projection;
    std::map<LayerId, am::Embedding> vectors;
};
struct Grant { am::ProjectionVersionRef version; am::ContentHash content; bool allowed; };
struct Population {
    std::uint64_t frontier;
    std::vector<Generation> indexes;
    std::vector<InputRow> rows;
    std::map<Unit, Grant> grants;
};
struct Discovery { Order order; Coverage coverage; Ranks ranks; };
using Attempt = std::variant<Discovery, Failure>;

bool same_revision(const am::ProjectionVersionRef& a, const am::ProjectionVersionRef& b) {
    return a.unit_revision_at_build == b.unit_revision_at_build &&
           a.projection_revision == b.projection_revision &&
           a.derivation_generation == b.derivation_generation &&
           a.derivation_fingerprint == b.derivation_fingerprint;
}

template<class Scores>
Order ranked(const Scores& scores) {
    Order ids;
    for(const auto& item : scores) ids.push_back(item.first);
    std::sort(ids.begin(), ids.end(), [&](Unit a, Unit b) {
        const auto& x = scores.at(a);
        const auto& y = scores.at(b);
        return x != y ? x > y : a < b;
    });
    return ids;
}

Attempt discover(const SearchRequest& request, const ResolvedRetrievalPlan& live,
                 SelectionEvidence& selected, const Population& window, OperationBudget& budget) try {
    const auto& p = live.profile;
    if(const auto refusal = check_shape(p, request, live, selected)) return *refusal;
    if(!request.query.metadata_filters.empty()) return Failure::UnsupportedInput;
    if(window.frontier != live.frontier || window.grants.size() > window.rows.size() ||
       !std::equal(live.indexes.begin(), live.indexes.end(), window.indexes.begin(), window.indexes.end(),
                   same_generation)) return Failure::InconsistentSnapshot;
    // Explicit small-window bound; this is not a memory admission policy for Product.
    if(window.rows.size() > window_limit) return Failure::BudgetExceeded;
    std::map<Unit, const InputRow*> allowed;
    std::set<Unit> seen;
    for(const auto& row : window.rows) {
        const auto& projection = row.projection;
        const auto id = projection.unit_id.value();
        const auto grant = window.grants.find(id);
        if(grant == window.grants.end()) return Failure::AuthorityUnavailable;
        // This fixture has no resolver for historical or mixed-source grants.
        // Check the owner row as well as the projection discriminator.
        if(row.unit.kind != am::KnowledgeUnitKind::Chunk || row.unit.derived_from ||
           row.unit.sources.size() != 1 || !row.unit.sources.front().resource_revision ||
           row.unit.sources.front().text_origin != am::SourceTextOrigin::OriginalText ||
           row.unit.content_hash_recipe_version != 2 ||
           projection.kind != am::ProjectionKind::Original) return Failure::UnsupportedProfile;
        // Logical variable-length identity material, once per checked row.
        // Scoring a body below is a separate visit.
        const auto& source = row.unit.sources.front();
        // Match the M0 decoder ceiling before the quadratic duplicate
        // check in is_valid_knowledge_unit_envelope, even for denied rows.
        if(row.unit.supersedes.size() > 1024) return Failure::BudgetExceeded;
        WorkVector binding{};
        for(const auto bytes : {row.unit.scope_id.value().size(), row.unit.primary_text.size(),
                                source.resource_id.value().size(), source.preview.size(),
                                row.unit.supersedes.size() * sizeof(Unit),
                                projection.version.derivation_fingerprint.size()}) {
            if(bytes > budget.remaining[MetadataBytes] - binding[MetadataBytes])
                return Failure::BudgetExceeded;
            binding[MetadataBytes] += bytes;
        }
        if(!budget.charge(binding, 0, 0)) return Failure::BudgetExceeded;
        if(!seen.insert(id).second || !am::is_valid_knowledge_unit_envelope(row.unit) ||
           row.unit.content_hash != grant->second.content ||
           row.unit.content_hash != am::compute_chunk_content_hash(
               row.unit.scope_id, row.unit.primary_text, row.unit.sources, 2) ||
           !am::is_valid_search_projection(projection) ||
           projection.body.empty() || projection.scope_id.value() != live.scope ||
           row.unit.scope_id != projection.scope_id || row.unit.primary_text != projection.body ||
           row.unit.lifecycle_state != am::KnowledgeUnitLifecycleState::Active ||
           !am::matches_revision_bound_candidate_identity(
               {projection.unit_id, projection.version.unit_revision_at_build, projection.kind}, row.unit) ||
           !same_revision(grant->second.version, projection.version)) return Failure::InconsistentSnapshot;
        if(grant->second.allowed) allowed.emplace(id, &row);
    }

    std::map<Unit, Numerator> fused;
    Discovery result{{}, Coverage::Exhaustive, {}};
    am::StandardTokenizer tokenizer;
    std::size_t retained = 0;
    for(const auto& arm : p.arms) {
        const bool lexical = arm.route == Route::Postings && arm.final_scorer == Scorer::Bm25;
        const bool dense = arm.route == Route::Flat && !arm.prefilter &&
                           (arm.final_scorer == Scorer::Dot || arm.final_scorer == Scorer::Cosine);
        if(!lexical && !dense) return Failure::UnsupportedProfile;
        const auto& branch = *std::find_if(request.plan.branches.begin(), request.plan.branches.end(),
            [&](const QueryBranch& b) { return b.id == arm.branch; });
        const bool downstream = p.rerank_window && &arm == &p.arms.back();
        // Bound logical ID buffers *before* materializing them. A fused
        // window is sorted before clipping. Ranking may then retain a
        // second ID for every input, including at a cutoff tie. Prior
        // ranks stay live for provenance (16 arms of at most 256 IDs).
        const auto available = downstream ? fused.size() : allowed.size();
        const auto count = downstream ? std::min(available, p.rerank_window) : available;
        if(!budget.charge({}, std::max(available, count * 2) * sizeof(Unit),
                          retained * sizeof(Unit))) return Failure::BudgetExceeded;
        Order ids;
        if(downstream) {
            ids = ranked(fused);
            if(ids.size() > p.rerank_window) ids.resize(p.rerank_window);
            // Exhausting an upstream positive-only lexical list does
            // not imply full coverage for a different downstream scorer.
            if(ids.size() != allowed.size()) result.coverage = Coverage::Approximate;
        } else {
            for(const auto& item : allowed) ids.push_back(item.first);
        }

        WorkVector work{};
        work[ScoredRows] = ids.size();
        work[UniqueCandidates] = ids.size();
        am::LexicalSearchQuery query{{}, ids.size(), {}, arm.bm25};
        if(lexical) {
            if(branch.text.size() > 4096) return Failure::BudgetExceeded;
            work[DecodedBytes] = branch.text.size();
            for(auto id : ids) {
                const auto bytes = allowed.at(id)->projection.body.size();
                if(bytes > 4096) return Failure::BudgetExceeded;
                work[DecodedBytes] += bytes;
            }
            if(work[DecodedBytes] > budget.remaining[DecodedBytes]) return Failure::BudgetExceeded;
            for(const auto& token : tokenizer.tokenize(branch.text).tokens) query.terms.push_back(token.text);
            if(query.terms.empty()) return Failure::UnsupportedInput;
            // ExactLexicalIndex::score_record probes each query term in
            // each admitted record, including repeats and absent terms.
            work[Postings] = ids.size() * query.terms.size();
        } else {
            work[ScoreCoordinates] = ids.size() * arm.input_space->model.dimension;
            work[CodeBytes] = work[ScoreCoordinates] * sizeof(float);
        }
        if(!budget.charge(work, 0, 0)) return Failure::BudgetExceeded;
        std::map<Unit, float> local;
        std::map<am::ChunkId, Unit> identity;
        for(auto id : ids) identity.emplace(am::ChunkId(std::to_string(id)), id);
        // Keep all arm scores until the numeric tie break, including at the boundary.
        if(lexical) {
            am::ExactLexicalIndex index;
            for(const auto& item : identity) {
                const auto& row = allowed.at(item.second)->projection;
                am::ResourceRevision revision;
                revision.resource_id = am::ResourceId(item.first.value());
                revision.generation = row.version.unit_revision_at_build;
                revision.content_hash = revision.pipeline_config_hash = 1;
                auto tokens = tokenizer.tokenize(row.body);
                if(tokens.empty()) return Failure::UnsupportedInput;
                index.upsert({item.first, revision, std::move(tokens.tokens), {}});
            }
            for(const auto& hit : index.search(query)) local.emplace(identity.at(hit.chunk_id), hit.score);
        } else {
            const auto& space = *arm.input_space;
            const auto metric = arm.final_scorer == Scorer::Dot ?
                am::SimilarityMetric::DotProduct : am::SimilarityMetric::Cosine;
            if(space.model.similarity_metric != metric) return Failure::UnsupportedProfile;
            am::ExactVectorIndex index({space.model.dimension, metric, false});
            const auto embedding = std::find_if(request.external_embeddings.begin(), request.external_embeddings.end(),
                [&](const QualifiedEmbedding& e) {
                    return e.branch == arm.branch && e.source_text == branch.text && same_space(e.space, space);
                });
            for(const auto& item : identity) {
                const auto& vectors = allowed.at(item.second)->vectors;
                const auto found = vectors.find(*arm.final_layer);
                if(found == vectors.end()) return Failure::InconsistentSnapshot;
                index.upsert({item.first, found->second, {}});
            }
            for(const auto& hit : index.search({embedding->value, ids.size(), {}}))
                local.emplace(identity.at(hit.chunk_id), hit.score);
        }
        if(std::any_of(local.begin(), local.end(), [](const auto& pair) { return !std::isfinite(pair.second); }))
            return Failure::UnsupportedInput;
        auto order = ranked(local);
        if(order.size() > arm.candidates) {
            order.resize(arm.candidates);
            result.coverage = Coverage::Approximate;
        }
        ids.clear();
        retained += order.size();
        result.ranks.push_back(std::move(order));
        if(downstream) {
            result.order = result.ranks.back();
            return result;
        }
        const auto& ranks = result.ranks.back();
        for(std::size_t rank = 0; rank != ranks.size(); ++rank)
            add_rank(fused[ranks[rank]], rank + 1);
    }
    if(!budget.charge({}, fused.size() * sizeof(Unit), retained * sizeof(Unit)))
        return Failure::BudgetExceeded;
    result.order = ranked(fused);
    return result;
} catch(const std::invalid_argument&) {
    return Failure::UnsupportedInput;
} catch(const std::overflow_error&) {
    return Failure::UnsupportedInput;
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
    const FilterStage filter{Prefilter::IntervalAdcThq4, thq, 128, d(19)};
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
        for(auto& arm : arms) {
            arm.parameters = fixture_digest(static_cast<std::uint8_t>(100 + int(arm.final_scorer)));
            if(arm.final_scorer == Scorer::Bm25) arm.bm25 = am::Bm25Options{};
            if(arm.route == Route::ModernR4)
                arm.routing = RoutingScores{fixture_digest(46), fixture_digest(47),
                    Coarse::ThqInterval, Fine::SharedInt8Dot, fixture_digest(48)};
            if(arm.route == Route::PrIvf)
                arm.routing = RoutingScores{fixture_digest(49), fixture_digest(50),
                    Coarse::Fp32Dot, {}, {}};
            if(arm.prefilter) arm.candidates = arm.prefilter->shortlist;
        }
        ConfiguredProfile p{std::move(arms), fusion, {std::move(layers), {}}, 64, 32};
        for(const auto& l : p.build.layers) p.build.storage.push_back({l.id, Layout::RowKv, 1, 1});
        return p;
    };
    const auto input = [](const Space& space, std::string branch, std::string text, float marker) {
        return QualifiedEmbedding{"id", std::move(branch), std::move(text), space, {std::vector<float>(space.model.dimension, marker)}};
    };
    SearchRequest request{"id", {"search", {}, 10, {}}, {{{"q", "search", Derivation::Original, "", 5000}}, 8, 5300},
                          {input(a, "q", "search", 1)}};
    const auto resolve = [&](const ConfiguredProfile& p) {
        ResolvedRetrievalPlan plan{23, 15, "id", "scope", {}, p, request};
        for(const auto& arm : p.arms) {
            if(std::none_of(plan.indexes.begin(), plan.indexes.end(),
                            [&](const Generation& g) { return g.index == arm.index; })) {
                const auto n = static_cast<std::uint8_t>(plan.indexes.size() + 1);
                const auto ids = needed(p, arm.index);
                plan.indexes.push_back({arm.index, arm.index + "-incarnation", n, d(20 + n), d(50 + n),
                                        d(82), {ids.begin(), ids.end()}});
                if(arm.routing) plan.indexes.back().topology = arm.routing->topology;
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
        p.build.layers.back().base.reset();
        if(valid_layer_map(p)) return 38;
    }
    const auto compact = profile({r4, flat}, {shared, residual, additive});
    // Sharing a final representation does not entitle IVF to search
    // an R4 generation, or let two models address the same dense index.
    auto other_route = r4;
    other_route.route = Route::PrIvf;
    if(valid_layer_map(profile({r4, other_route}, {shared, residual}))) return 61;
    auto other_space = dot;
    other_space.input_space = b;
    other_space.final_layer = fp_b;
    if(valid_layer_map(profile({dot, other_space},
            {plain, {fp_b, Codec::Fp32, b, 1536, d(12), {}, {}}}))) return 62;
    auto alternative = compact;
    auto& route = *alternative.arms.front().routing;
    route.coarse = Coarse::Tq1Pq8RawDot;
    route.coarse_parameters = d(210);
    route.fine = Fine::SharedFp16Dot;
    route.fine_parameters = d(211);
    const auto alternate = resolve(alternative);
    SelectionEvidence fresh_route(alternate), stale_route(resolve(compact));
    if(check_shape(alternative, request, alternate, fresh_route) ||
       check_shape(alternative, request, alternate, stale_route) != Failure::InconsistentSnapshot) return 63;
    auto mismatch = alternate;
    mismatch.indexes.front().topology = d(187);
    SelectionEvidence foreign_route(mismatch);
    if(check_shape(alternative, request, mismatch, foreign_route) != Failure::InconsistentSnapshot)
        return 64;
    route.fine_parameters.reset();
    if(valid_layer_map(alternative)) return 65;
    for(std::size_t i : {1, 2}) {
        auto wrong = compact;
        wrong.build.layers[i].base.reset();
        if(valid_layer_map(wrong)) return 2;
        wrong = compact;
        wrong.build.layers[i].thq->transform = d(71);
        if(valid_layer_map(wrong)) return 3;
        wrong = compact;
        wrong.build.layers[i].thq->thresholds = d(72);
        if(valid_layer_map(wrong)) return 4;
        wrong = compact;
        wrong.build.layers[i].thq->producer = d(73);
        if(valid_layer_map(wrong)) return 5;
        wrong = compact;
        wrong.build.layers[i].space = b;
        if(valid_layer_map(wrong)) return 6;
        wrong = compact;
        wrong.build.layers[i].base = wrong.build.layers[i].id;
        if(valid_layer_map(wrong)) return 7;
    }
    auto invalid = compact;
    std::swap(invalid.build.layers[0], invalid.build.layers[1]);
    if(valid_layer_map(invalid)) return 8;
    invalid = compact;
    invalid.build.storage.back().rows_per_value = 32;
    if(valid_layer_map(invalid)) return 9;
    invalid = compact;
    invalid.arms.front().final_layer = thq;
    if(valid_layer_map(invalid)) return 10;

    auto reused = resolve(compact);
    reused.indexes.back().ordinal_map = d(83);
    SelectionEvidence reuse_proof(reused);
    if(check_shape(compact, request, reused, reuse_proof) != Failure::InconsistentSnapshot) return 51;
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
    changed.profile.build.storage.front().layout = Layout::Blocks;
    if(check(request, changed) != Failure::InconsistentSnapshot) return 22;

    const auto rejects_profile_change = [&](const ConfiguredProfile& candidate) {
        SelectionEvidence selection(plan);
        return check_shape(candidate, request, plan, selection) == Failure::InconsistentSnapshot;
    };
    auto changed_profile = hybrid;
    changed_profile.build.layers.front().producer = d(91);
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
    // Lexical 2 > 3. Dense-A 3 > 2. A rank tie resolves by numeric unit ID.
    // Dense-B globally prefers 4, which must not enter the fused window.
    const Space small_a{{"model-a", 2, 0, am::SimilarityMetric::DotProduct}, "raw", d(1), d(2)};
    const Space small_b{{"model-b", 3, 0, am::SimilarityMetric::Cosine}, "raw", d(3), d(2)};
    request = {"id", {"search", {}, 1, {}}, {{{"q", "search", Derivation::Original, "", 6}}, 1, 6},
               {input(small_a, "q", "search", 1), input(small_b, "q", "search", 1)}};
    auto slice = profile({bm25, {"q", "dense-a", Route::Flat, small_a, {}, fp, Scorer::Dot},
                          {"q", "dense-b", Route::Flat, small_b, {}, fp_b, Scorer::Cosine}},
                         {{fp, Codec::Fp32, small_a, 8, d(9), {}, {}},
                          {fp_b, Codec::Fp32, small_b, 12, d(10), {}, {}}});
    for(auto& arm : slice.arms) arm.candidates = 2;
    slice.rerank_window = 2;
    const auto selected = resolve(slice);
    const auto bind_source = [](am::KnowledgeUnitEnvelope& unit) {
        am::SourceRefSummary source;
        source.resource_id = am::ResourceId("article:" + std::to_string(unit.id.value()));
        am::ResourceBodyDigest body;
        body.bytes = am::sha256(unit.primary_text);
        source.resource_revision = am::ResourceRevisionRef{source.resource_id, 1, body};
        source.uri = "https://example.test/" + std::to_string(unit.id.value());
        source.preview = unit.primary_text;
        source.excerpt = am::TextRange{0, unit.primary_text.size()};
        source.quote_hash = am::compute_quote_hash(source.preview);
        unit.sources = {source};
        unit.content_hash_recipe_version = 2;
        unit.content_hash = am::compute_chunk_content_hash(unit.scope_id, unit.primary_text, unit.sources, 2);
    };
    const auto row = [&](unsigned id, std::string text, float x, std::vector<float> z) {
        am::SearchProjection projection;
        projection.scope_id = am::ScopeId("scope");
        projection.unit_id = am::KnowledgeUnitId(id);
        projection.version = {3, 1, 7, "original"};
        projection.body = std::move(text);
        am::KnowledgeUnitEnvelope unit;
        unit.id = projection.unit_id;
        unit.scope_id = projection.scope_id;
        unit.revision = projection.version.unit_revision_at_build;
        unit.primary_text = projection.body;
        bind_source(unit);
        return InputRow{unit, projection, {{fp, {{x, 0}}}, {fp_b, {std::move(z)}}}};
    };
    Population population{15, selected.indexes,
        {row(4, "other", -3, {1,1,1}), row(3, "search other", 2, {1,1,0}),
         row(2, "search search", 1, {1,0,0}), row(1, "search search search", 99, {1,1,1})}, {}};
    for(const auto& item : population.rows) {
        const auto& p = item.projection;
        population.grants.emplace(p.unit_id.value(),
            Grant{p.version, item.unit.content_hash, p.unit_id.value() != 1});
    }
    const auto run = [&](const ResolvedRetrievalPlan& live, std::size_t rows) {
        SelectionEvidence proof(selected);
        OperationBudget budget{{}, 65536};
        budget.remaining.fill(65536);
        budget.remaining[ScoredRows] = rows;
        return discover(request, live, proof, population, budget);
    };
    const auto discovery = std::get<Discovery>(run(selected, 8));
    if(discovery.order != std::vector<Unit>{3, 2} || discovery.coverage != Coverage::Approximate ||
       discovery.ranks != Ranks{{2,3}, {3,2}, {3,2}}) return 39;
    if(std::get<Failure>(run(selected, 7)) != Failure::BudgetExceeded) return 40;
    {
        // Same exact RRF, but binary64 addition favors 10 over 2 in
        // this arm order. Both totals are 1/61 + 1/62 + 1/67.
        const auto save = request;
        const auto original_window = population;
        request.plan.total_candidates = request.plan.branches.front().candidates = 21;
        request.external_embeddings = {input(small_a, "q", "search", 1)};
        auto tied = profile({}, {});
        tied.fusion = Fusion::Rrf60;
        for(unsigned i = 0; i != 3; ++i) {
            const auto layer = LayerId(20+i);
            Arm arm{"q", "flat-" + std::to_string(i), Route::Flat, small_a, {}, layer, Scorer::Dot};
            arm.candidates = 7;
            arm.parameters = d(91);
            tied.arms.push_back(arm);
            tied.build.layers.push_back({layer, Codec::Fp32, small_a, 8,
                                         d(static_cast<std::uint8_t>(21+i)), {}, {}});
            tied.build.storage.push_back({layer, Layout::RowKv, 1, 1});
        }
        population = {15, {}, {}, {}};
        const Ranks pools{{2,10,3,4,5,6,7}, {10,7,6,5,4,3,2}, {7,2,4,3,6,5,10}};
        for(const auto id : pools.front()) {
            auto item = row(unsigned(id), "body", 1, {});
            item.vectors.clear();
            for(unsigned i = 0; i != 3; ++i) {
                const auto& pool = pools[i];
                const auto position = std::find(pool.begin(), pool.end(), id);
                item.vectors.emplace(LayerId(20+i), am::Embedding{{float(pool.end()-position), 0}});
            }
            population.grants.emplace(id, Grant{item.projection.version, item.unit.content_hash, true});
            population.rows.push_back(std::move(item));
        }
        const auto arm_order = [](const Arm& x, const Arm& y) { return x.index < y.index; };
        do {
            const auto live = resolve(tied);
            population.indexes = live.indexes;
            SelectionEvidence once(live);
            OperationBudget limit{{}, 65536};
            limit.remaining.fill(65536);
            const auto result = std::get<Discovery>(discover(request, live, once, population, limit));
            if(result.order != Order{2,7,10,4,3,6,5} || result.coverage != Coverage::Exhaustive)
                return 79;
        } while(std::next_permutation(tied.arms.begin(), tied.arms.end(), arm_order));
        request = save;
        population = original_window;
    }
    // Three serial stages keep all prior ranks. Dot has two retained IDs
    // and up to three input plus three output IDs. Cosine finishes with
    // six rank IDs and a two-ID output. A per-stage-only cap admits 63.
    for(std::size_t capacity : {63, 64}) {
        SelectionEvidence once(selected);
        OperationBudget limit{{}, capacity};
        limit.remaining.fill(65536);
        const auto attempt = discover(request, selected, once, population, limit);
        if(capacity == 63) {
            const auto* refused = std::get_if<Failure>(&attempt);
            if(!refused || *refused != Failure::BudgetExceeded ||
               limit.remaining[ScoredRows] != 65533) return 74;
        } else if(!std::holds_alternative<Discovery>(attempt) || limit.peak != 64) return 75;
    }
    // One query term is probed on all three admitted bodies, including
    // the miss. Repeating the same lexical arm spends those probes again.
    for(std::size_t probes : {2, 3}) {
        SelectionEvidence once(selected);
        OperationBudget limit{{}, 65536};
        limit.remaining.fill(65536);
        limit.remaining[Postings] = probes;
        const auto attempt = discover(request, selected, once, population, limit);
        if(probes == 2) {
            const auto* refused = std::get_if<Failure>(&attempt);
            if(!refused || *refused != Failure::BudgetExceeded ||
               limit.remaining[ScoredRows] != 65536) return 76;
        } else if(!std::holds_alternative<Discovery>(attempt) || limit.remaining[Postings]) return 77;
    }
    // The local reader validates each owner binding, including denied rows.
    // Four "scope", four "article:N", four "original" and both text
    // and preview of the 5, 12, 13 and 20 byte bodies: 188 logical bytes.
    const auto metadata_boundary = [&](std::size_t bytes, bool enough) {
        SelectionEvidence once(selected);
        OperationBudget limit{{}, 65536};
        limit.remaining.fill(65536);
        limit.remaining[MetadataBytes] = bytes;
        const auto attempt = discover(request, selected, once, population, limit);
        if(enough) return std::holds_alternative<Discovery>(attempt) &&
                          limit.remaining[MetadataBytes] == 0;
        const auto* refused = std::get_if<Failure>(&attempt);
        return refused && *refused == Failure::BudgetExceeded && limit.remaining[ScoredRows] == 65536;
    };
    if(!metadata_boundary(187, false)) return 72;
    if(!metadata_boundary(188, true)) return 73;
    // Denied owner 1 still pays for validating its supersession list.
    auto& history = population.rows.back().unit.supersedes;
    history.emplace_back(5);
    if(!metadata_boundary(195, false) || !metadata_boundary(196, true)) return 80;
    while(history.size() < 1024) history.emplace_back(history.size() + 5);
    if(!metadata_boundary(8380, true)) return 81;
    history.emplace_back(1029);
    if(!metadata_boundary(8388, false)) return 82;
    history.clear();
    auto stale = population;
    ++population.rows.front().projection.version.projection_revision;
    if(std::get<Failure>(run(selected, 8)) != Failure::InconsistentSnapshot) return 41;
    population = stale;
    population.grants.erase(1);
    if(std::get<Failure>(run(selected, 8)) != Failure::AuthorityUnavailable) return 42;
    population = stale;
    ++population.indexes.back().number;
    if(std::get<Failure>(run(selected, 8)) != Failure::InconsistentSnapshot) return 43;
    population = stale;
    auto altered = selected;
    altered.profile.arms.front().bm25->b = 0.1F;
    if(std::get<Failure>(run(altered, 8)) != Failure::InconsistentSnapshot) return 44;
    altered = selected;
    altered.profile.arms.front().parameters = d(211);
    if(std::get<Failure>(run(altered, 8)) != Failure::InconsistentSnapshot) return 45;
    const auto rejected = [&](const ConfiguredProfile& p, Failure why) {
        const auto chosen = resolve(p);
        SelectionEvidence proof(chosen);
        return check_shape(p, request, chosen, proof) == why;
    };
    auto unfunded = slice;
    ++unfunded.arms[1].candidates;
    if(!rejected(unfunded, Failure::BudgetExceeded)) return 46;
    auto stale_map = selected;
    stale_map.indexes[1].installed = {fp_b};
    SelectionEvidence map_proof(stale_map);
    if(check_shape(slice, request, stale_map, map_proof) != Failure::InconsistentSnapshot) return 47;
    population = stale;
    population.rows[1].vectors.at(fp_b).values.pop_back();
    if(std::get<Failure>(run(selected, 8)) != Failure::UnsupportedInput) return 49;
    // Neither an Original label nor a matching single grant certifies a
    // Conversation, Runtime Summary or mixed-source recipe.
    for(auto kind : {am::KnowledgeUnitKind::ConversationEpisode, am::KnowledgeUnitKind::Summary,
                     am::KnowledgeUnitKind::Relation}) {
        population = stale;
        population.rows.front().unit.kind = kind;
        const auto attempt = run(selected, 8);
        if(!std::holds_alternative<Failure>(attempt) ||
           std::get<Failure>(attempt) != Failure::UnsupportedProfile) return 51;
    }
    population = stale;
    population.rows[1].projection.kind = am::ProjectionKind::Summary;
    if(std::get<Failure>(run(selected, 8)) != Failure::UnsupportedProfile) return 52;
    population = stale;
    population.rows[1].unit.derived_from = am::KnowledgeUnitId(9);
    if(std::get<Failure>(run(selected, 8)) != Failure::UnsupportedProfile) return 53;
    population = stale;
    ++population.rows.back().unit.revision;
    if(std::get<Failure>(run(selected, 8)) != Failure::InconsistentSnapshot) return 54;
    population = stale;
    population.rows[1].unit.lifecycle_state = am::KnowledgeUnitLifecycleState::Erased;
    if(std::get<Failure>(run(selected, 8)) != Failure::InconsistentSnapshot) return 55;
    population = stale;
    population.rows[1].unit.scope_id = am::ScopeId("other");
    if(std::get<Failure>(run(selected, 8)) != Failure::InconsistentSnapshot) return 56;
    population = stale;
    population.rows[1].unit.primary_text += " changed";
    if(std::get<Failure>(run(selected, 8)) != Failure::InconsistentSnapshot) return 57;
    population = stale;
    population.grants[3].allowed = false;
    const auto revised = std::get<Discovery>(run(selected, 6));
    if(revised.order != Order{4, 2} || revised.coverage != Coverage::Exhaustive) return 50;
    request.plan.total_candidates += 4;
    ++request.plan.max_branches;
    request.plan.branches.push_back({"r", "rewrite", Derivation::Rewrite, "q", 4});
    request.external_embeddings.push_back(input(small_a, "r", "rewrite", 1));
    auto missing_original = slice;
    missing_original.arms[0].branch = missing_original.arms[1].branch = "r";
    if(!rejected(missing_original, Failure::UnsupportedProfile)) return 48;
    // Both branches admit the same positive match. No list is truncated,
    // yet the non-matching global Cosine winner never reaches stage two.
    population = stale;
    request.plan.branches.back().text = "search";
    request.external_embeddings.pop_back();
    auto narrowed = slice;
    narrowed.arms[1] = narrowed.arms[0];
    narrowed.arms[1].branch = "r";
    narrowed.build.layers.erase(narrowed.build.layers.begin());
    narrowed.build.storage.erase(narrowed.build.storage.begin());
    const auto rerank = resolve(narrowed);
    population.indexes = rerank.indexes;
    SelectionEvidence proof(rerank);
    OperationBudget budget{{}, 65536};
    budget.remaining.fill(65536);
    budget.remaining[ScoredRows] = 8;
    const auto reduced = std::get<Discovery>(discover(request, rerank, proof, population, budget));
    if(reduced.coverage != Coverage::Approximate || reduced.order != Order{3, 2} ||
       budget.remaining[ScoredRows] != 0 || budget.remaining[Postings] != 65530) return 58;
    SelectionEvidence repeated(rerank);
    budget.remaining[Postings] = 5;
    budget.remaining[ScoredRows] = 8;
    if(std::get<Failure>(discover(request, rerank, repeated, population, budget)) !=
       Failure::BudgetExceeded || budget.remaining[Postings] != 2 ||
       budget.remaining[ScoredRows] != 5) return 78;
    budget.remaining[Postings] = 65536;
    SelectionEvidence overdrawn(rerank);
    budget.remaining[ScoredRows] = 7;
    if(std::get<Failure>(discover(request, rerank, overdrawn, population, budget)) !=
       Failure::BudgetExceeded || budget.remaining[ScoredRows] != 1) return 59;
    for(auto& item : population.rows) {
        item.unit.primary_text = "other";
        item.projection.body = item.unit.primary_text;
        bind_source(item.unit);
        population.grants.at(item.unit.id.value()).content = item.unit.content_hash;
    }
    SelectionEvidence no_hits(rerank);
    budget.remaining[ScoredRows] = 6;
    const auto none = std::get<Discovery>(discover(request, rerank, no_hits, population, budget));
    if(none.coverage != Coverage::Approximate || !none.order.empty()) return 60;
    // Neither an empty candidate window nor a matching unit revision can
    // authorize a different scoring operation or an extra source.
    auto incompatible = narrowed;
    incompatible.arms.back().final_scorer = Scorer::Dot;
    const auto refuses = [&](const ConfiguredProfile& p, Failure expected) {
        const auto live = resolve(p);
        SelectionEvidence one(live);
        budget.remaining.fill(65536);
        const auto attempt = discover(request, live, one, population, budget);
        const auto* failure = std::get_if<Failure>(&attempt);
        return failure && *failure == expected;
    };
    auto& owner = population.rows[1].unit;
    owner.sources.front().text_origin = am::SourceTextOrigin::DerivedExtraction;
    if(!refuses(narrowed, Failure::UnsupportedProfile)) return 70;
    bind_source(owner);
    ++owner.sources.front().resource_revision->generation;
    if(!refuses(narrowed, Failure::InconsistentSnapshot)) return 71;
    owner.content_hash = am::compute_chunk_content_hash(owner.scope_id, owner.primary_text, owner.sources, 2);
    if(!refuses(narrowed, Failure::InconsistentSnapshot)) return 69;
    bind_source(owner);
    if(!refuses(incompatible, Failure::UnsupportedProfile)) return 68;
    population.rows[1].unit.sources.push_back(population.rows[0].unit.sources.front());
    if(!am::is_valid_knowledge_unit_envelope(population.rows[1].unit)) return 66;
    if(!refuses(narrowed, Failure::UnsupportedProfile)) return 67;
    std::cout << "C++17 profile controls + BM25 / Dot RRF -> constrained Cosine, 2 spaces, 8 scored rows\n";
}
