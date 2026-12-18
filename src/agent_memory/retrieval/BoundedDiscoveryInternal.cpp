#include "BoundedDiscoveryInternal.hpp"

#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/index/ExactVectorIndex.hpp>
#include <agent_memory/lexical/Bm25VariantsInternal.hpp>
#include <agent_memory/lexical/FlatLexicalIndex.hpp>
#include <agent_memory/lexical/StandardTokenizer.hpp>
#include <agent_memory/retrieval/RevisionBoundRetrieval.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string_view>

namespace agent_memory::bounded_discovery {

bool OperationBudget::charge(const WorkVector& work, std::size_t scratch, std::size_t live_models) {
    if(scratch > capacity || live_models > capacity - scratch) return false;
    for(std::size_t i = 0; i != WorkCount; ++i)
        if(work[i] > remaining[i]) return false;
    for(std::size_t i = 0; i != WorkCount; ++i) remaining[i] -= work[i];
    peak = std::max(peak, scratch + live_models);
    return true;
}

namespace {

bool same_digest(const BlobDigest& left, const BlobDigest& right) {
    return left.algorithm == right.algorithm && left.value == right.value;
}

bool same_source(const std::optional<BlobDigest>& a, const std::optional<BlobDigest>& b) {
    return bool(a) == bool(b) && (!a || same_digest(*a, *b));
}

bool same_space(const Space& a, const Space& b) {
    return a.model.model_id == b.model.model_id && a.model.dimension == b.model.dimension &&
           a.model.max_tokens == b.model.max_tokens && a.model.normalized == b.model.normalized &&
           a.model.similarity_metric == b.model.similarity_metric && a.model.pooling_mode == b.model.pooling_mode &&
           a.recipe == b.recipe && same_digest(a.model_digest, b.model_digest) &&
           same_digest(a.preprocessing_digest, b.preprocessing_digest);
}

bool compatible(const ThqRecipe& a, const ThqRecipe& b) {
    return a.ordinal_version && a.ordinal_version == b.ordinal_version &&
           same_digest(a.producer, b.producer) && same_digest(a.transform, b.transform) &&
           same_digest(a.thresholds, b.thresholds);
}

bool same_generation(const Generation& a, const Generation& b) {
    return a.index == b.index && a.incarnation == b.incarnation && a.number == b.number &&
           same_digest(a.profile, b.profile) && same_digest(a.manifest, b.manifest) &&
           same_digest(a.ordinal_map, b.ordinal_map) && a.installed == b.installed &&
           bool(a.topology) == bool(b.topology) && (!a.topology || same_digest(*a.topology, *b.topology));
}

bool installed_by(LayerId layer, const std::vector<Generation>& owners,
                  const std::vector<Generation>& indexes) {
    if(owners.empty() || owners.size() > indexes.size()) return false;
    std::size_t installs = 0;
    for(const auto& g : indexes) {
        if(std::find(g.installed.begin(), g.installed.end(), layer) == g.installed.end()) continue;
        if(std::none_of(owners.begin(), owners.end(), [&](const Generation& owner) {
            return same_generation(owner, g);
        })) return false;
        ++installs;
    }
    return installs == owners.size();
}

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
        } else if(!seen(b->parent) ||
                  (b->derivation != Derivation::Rewrite && b->derivation != Derivation::Decomposition &&
                   b->derivation != Derivation::Hyde && b->derivation != Derivation::GraphDerived))
            return false;
    }
    return true;
}

bool present(const BlobDigest& digest) {
    return digest.algorithm == BlobDigestAlgorithm::Sha256 &&
           std::any_of(digest.value.begin(), digest.value.end(), [](auto byte) { return byte != 0; });
}

bool valid_space(const Space& space) {
    const auto& m = space.model;
    return m.dimension && m.dimension <= 65536 && !m.model_id.empty() && !space.recipe.empty() &&
           present(space.model_digest) && present(space.preprocessing_digest) &&
           (m.similarity_metric == SimilarityMetric::Cosine ||
            m.similarity_metric == SimilarityMetric::DotProduct ||
            m.similarity_metric == SimilarityMetric::Euclidean) &&
           (m.pooling_mode == PoolingMode::ModelDefault || m.pooling_mode == PoolingMode::Mean ||
            m.pooling_mode == PoolingMode::Cls || m.pooling_mode == PoolingMode::LastToken ||
            m.pooling_mode == PoolingMode::Custom);
}

const EncodedLayer* find_layer(const ConfiguredProfile& p, LayerId id) {
    for(const auto& layer : p.build.layers) if(layer.id == id) return &layer;
    return nullptr;
}

// A separately resolved snapshot owns the full configuration. A valid
// alternative with the same storage layout is not the selected one.
bool same_profile(const ConfiguredProfile& a, const ConfiguredProfile& b) {
    const auto arm = [](const Arm& x, const Arm& y) {
        return x.branch == y.branch && x.index == y.index && x.route == y.route &&
               x.final_scorer == y.final_scorer && x.final_layer == y.final_layer &&
               same_digest(x.parameters, y.parameters) && x.candidates == y.candidates &&
               x.delta == y.delta && bool(x.bm25) == bool(y.bm25) &&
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
               x.wire_version == y.wire_version && same_source(x.exact_source, y.exact_source);
    };
    const auto group = [](const FusionGroup& x, const FusionGroup& y) {
        return x.arms == y.arms && x.fusion == y.fusion && x.candidates == y.candidates;
    };
    return a.fusion == b.fusion && a.rerank_window == b.rerank_window &&
           a.fused_limit == b.fused_limit &&
           std::equal(a.groups.begin(), a.groups.end(), b.groups.begin(), b.groups.end(), group) &&
           a.hydration_limit == b.hydration_limit &&
           a.external_reranker_limit == b.external_reranker_limit &&
           std::equal(a.arms.begin(), a.arms.end(), b.arms.begin(), b.arms.end(), arm) &&
           std::equal(a.build.layers.begin(), a.build.layers.end(), b.build.layers.begin(), b.build.layers.end(), layer) &&
           std::equal(a.build.storage.begin(), a.build.storage.end(), b.build.storage.begin(), b.build.storage.end(), layout);
}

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
        if(!valid_space(input.space) || input.request_id != request.request_id ||
           input.request_id != bound.request_id ||
           input.branch != bound.branch || input.source_text != bound.source_text ||
           std::none_of(branches.begin(), branches.end(), [&](const QueryBranch& b) {
               return b.id == input.branch && b.text == input.source_text;
           }) ||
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

constexpr std::size_t window_limit = 256;

// Exact, equal-weight RRF60 for this bounded control only. Every divisor
// fits in nine bits. The common product fits in 9*256 bits and even
// sixteen rank-one contributions sum to less than that product. Words
// are most significant first so ordinary array comparison orders scores.
using Numerator = std::array<std::uint32_t, 9 * window_limit / 32>;

void add_rank(Numerator& score, std::size_t rank, Fusion policy) {
    // Ordinal maximum is idempotent. One policy per accumulator; a tie
    // still goes to the lower numeric ID before the level is clipped.
    if(policy == Fusion::BestRank) {
        score.back() = std::max(score.back(), static_cast<std::uint32_t>(window_limit + 1 - rank));
        return;
    }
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

bool same_revision(const ProjectionVersionRef& a, const ProjectionVersionRef& b) {
    return a.unit_revision_at_build == b.unit_revision_at_build &&
           a.projection_revision == b.projection_revision &&
           a.derivation_generation == b.derivation_generation &&
           a.derivation_fingerprint == b.derivation_fingerprint;
}

bool dense_control(const Arm& arm) {
    if(arm.route != Route::Flat || arm.prefilter || !arm.input_space) return false;
    const auto metric = arm.input_space->model.similarity_metric;
    return (arm.final_scorer == Scorer::Dot && metric == SimilarityMetric::DotProduct) ||
           (arm.final_scorer == Scorer::Cosine && metric == SimilarityMetric::Cosine);
}

// Each lexical arm sees exactly the admitted Original bodies. The
// descriptor is local to this call, never a persisted statistics epoch.
FlatLexicalIndex make_postings(const ResolvedRetrievalPlan& live,
                              const std::map<Unit, const InputRow*>& allowed,
                              StandardTokenizer& tokenizer) {
    std::array<std::uint8_t, 16> epoch{};
    for(unsigned i = 0; i < 8; ++i) {
        epoch[i] = static_cast<std::uint8_t>(live.operation >> (i * 8));
        epoch[i + 8] = static_cast<std::uint8_t>(live.frontier >> (i * 8));
    }
    FlatLexicalIndex index({{ScopeId(live.scope), ProjectionKind::Original, LexicalStatisticsEpoch(epoch)},
                            "agent_memory.search_projection.original", 1,
                            "standard-tokenizer-v1", "lowercase-ascii-v1", {1}});
    for(const auto& item : allowed) {
        const auto& row = *item.second;
        const auto& source = *row.unit.sources.front().resource_revision;
        FlatLexicalUnitInput input{row.unit.scope_id, row.unit.id, row.projection.kind,
                                   source.resource_id, source.generation, row.unit.revision,
                                   row.projection.version, {}};
        for(auto& token : tokenizer.tokenize(row.projection.body).tokens)
            input.normalized_tokens.push_back(std::move(token.text));
        index.upsert(std::move(input));
    }
    return index;
}

std::map<Unit, float> score_postings(const FlatLexicalIndex& index, const Arm& arm,
                                     const std::vector<std::string>& terms) {
    const auto stats = index.collection_stats();
    const auto& options = *arm.bm25;
    using Contributions = std::vector<std::pair<Unit, float>>;
    std::map<TokenId, Contributions> cache;
    const auto compute = [&](TokenId token, Contributions& out) {
        const auto term = index.find_token_stats(token);
        const auto postings = index.postings(token);
        if(!term || !is_consistent_flat_lexical_posting_count(term->document_frequency, postings.size()))
            throw std::invalid_argument("inconsistent admitted postings");
        const auto df = term->document_frequency;
        const auto idf = arm.delta ? lexical_detail::matched_idf(stats.unit_count, df) : 0.;
        out.reserve(postings.size());
        for(const auto& posting : postings) {
            const auto unit = index.find_unit_stats(posting.unit_id);
            if(!unit) throw std::invalid_argument("missing admitted posting owner");
            float value;
            if(!arm.delta) {
                value = bm25_term_score(posting.term_frequency, df, unit->token_count, stats.unit_count,
                                        stats.total_token_count, options);
            } else {
                const double tf = lexical_detail::normalized_tf(posting.term_frequency, unit->token_count,
                    stats.total_token_count, stats.unit_count, options.b);
                value = lexical_detail::matched_contribution(tf, idf, options.k1,
                    arm.final_scorer == Scorer::Bm25L ? *arm.delta : 0,
                    arm.final_scorer == Scorer::Bm25Plus ? *arm.delta : 0);
            }
            if(value > 0) out.emplace_back(posting.unit_id.value(), value);
        }
    };
    std::map<Unit, float> scores;
    // Reuse contributions, not sums: preserve the query's FP32 addition
    // order. A miss cannot become a positive hit via either delta.
    for(const auto& term : terms) {
        const auto token = index.find_token_id(term);
        if(!token) continue;
        const auto [it, fresh] = cache.try_emplace(*token);
        if(fresh) compute(*token, it->second);
        for(const auto& hit : it->second) scores[hit.first] += hit.second;
    }
    return scores;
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

// Only the clipped order votes at the next level. The exact numerators
// and arm-local scores never become the weights of another family.
bool fuse_groups(const ConfiguredProfile& p, Discovery& result, OperationBudget& budget,
                 std::size_t& retained) {
    using Scores = std::map<Unit, Numerator>;
    const auto finish = [&](const Scores& scores, std::size_t cap, Order& out, bool votes) {
        const auto count = std::min(cap, scores.size());
        WorkVector trace{};
        trace[OutputBytes] = count * sizeof(Unit);
        if(votes) trace[FusionVotes] = count;
        if(!budget.charge(trace, scores.size() * sizeof(Unit), retained * sizeof(Unit))) return false;
        out = ranked(scores);
        if(count < out.size()) {
            out.resize(count);
            result.coverage = Coverage::Approximate;
        }
        retained += count;
        return true;
    };
    Scores merged;
    for(const auto& group : p.groups) {
        Scores local;
        for(auto pos : group.arms)
            for(const auto& hit : result.ranks[pos]) add_rank(local[hit.id], hit.rank, group.fusion);
        auto& order = result.groups.emplace_back();
        if(!finish(local, group.candidates, order, true)) return false;
        for(std::size_t i = 0; i != order.size(); ++i) add_rank(merged[order[i]], i + 1, p.fusion);
    }
    return finish(merged, p.fused_limit, p.rerank_window ? result.before_rerank : result.order, false);
}

} // namespace

bool valid_layer_map(const ConfiguredProfile& p) {
    if(p.build.layers.size() > 32 || p.build.layers.size() != p.build.storage.size() || p.arms.empty() ||
       p.arms.size() > 16) return false;
    const auto sources = p.arms.size() - (p.rerank_window != 0);
    const auto valid_fusion = [](std::size_t n, Fusion fusion) {
        return n == 1 ? fusion == Fusion::None
                      : n > 1 && (fusion == Fusion::Rrf60 || fusion == Fusion::BestRank);
    };
    if(!sources || !valid_fusion(p.groups.empty() ? sources : p.groups.size(), p.fusion) ||
       (p.rerank_window && (p.arms.back().route != Route::Flat ||
                            p.arms.back().candidates != p.rerank_window))) return false;
    if(p.groups.empty()) {
        if(p.fused_limit) return false;
    } else {
        if(p.groups.size() > sources || !p.fused_limit || p.fused_limit > window_limit ||
           p.rerank_window > p.fused_limit) return false;
        std::array<bool, 16> assigned{};
        std::size_t used = 0;
        for(const auto& group : p.groups) {
            if(!valid_fusion(group.arms.size(), group.fusion) || !group.candidates ||
               group.candidates > window_limit) return false;
            for(auto pos : group.arms) {
                if(pos >= sources || std::exchange(assigned[pos], true)) return false;
                ++used;
            }
        }
        if(used != sources) return false;
    }
    for(const auto& l : p.build.layers) {
        if(find_layer(p, l.id) != &l || l.id == LayerId{} ||
           !present(l.producer) || !valid_space(l.space)) return false;
        if(std::count_if(p.build.storage.begin(), p.build.storage.end(), [&](const LayerStorage& layout) {
               return layout.layer == l.id && layout.rows_per_value && layout.wire_version &&
                      (!layout.exact_source || (l.codec == Codec::Fp32 && present(*layout.exact_source))) &&
                      (layout.layout == Layout::Blocks || layout.layout == Layout::DocMajor ||
                       (layout.layout == Layout::RowKv && layout.rows_per_value == 1));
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
        const bool shifted = arm.final_scorer == Scorer::Bm25Plus || arm.final_scorer == Scorer::Bm25L;
        if(arm.index.empty() || !arm.candidates || !present(arm.parameters) ||
           ann != bool(arm.routing) ||
           (arm.final_scorer == Scorer::Bm25 || shifted) != bool(arm.bm25) ||
           shifted != bool(arm.delta) ||
           (arm.delta && (!std::isfinite(*arm.delta) || *arm.delta < 0)) ||
           (arm.bm25 && !is_valid(*arm.bm25))) return false;
        if(arm.routing) {
            const auto& r = *arm.routing;
            if(!arm.input_space || !present(r.topology) || !present(r.coarse_parameters) ||
               (r.coarse != Coarse::Fp32Dot && r.coarse != Coarse::ThqInterval &&
                r.coarse != Coarse::Tq1Pq8RawDot) ||
               (r.fine && *r.fine != Fine::SharedInt8Dot && *r.fine != Fine::SharedFp16Dot &&
                *r.fine != Fine::SharedFp32Dot) ||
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
        if((!ann && arm.route != Route::Flat) || arm.field_schema || !arm.final_layer || !arm.input_space)
            return false;
        const auto* layer = find_layer(p, *arm.final_layer);
        if(!layer || !same_space(*arm.input_space, layer->space)) return false;
        if(arm.prefilter) {
            const auto* filter = find_layer(p, arm.prefilter->layer);
            if(arm.prefilter->scorer != Prefilter::IntervalAdcThq4 ||
               !filter || filter->codec != Codec::Thq4 || !arm.prefilter->shortlist ||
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
    std::map<LayerId, BlobDigest> owners;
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

Attempt discover(const SearchRequest& request, const ResolvedRetrievalPlan& live,
                 SelectionEvidence& selected, const Population& window, OperationBudget& budget) try {
    const auto& p = live.profile;
    if(const auto refusal = check_shape(p, request, live, selected)) return *refusal;
    if(!request.query.metadata_filters.empty()) return Failure::UnsupportedInput;
    // Nothing was searched. Consume the selection, but never manufacture
    // evidence of coverage or spend a candidate budget for a zero limit.
    if(!request.query.limit) return Discovery{{}, Coverage::Unknown, {}};
    for(const auto& arm : p.arms)
        if(!dense_control(arm) && !(arm.route == Route::Postings && arm.bm25))
            return Failure::UnsupportedProfile;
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
        if(row.unit.kind != KnowledgeUnitKind::Chunk || row.unit.derived_from ||
           row.unit.sources.size() != 1 || !row.unit.sources.front().resource_revision ||
           row.unit.sources.front().text_origin != SourceTextOrigin::OriginalText ||
           row.unit.content_hash_recipe_version != 2 ||
           projection.kind != ProjectionKind::Original) return Failure::UnsupportedProfile;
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
        if(!source.resource_revision->generation ||
           !seen.insert(id).second || !is_valid_knowledge_unit_envelope(row.unit) ||
           row.unit.content_hash != grant->second.content ||
           row.unit.content_hash != compute_chunk_content_hash(
               row.unit.scope_id, row.unit.primary_text, row.unit.sources, 2) ||
           !is_valid_search_projection(projection) ||
           projection.body.empty() || projection.scope_id.value() != live.scope ||
           row.unit.scope_id != projection.scope_id || row.unit.primary_text != projection.body ||
           row.unit.lifecycle_state != KnowledgeUnitLifecycleState::Active ||
           !matches_revision_bound_candidate_identity(
               {projection.unit_id, projection.version.unit_revision_at_build, projection.kind}, row.unit) ||
           !same_revision(grant->second.version, projection.version)) return Failure::InconsistentSnapshot;
        if(grant->second.allowed) allowed.emplace(id, &row);
    }

    // A grant map and payload can omit the same row. Match an independent
    // publication against the whole partition, denials included. Only
    // actual candidates need to supply vector bytes below.
    const auto covers = [&](const auto& rows) {
        return rows.size() == window.grants.size() &&
               std::equal(rows.begin(), rows.end(), window.grants.begin(), [](const auto& a, const auto& b) {
                   return a.first == b.first && a.second.content == b.second.content &&
                          same_revision(a.second.version, b.second.version);
               });
    };
    if(selected.postings) {
        const auto& published = *selected.postings;
        if(!covers(published.rows) || !std::equal(published.indexes.begin(), published.indexes.end(),
                live.indexes.begin(), live.indexes.end(), same_generation))
            return Failure::InconsistentSnapshot;
    }
    for(const auto& layer : p.build.layers) {
        if(layer.codec != Codec::Fp32) continue;
        const auto binding = window.bindings.find(layer.id);
        const auto placement = std::find_if(p.build.storage.begin(), p.build.storage.end(),
            [&](const LayerStorage& layout) { return layout.layer == layer.id; });
        if(binding == window.bindings.end() ||
           placement == p.build.storage.end() ||
           !same_source(placement->exact_source, binding->second.exact_source) ||
           !same_digest(binding->second.producer, layer.producer) ||
           !installed_by(layer.id, binding->second.owners, live.indexes))
            return Failure::InconsistentSnapshot;
        const auto& rows = binding->second.rows;
        if(!covers(rows) || std::any_of(rows.begin(), rows.end(), [](const auto& row) {
            return !present(row.second.bytes);
        })) return Failure::InconsistentSnapshot;
    }
    if(p.build.layers.empty() && !selected.postings) return Failure::InconsistentSnapshot;

    std::map<Unit, Numerator> fused;
    Discovery result{{}, Coverage::Exhaustive, {}};
    StandardTokenizer tokenizer;
    std::optional<FlatLexicalIndex> postings;
    std::size_t retained = 0;
    for(const auto& arm : p.arms) {
        const bool lexical = arm.route == Route::Postings;
        const auto& branch = *std::find_if(request.plan.branches.begin(), request.plan.branches.end(),
            [&](const QueryBranch& b) { return b.id == arm.branch; });
        const bool downstream = p.rerank_window && &arm == &p.arms.back();
        // Bound logical ID buffers *before* materializing them. A fused
        // window is sorted before clipping. Ranking may then retain a
        // second ID for every input, including at a cutoff tie. Prior
        // ranks stay live for provenance (16 arms of at most 256 IDs).
        const auto upstream = p.groups.empty() ? fused.size() : result.before_rerank.size();
        const auto available = downstream ? upstream : allowed.size();
        const auto count = downstream ? std::min(available, p.rerank_window) : available;
        const auto scratch = downstream && p.groups.empty() ? std::max(available, count * 2) : count * 2;
        if(!budget.charge({}, scratch * sizeof(Unit),
                          retained * sizeof(Unit))) return Failure::BudgetExceeded;
        Order ids;
        if(downstream) {
            if(p.groups.empty()) {
                ids = ranked(fused);
                ids.resize(count);
            } else {
                ids.assign(result.before_rerank.begin(), result.before_rerank.begin() + count);
            }
            // Exhausting an upstream positive-only lexical list does
            // not imply full coverage for a different downstream scorer.
            if(ids.size() != allowed.size()) result.coverage = Coverage::Approximate;
        } else {
            for(const auto& item : allowed) ids.push_back(item.first);
        }

        WorkVector work{};
        work[ScoredRows] = ids.size();
        work[UniqueCandidates] = ids.size();
        std::vector<std::string> terms;
        if(lexical) {
            if(branch.text.size() > 4096) return Failure::BudgetExceeded;
            work[DecodedBytes] = branch.text.size();
            for(auto id : ids) {
                const auto bytes = allowed.at(id)->projection.body.size();
                if(bytes > 4096) return Failure::BudgetExceeded;
                work[DecodedBytes] += bytes;
            }
            if(work[DecodedBytes] > budget.remaining[DecodedBytes]) return Failure::BudgetExceeded;
            for(auto& token : tokenizer.tokenize(branch.text).tokens) terms.push_back(std::move(token.text));
            if(terms.empty()) return Failure::UnsupportedInput;
            // Same conservative charge as the exact reference, including
            // repeats and absent terms, even if a prior arm built the view.
            work[Postings] = ids.size() * terms.size();
        } else {
            work[ScoreCoordinates] = ids.size() * arm.input_space->model.dimension;
            // Read the selected FP32 rows for verification and for the
            // exact index. Never hash an unchecked payload length.
            work[CodeBytes] = work[ScoreCoordinates] * sizeof(float) * 2;
        }
        if(!budget.charge(work, 0, 0)) return Failure::BudgetExceeded;
        std::map<Unit, float> local;
        // Keep all arm scores until the numeric tie break, including at the boundary.
        if(lexical) {
            if(!postings) postings.emplace(make_postings(live, allowed, tokenizer));
            local = score_postings(*postings, arm, terms);
        } else {
            std::map<ChunkId, Unit> identity;
            for(auto id : ids) identity.emplace(ChunkId(std::to_string(id)), id);
            const auto& space = *arm.input_space;
            const auto layer = *arm.final_layer;
            const auto& bindings = window.bindings.at(layer);
            const auto detached = window.detached.find(layer);
            ExactVectorIndex index({space.model.dimension, space.model.similarity_metric, false});
            const auto embedding = std::find_if(request.external_embeddings.begin(), request.external_embeddings.end(),
                [&](const QualifiedEmbedding& e) {
                    return e.branch == arm.branch && e.source_text == branch.text && same_space(e.space, space);
                });
            for(const auto& item : identity) {
                const Embedding* vector;
                if(bindings.exact_source) {
                    if(detached == window.detached.end()) return Failure::SourceUnavailable;
                    const auto found = detached->second.find(item.second);
                    if(found == detached->second.end()) return Failure::SourceUnavailable;
                    vector = &found->second;
                } else {
                    const auto& row = *allowed.at(item.second);
                    const auto found = row.vectors.find(layer);
                    if(found == row.vectors.end()) return Failure::InconsistentSnapshot;
                    vector = &found->second;
                }
                const auto& expected = bindings.rows.at(item.second).bytes;
                const auto& values = vector->values;
                if(values.size() != space.model.dimension) return Failure::UnsupportedInput;
                const auto* data = reinterpret_cast<const char*>(values.data());
                if(sha256({data, values.size() * sizeof(float)}) != expected.value)
                    return Failure::InconsistentSnapshot;
                index.upsert({item.first, *vector, {}});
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
        WorkVector trace{};
        trace[OutputBytes] = order.size() * (sizeof(Unit) + sizeof(float) + sizeof(std::uint32_t));
        if(downstream) trace[OutputBytes] += order.size() * sizeof(Unit);
        else trace[FusionVotes] = order.size();
        if(!budget.charge(trace, 0, 0)) return Failure::BudgetExceeded;
        retained += order.size();
        auto& ranks = result.ranks.emplace_back();
        ranks.reserve(order.size());
        for(const auto id : order) {
            const auto rank = static_cast<std::uint32_t>(ranks.size() + 1);
            ranks.push_back({id, local.at(id), rank});
            if(!downstream && p.groups.empty()) add_rank(fused[id], rank, p.fusion);
        }
        if(downstream) {
            result.order = std::move(order);
            return result;
        }
        if(!p.groups.empty() && result.ranks.size() == p.arms.size() - (p.rerank_window != 0)) {
            if(!fuse_groups(p, result, budget, retained)) return Failure::BudgetExceeded;
            if(!p.rerank_window) return result;
        }
    }
    WorkVector output{};
    output[OutputBytes] = fused.size() * sizeof(Unit);
    if(!budget.charge(output, output[OutputBytes], retained * sizeof(Unit)))
        return Failure::BudgetExceeded;
    result.order = ranked(fused);
    return result;
} catch(const std::invalid_argument&) {
    return Failure::UnsupportedInput;
} catch(const std::overflow_error&) {
    return Failure::UnsupportedInput;
}

} // namespace agent_memory::bounded_discovery
