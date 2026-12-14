#include "MdbxKb0RetrievalFacade.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include "MdbxExactIndexGenerationStoreInternal.hpp"
#ifdef AGENT_MEMORY_INTERNAL_PRODUCT_COMPACT
#include "MdbxKb0CompactReadInternal.hpp"
#endif
#include "MdbxKnowledgeUnitReadInternal.hpp"
#include "MdbxPersistentLexicalReadInternal.hpp"
#include "MdbxProjectionReadInternal.hpp"
#include "MdbxRawMarkdownSourceReadInternal.hpp"
#include "MdbxResourceManifestReadInternal.hpp"
#include "MdbxStorageErrors.hpp"

#include <agent_memory/lexical/StandardTokenizer.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <utility>
#include <variant>

namespace agent_memory {
namespace {

using ProductStatus = MdbxKb0ProductStatus;

constexpr std::size_t kMaxAuthorityTargets = 64;
constexpr std::size_t kMaxQueryTerms = 32;
constexpr std::size_t kMaxReferenceTerms = 8192;
constexpr mdbx_detail::PersistentLexicalAdmissionLimits kAdmissionLimits{
    64U * 1024U, 64U * 1024U, 64U * 1024U, 32};

bool bounded(const MdbxKb0ProductLimits& limits, bool lexical) noexcept {
    constexpr MdbxKb0ProductLimits ceiling{};
    return limits.primary_rows <= ceiling.primary_rows &&
           limits.primary_bytes <= ceiling.primary_bytes &&
           limits.query_bytes <= ceiling.query_bytes &&
           (!lexical || (limits.lexical_bytes <= ceiling.lexical_bytes &&
                         limits.constructed_postings <= ceiling.constructed_postings &&
                         limits.visited_postings <= ceiling.visited_postings)) &&
           limits.candidates <= ceiling.candidates &&
           limits.metadata_bytes <= ceiling.metadata_bytes &&
           limits.cas_opens <= ceiling.cas_opens &&
           limits.verification_bytes <= ceiling.verification_bytes &&
           limits.result_bytes <= ceiling.result_bytes;
}

bool bounded_dot(const MdbxKb0ExactDotLimits& limits) noexcept {
    constexpr MdbxKb0ExactDotLimits ceiling{};
    return limits.generation_payload_bytes <= ceiling.generation_payload_bytes &&
           limits.binding_input_bytes <= ceiling.binding_input_bytes &&
           limits.score_coordinates <= ceiling.score_coordinates;
}

#ifdef AGENT_MEMORY_INTERNAL_PRODUCT_COMPACT
bool bounded_compact(const mdbx_detail::MdbxKb0CompactLimits& limits, std::size_t k) noexcept {
    constexpr mdbx_detail::MdbxKb0CompactLimits ceiling{};
    const auto& route = limits.routing;
    return bounded(limits.common, false) && k <= route.target_candidates &&
           route.target_candidates <= route.max_candidates && route.max_candidates <= limits.common.candidates &&
           route.refine_addresses_per_seed > 0 && route.refine_addresses_per_seed <= 32 &&
           route.max_overshoot <= ceiling.common.candidates && route.max_coarse_addresses <= ceiling.routing.max_coarse_addresses &&
           route.max_representatives <= ceiling.routing.max_representatives &&
           route.max_posting_entries <= ceiling.routing.max_posting_entries &&
           limits.model_bytes <= ceiling.model_bytes && limits.prepared_bytes <= ceiling.prepared_bytes &&
           limits.persisted_bytes <= ceiling.persisted_bytes && limits.score_code_bytes <= ceiling.score_code_bytes;
}
#endif

bool unexpired(std::chrono::steady_clock::time_point deadline) noexcept {
    return std::chrono::steady_clock::now() < deadline;
}

template<class Grant>
bool approves_operation(const Grant& grant, const std::string& prefix, std::size_t limit) noexcept {
    return unexpired(grant.valid_until) && !grant.authenticated_subject.empty() &&
           grant.authenticated_subject.size() <= 256 && !grant.audience.empty() &&
           grant.audience.size() <= 256 && grant.table_prefix == prefix &&
           grant.permits_ranking_population && grant.permits_environment_influence &&
           grant.approved_limit == limit && grant.targets.size() <= kMaxAuthorityTargets;
}

bool matches_binding(const MdbxKb0ProductTarget& target, const ProjectionVersionRef& version,
                     const ResourceRevisionRef& revision, const TextRange& range) noexcept {
    return mdbx_detail::same_projection_version(target.projection, version) &&
           target.resource.resource_id == revision.resource_id &&
           target.resource.generation == revision.generation &&
           target.resource.body_digest.algorithm == revision.body_digest.algorithm &&
           target.resource.body_digest.bytes == revision.body_digest.bytes &&
           target.range.offset == range.offset && target.range.length == range.length;
}

bool matches_target(const MdbxKb0ProductTarget& target, const SourceRefSummary& source,
                    const ProjectionVersionRef& version) noexcept {
    return source.resource_revision && matches_binding(target, version, *source.resource_revision, source.excerpt);
}

bool same_target(const MdbxKb0ProductTarget& a, const MdbxKb0ProductTarget& b) noexcept {
    return a.unit == b.unit && matches_binding(a, b.projection, b.resource, b.range);
}

bool approves_bm25(const MdbxKb0TrustedLocalGrant& grant,
                   const std::string& prefix, const ScopeId& scope,
                   const RetrievalQuery& query, const LexicalIndexDescriptor& descriptor) noexcept {
    return approves_operation(grant, prefix, query.limit) && grant.population == descriptor.ref &&
           grant.population.scope_id == scope && grant.approved_query == query.text;
}

bool supports_bm25(const LexicalIndexDescriptor& descriptor) noexcept {
    return descriptor.ref.projection_kind == ProjectionKind::Original &&
           descriptor.projection_schema_id == "original" && descriptor.projection_schema_version == 1 &&
           descriptor.tokenizer_fingerprint == "standard-v1" && descriptor.normalization_fingerprint == "lowercase-v1";
}

bool approves_dot(const MdbxKb0TrustedLocalExactDotGrant& grant,
                  const std::string& prefix, const ScopeId& scope, const RetrievalQuery& query) noexcept {
    const auto& embedding = query.embedding->values;
    return approves_operation(grant, prefix, query.limit) && !grant.index_name.empty() &&
           grant.index_name.size() <= 128 && !grant.generation_id.empty() && grant.generation_id.size() <= 128 &&
           grant.population.scope_id == scope && grant.approved_embedding.size() == embedding.size() &&
           std::memcmp(grant.approved_embedding.data(), embedding.data(), embedding.size() * sizeof(float)) == 0;
}

bool supports_dot(const ExactIndexSpaceDescriptor& space, std::size_t dimensions) noexcept {
    return space.schema_version == 1 && space.scalar_bits == 32 && space.metric == "dot" &&
           space.normalization == "none" && space.codec == "fp32-le-v1" &&
           space.projection_kind == ProjectionKind::Original && space.dimensions == dimensions &&
           !space.model_id.empty() && space.model_id.size() <= 256 && !space.recipe_id.empty() && space.recipe_id.size() <= 256;
}

bool finite_embedding(const Embedding& embedding) noexcept {
    return std::all_of(embedding.values.begin(), embedding.values.end(), [](float value) { return std::isfinite(value); });
}

ProductStatus source_status(mdbx_detail::RawMarkdownSourceStatus status) noexcept {
    using SourceStatus = mdbx_detail::RawMarkdownSourceStatus;
    if(status == SourceStatus::BudgetExceeded) return ProductStatus::BudgetExceeded;
    return ProductStatus::SourceUnavailable;
}

} // namespace

MdbxKb0RetrievalFacade::MdbxKb0RetrievalFacade(
    std::shared_ptr<MdbxStorageContext> context,
    ScopeId scope_id,
    ITokenizer& tokenizer,
    ProjectionAwareLexicalRetrieverOptions options,
    std::string table_prefix)
    : m_retriever(
        std::move(context), scope_id, tokenizer, options, std::move(table_prefix)),
      m_options(std::move(options)),
      m_scope_id(std::move(scope_id)) {}

RevisionBoundRetrievalTraceResponse MdbxKb0RetrievalFacade::retrieve_with_trace(
    const RetrievalQuery& query) const {
    auto response = m_retriever.retrieve_detailed(query);
    RevisionBoundRetrievalTraceResponse result;
    result.trace = make_revision_bound_retrieval_trace(
        query, m_scope_id, m_options, response,
        response.completeness == RevisionBoundCompleteness::Complete);
    result.response = std::move(response);
    return result;
}

RevisionBoundRetrievalResponse MdbxKb0RetrievalFacade::retrieve_detailed(
    const RetrievalQuery& query) const {
    return m_retriever.retrieve_detailed(query);
}

namespace {

struct ProductReadContext final {
    const MdbxStorageContext& storage;
    const std::string& prefix;
    const ScopeId& scope;
    const ProjectionAwareLexicalRetrieverOptions& options;
    const MdbxKnowledgeUnitStore& units;
    const MdbxProjectionStore& projections;
    const MdbxResourceManifestStorage& manifests;
    const MdbxResourceArtifactBindingStore& joins;
    const MdbxArtifactCatalog& catalog;
    const std::function<void()>& before_t1;
};

struct Bm25Request final {
    const MdbxPersistentLexicalIndex& lexical;
};

struct DotRequest final {
    const MdbxExactIndexGenerationStore& exact;
    const MdbxKb0TrustedLocalExactDotGrant& grant;
    const MdbxKb0ExactDotLimits& limits;
};

struct HybridRequest final {
    Bm25Request bm25;
    DotRequest dot;
};

#ifdef AGENT_MEMORY_INTERNAL_PRODUCT_COMPACT
struct CompactRequest final {
    const mdbx_detail::MdbxCompactGeneration& index;
    const mdbx_detail::MdbxKb0TrustedLocalCompactGrant& grant;
    const mdbx_detail::MdbxKb0CompactLimits& limits;
    const mdbx_detail::PackedR4Models* models;
};
using ProductRanker = std::variant<Bm25Request, DotRequest, HybridRequest, CompactRequest>;
#else
using ProductRanker = std::variant<Bm25Request, DotRequest, HybridRequest>;
#endif

// Every Dot member is eligible; BM25 can contribute fewer (or zero) ranks.
// Compare the exact fractions, avoiding floating-point tie drift. The two
// windows each have at most 16 ranks, so the cross products fit uint64_t.
std::optional<std::vector<KnowledgeUnitId>> fuse_reciprocal_ranks(
    const std::vector<KnowledgeUnitId>& lexical,
    const std::vector<MdbxExactDotPopulationHit>& dot
) {
    constexpr std::uint64_t rank_offset = 60;
    struct Fraction final { std::uint64_t numerator; std::uint64_t denominator; };
    std::map<KnowledgeUnitId, Fraction> scores;
    std::vector<KnowledgeUnitId> order;
    order.reserve(dot.size());
    for(std::size_t i = 0; i < dot.size(); ++i) {
        if(!scores.emplace(dot[i].unit, Fraction{1, rank_offset + i + 1}).second) return std::nullopt;
        order.push_back(dot[i].unit);
    }
    for(std::size_t i = 0; i < lexical.size(); ++i) {
        const auto row = scores.find(lexical[i]);
        if(row == scores.end() || row->second.numerator != 1) return std::nullopt;
        const auto lexical_denominator = rank_offset + i + 1;
        const auto dot_denominator = row->second.denominator;
        row->second = {lexical_denominator + dot_denominator, lexical_denominator * dot_denominator};
    }
    std::sort(order.begin(), order.end(), [&](KnowledgeUnitId a, KnowledgeUnitId b) {
        const auto& left = scores.at(a);
        const auto& right = scores.at(b);
        const auto x = left.numerator * right.denominator;
        const auto y = right.numerator * left.denominator;
        return x != y ? x > y : a < b;
    });
    return order;
}

MdbxKb0ProductResponse read_current_product(
    const RetrievalQuery& query,
    const ProductReadContext& sources,
    const ProductRanker& ranker,
    const std::vector<MdbxKb0ProductTarget>& targets,
    std::chrono::steady_clock::time_point deadline,
    const MdbxKb0ProductLimits& limits
) {
    using namespace mdbx_detail;
    const auto& context = sources.storage;
    const auto& prefix = sources.prefix;
    const auto& scope = sources.scope;
    const auto& options = sources.options;
    const auto& units = sources.units;
    const auto& projections = sources.projections;
    const auto& manifests = sources.manifests;
    const auto& joins = sources.joins;
    const auto& catalog = sources.catalog;
    const auto* hybrid = std::get_if<HybridRequest>(&ranker);
    const auto* bm25 = hybrid ? &hybrid->bm25 : std::get_if<Bm25Request>(&ranker);
    const auto* dot = hybrid ? &hybrid->dot : std::get_if<DotRequest>(&ranker);
#ifdef AGENT_MEMORY_INTERNAL_PRODUCT_COMPACT
    const auto* compact = std::get_if<CompactRequest>(&ranker);
#endif
    try {
        if((bm25 && !PersistentLexicalReadAccess::matches_namespace(bm25->lexical, context, prefix)) ||
           (dot && !MdbxExactDotReadAccess::matches_namespace(dot->exact, context, prefix, dot->grant.index_name)) ||
           !KnowledgeUnitReadAccess::matches_namespace(units, context, prefix) ||
           !ProjectionReadAccess::matches_namespace(projections, context, prefix) ||
           !ResourceManifestReadAccess::matches_namespace(manifests, context, prefix)) {
            return {ProductStatus::Unavailable, {}};
        }
        std::map<KnowledgeUnitId, const MdbxKb0ProductTarget*> allowed;
        for(const auto& target : targets) {
            if(target.unit.empty() || target.resource.resource_id.empty() ||
               target.resource.resource_id.value().size() > 4096 ||
               target.resource.generation == 0 ||
               target.resource.body_digest.algorithm != ResourceBodyDigestAlgorithm::Sha256 ||
               !is_valid_resource_body_digest(target.resource.body_digest) ||
               target.projection.derivation_fingerprint.size() > 256 ||
               !is_valid_projection_version(target.projection) || target.range.length == 0 ||
               !allowed.emplace(target.unit, &target).second) {
                return {ProductStatus::AuthorityUnavailable, {}};
            }
        }
        if(hybrid) {
            // Same complete typed allowlist, independent of host ordering.
            // The common population below then needs to check it only once.
            std::set<KnowledgeUnitId> compared;
            if(dot->grant.targets.size() != allowed.size()) return {ProductStatus::AuthorityUnavailable, {}};
            for(const auto& target : dot->grant.targets) {
                const auto row = allowed.find(target.unit);
                if(row == allowed.end() || !same_target(*row->second, target) || !compared.insert(target.unit).second)
                    return {ProductStatus::AuthorityUnavailable, {}};
            }
        }
        StandardTokenizer tokenizer;
        std::vector<Token> terms;
        if(bm25) {
            terms = tokenizer.tokenize(query.text).tokens;
            if(terms.empty()) return {ProductStatus::UnsupportedQuery, {}};
            if(terms.size() > kMaxQueryTerms) return {ProductStatus::BudgetExceeded, {}};
        }

        const auto connection = context.connection();
        auto* const environment = connection->env_handle();
        if(!environment) return {ProductStatus::Unavailable, {}};
        auto t0 = connection->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto snapshot = mdbx_txn_id(t0.handle());
        if(!unexpired(deadline)) return {ProductStatus::AuthorityUnavailable, {}};
        if(snapshot == 0 ||
           !TypedArtifactJoinReadAccess::matches_namespace(joins, prefix, t0) ||
           !ArtifactCatalogReadAccess::matches_namespace(catalog, prefix, t0)) {
            return {ProductStatus::Unavailable, {}};
        }

        RawMarkdownSourceBudget budget{limits.metadata_bytes, limits.cas_opens,
            limits.verification_bytes, limits.result_bytes};
        const auto census = units.primary_census_in_transaction(scope, KnowledgeUnitKind::Chunk,
            t0, {limits.primary_rows, std::min(limits.primary_bytes, budget.metadata_bytes)});
        if(census.status != MdbxCanonicalCensusStatus::Complete) {
            return {census.status == MdbxCanonicalCensusStatus::BudgetExceeded
                ? ProductStatus::BudgetExceeded : ProductStatus::Unavailable, {}};
        }
        budget.metadata_bytes -= census.bytes_examined;
        auto admission_limits = kAdmissionLimits;
        admission_limits.remaining_metadata_bytes = &budget.metadata_bytes;

        // Build the strict population from primary canonical evidence, not from
        // either derived membership table. This is bounded O(primary population).
        std::map<KnowledgeUnitId, FlatLexicalUnitInput> publication;
        std::map<KnowledgeUnitId, SearchProjection> originals;
        std::map<KnowledgeUnitId, MdbxExactDotExpectedMember> exact_population;
#ifdef AGENT_MEMORY_INTERNAL_PRODUCT_COMPACT
        CompactCanonicalPopulation compact_population;
        std::map<KnowledgeUnitId, const KnowledgeUnitEnvelope*> compact_units;
#endif
        std::set<KnowledgeUnitId> eligible;
        std::size_t remaining_terms = kMaxReferenceTerms;
        for(const auto& unit : census.units) {
            if(unit.lifecycle_state != KnowledgeUnitLifecycleState::Active) continue;
            if(unit.sources.size() != 1) return {ProductStatus::InconsistentSnapshot, {}};
            const auto& source = unit.sources.front();
            if(!is_valid_source_ref_summary(source) ||
               source.reference_mode != SourceReferenceMode::RevisionBoundQuote ||
               source.text_origin != SourceTextOrigin::OriginalText || !source.resource_revision ||
               source.resource_revision->body_digest.algorithm != ResourceBodyDigestAlgorithm::Sha256) {
                return {ProductStatus::InconsistentSnapshot, {}};
            }
            ProjectionVersionRef version;
            std::optional<SearchProjection> original;
            const OriginalProjectionListReader read_projection = [&](const ScopeId& id_scope,
                    const KnowledgeUnitId& id, ProjectionKind) {
                auto point = ProjectionReadAccess::find_original(projections, id_scope, id, unit.revision,
                    t0, admission_limits.projection_payload_bytes, admission_limits.remaining_metadata_bytes);
                std::vector<SearchProjection> match;
                if(point) {
                    version = point->version;
                    if(dot) original = *point;
                    match.push_back(std::move(*point));
                }
                return match;
            };
            const OriginalManifestReader read_manifest = [&](const ResourceId& resource) {
                return ResourceManifestReadAccess::find_bounded(manifests, resource, t0,
                    admission_limits.manifest_payload_bytes, admission_limits.manifest_records,
                    admission_limits.remaining_metadata_bytes);
            };
            if(!has_current_original_projection_with_readers(unit, read_projection, read_manifest, options))
                return {ProductStatus::InconsistentSnapshot, {}};

            std::vector<std::string> tokens;
            if(bm25) {
                auto normalized = tokenizer.tokenize(unit.primary_text).tokens;
                if(normalized.empty()) return {ProductStatus::InconsistentSnapshot, {}};
                if(normalized.size() > remaining_terms) return {ProductStatus::BudgetExceeded, {}};
                remaining_terms -= normalized.size();
                tokens.reserve(normalized.size());
                for(auto& token : normalized) tokens.push_back(std::move(token.text));
            }
            const auto authority = allowed.find(unit.id);
            if(authority != allowed.end()) {
                if(!matches_target(*authority->second, source, version))
                    return {ProductStatus::AuthorityUnavailable, {}};
                eligible.insert(unit.id);
            }
            if(bm25) {
                publication.emplace(unit.id, FlatLexicalUnitInput{scope, unit.id, ProjectionKind::Original,
                    source.resource_id, source.resource_revision->generation, unit.revision,
                    std::move(version), std::move(tokens)});
            }
            if(dot) {
                // The independent current Original proof above used this same point value.
                const auto point = originals.emplace(unit.id, std::move(*original)).first;
                exact_population.emplace(unit.id, MdbxExactDotExpectedMember{unit, point->second});
            }
#ifdef AGENT_MEMORY_INTERNAL_PRODUCT_COMPACT
            if(compact) {
                if(!compact_population.emplace(unit.id, CompactCanonicalBinding{
                    unit.id, std::move(version), *source.resource_revision}).second)
                    return {ProductStatus::InconsistentSnapshot, {}};
                compact_units.emplace(unit.id, &unit);
            }
#endif
        }
        if(eligible.size() != allowed.size()) return {ProductStatus::AuthorityUnavailable, {}};

        std::vector<RevisionBoundRetrievalResult> admitted;
        ProductStatus success = ProductStatus::Complete;
        std::vector<KnowledgeUnitId> lexical_order;
        // Every authorized canonical member is a Dot candidate, including
        // negative and zero scores, and the complete union must fit.
        if(dot && eligible.size() > limits.candidates) return {ProductStatus::BudgetExceeded, {}};
        if(bm25) {
            PersistentLexicalCandidateOptions rank;
            rank.scoring = PersistentLexicalScoring::Bm25;
            rank.max_candidates = limits.candidates;
            // Keep the option positive even with a zero operation visit cap.
            rank.max_postings_per_term = MdbxKb0ProductLimits{}.visited_postings;
            const auto ranked = score_authorized_selected_reference_terms(bm25->lexical, t0, publication,
                limits.lexical_bytes, terms, rank, eligible,
                {limits.query_bytes, limits.visited_postings, limits.constructed_postings});
            switch(ranked.completeness) {
            case PersistentLexicalCandidateCompleteness::Complete: break;
            case PersistentLexicalCandidateCompleteness::Truncated: return {ProductStatus::BudgetExceeded, {}};
            case PersistentLexicalCandidateCompleteness::UnsupportedQuery: return {ProductStatus::UnsupportedQuery, {}};
            case PersistentLexicalCandidateCompleteness::InconsistentSnapshot: return {ProductStatus::InconsistentSnapshot, {}};
            }
            if(hybrid) lexical_order.reserve(ranked.candidates.size());
            else admitted.reserve(ranked.candidates.size());
            for(const auto& candidate : ranked.candidates) {
                auto hit = admit_persistent_lexical_candidate_in_transaction(candidate, scope, context,
                    prefix, units, projections, manifests, t0, options, admission_limits);
                const auto authority = allowed.find(hit.knowledge_unit_id);
                if(hit.freshness != RevisionBoundFreshness::Current || !hit.source ||
                   authority == allowed.end() ||
                   !matches_target(*authority->second, *hit.source, candidate.projection_version)) {
                    return {ProductStatus::InconsistentSnapshot, {}};
                }
                if(hybrid) lexical_order.push_back(hit.knowledge_unit_id);
                else admitted.push_back(std::move(hit));
            }
        }
        if(dot) {
            const auto ranked = MdbxExactDotReadAccess::capture_population(dot->exact, t0, prefix,
                dot->grant.population, query.embedding->values, exact_population, eligible,
                {dot->limits.generation_payload_bytes, dot->limits.binding_input_bytes, dot->limits.score_coordinates},
                dot->grant.generation_id);
            if(ranked.hits.size() != eligible.size()) return {ProductStatus::InconsistentSnapshot, {}};
            admitted.reserve(ranked.hits.size());
            const auto stage_source = [&](KnowledgeUnitId id) {
                const auto& unit = exact_population.at(id).unit;
                // Ranking was already applied. The source plan needs the
                // verified binding, not a rank or a narrowed score.
                admitted.push_back(make_current_original_summary(unit, unit.sources.front(), 0.0F));
            };
            if(hybrid) {
                const auto order = fuse_reciprocal_ranks(lexical_order, ranked.hits);
                if(!order) return {ProductStatus::InconsistentSnapshot, {}};
                for(const auto id : *order) stage_source(id);
            } else {
                for(const auto& hit : ranked.hits) stage_source(hit.unit);
            }
        }
#ifdef AGENT_MEMORY_INTERNAL_PRODUCT_COMPACT
        if(compact) {
            if(compact_population.size() != compact->grant.population.documents)
                return {ProductStatus::InconsistentSnapshot, {}};
            auto remaining = compact->limits.persisted_bytes;
            const auto ranked = query_compact_r4(compact->index, t0, compact->grant.population, compact_population,
                eligible, *query.embedding, compact->limits.routing, limits.candidates, remaining,
                compact->limits.score_code_bytes, compact->grant.generation,
                {compact->models, compact->grant.approved_shortlist,
                 compact->limits.model_bytes, compact->limits.prepared_bytes});
            if(ranked.route_status == index_detail::R4ReferenceStatus::BudgetExceeded)
                return {ProductStatus::BudgetExceeded, {}};
            success = ranked.exhaustive_eligible_coverage ? ProductStatus::Complete : ProductStatus::Approximate;
            admitted.reserve(ranked.provisional_hits.size());
            for(const auto& hit : ranked.provisional_hits) {
                const auto& unit = *compact_units.at(hit.unit);
                admitted.push_back(make_current_original_summary(unit, unit.sources.front(), 0.0F));
            }
        }
#endif

        std::optional<RawMarkdownSourcePlan> plan;
        if(!admitted.empty()) {
            auto prepared = RawMarkdownSourceReadAccess::prepare(
                scope, prefix, admitted, joins, catalog, t0, budget);
            if(prepared.status != RawMarkdownSourceStatus::Ready || !prepared.plan)
                return {source_status(prepared.status), {}};
            plan = std::move(prepared.plan);
        }
        t0.commit();

        if(!unexpired(deadline)) return {ProductStatus::AuthorityUnavailable, {}};
        std::vector<std::string> verified_bytes;
        if(plan) {
            auto verified = RawMarkdownSourceReadAccess::verify(catalog.raw_cas(), std::move(*plan));
            if(verified.status != RawMarkdownSourceStatus::Ready)
                return {source_status(verified.status), {}};
            verified_bytes = std::move(verified.bytes);
        }
        if(sources.before_t1) sources.before_t1();
        if(connection->env_handle() != environment) return {ProductStatus::InconsistentSnapshot, {}};
        auto t1 = connection->transaction(mdbxc::TransactionMode::READ_ONLY);
        if(mdbx_txn_env(t1.handle()) != environment || mdbx_txn_id(t1.handle()) != snapshot)
            return {ProductStatus::InconsistentSnapshot, {}};
        t1.commit();
        if(!unexpired(deadline)) return {ProductStatus::AuthorityUnavailable, {}};
        if(verified_bytes.size() != admitted.size()) return {ProductStatus::SourceUnavailable, {}};

        // The scorer emits exactly one result per numeric unit ID. Source
        // verification and the whole-query witness precede final K.
        MdbxKb0ProductResponse result{success, {}};
        for(std::size_t i = 0; i < admitted.size() && i < query.limit; ++i)
            result.hits.push_back({admitted[i].knowledge_unit_id, std::move(verified_bytes[i])});
        return result;
    } catch(const ProjectionAwareLexicalRetrievalBudgetExceeded&) {
        return {ProductStatus::BudgetExceeded, {}};
    } catch(const MdbxExactDotReadBudgetExceeded&) {
        return {ProductStatus::BudgetExceeded, {}};
#ifdef AGENT_MEMORY_INTERNAL_PRODUCT_COMPACT
    } catch(const CompactGenerationMismatch&) {
        return {ProductStatus::AuthorityUnavailable, {}};
#endif
    } catch(const std::length_error&) {
        return {ProductStatus::BudgetExceeded, {}};
    } catch(const IndexGenerationError& error) {
        if(error.code() == IndexGenerationFailure::Conflict)
            return {ProductStatus::AuthorityUnavailable, {}};
        return {ProductStatus::InconsistentSnapshot, {}};
    } catch(const MdbxPersistedMetadataError&) {
        return {ProductStatus::InconsistentSnapshot, {}};
#ifdef AGENT_MEMORY_INTERNAL_PRODUCT_COMPACT
    } catch(const std::invalid_argument&) {
        return {compact ? ProductStatus::InconsistentSnapshot : ProductStatus::Unavailable, {}};
#endif
    } catch(const std::exception&) {
        return {ProductStatus::Unavailable, {}};
    }
}

} // namespace

MdbxKb0ProductResponse MdbxKb0RetrievalFacade::retrieve_product_bm25(
    const RetrievalQuery& query,
    const MdbxKb0ProductSources& sources,
    const MdbxKb0TrustedLocalGrant* grant,
    const MdbxKb0ProductLimits& limits
) const {
    if(!query.metadata_filters.empty() || query.embedding || !query.has_text() || query.limit == 0)
        return {ProductStatus::UnsupportedQuery, {}};
    if(!bounded(limits, true) || query.text.size() > limits.query_bytes || query.limit > limits.candidates)
        return {ProductStatus::BudgetExceeded, {}};
    const auto& prefix = m_retriever.m_table_prefix;
    const auto& descriptor = sources.lexical.descriptor();
    if(!grant || !approves_bm25(*grant, prefix, m_scope_id, query, descriptor))
        return {ProductStatus::AuthorityUnavailable, {}};
    if(!supports_bm25(descriptor))
        return {ProductStatus::Unavailable, {}};
    return read_current_product(query,
        {*m_retriever.m_context, prefix, m_scope_id, m_options, sources.units, sources.projections,
         sources.manifests, sources.joins, sources.catalog, m_retriever.m_candidate_hook_for_testing},
        Bm25Request{sources.lexical}, grant->targets, grant->valid_until, limits);
}

MdbxKb0ProductResponse MdbxKb0RetrievalFacade::retrieve_product_exact_dot(
    const RetrievalQuery& query,
    const MdbxKb0ExactDotSources& sources,
    const MdbxKb0TrustedLocalExactDotGrant* grant,
    const MdbxKb0ExactDotLimits& limits
) const {
    if(!query.text.empty() || !query.has_embedding() || !query.metadata_filters.empty() || query.limit == 0)
        return {ProductStatus::UnsupportedQuery, {}};
    const auto& embedding = *query.embedding;
    if(!bounded(limits.common, false) || !bounded_dot(limits) ||
       embedding.dimension() > limits.common.query_bytes / sizeof(float) || query.limit > limits.common.candidates)
        return {ProductStatus::BudgetExceeded, {}};
    if(!finite_embedding(embedding))
        return {ProductStatus::UnsupportedQuery, {}};
    const auto& prefix = m_retriever.m_table_prefix;
    if(!grant || !approves_dot(*grant, prefix, m_scope_id, query))
        return {ProductStatus::AuthorityUnavailable, {}};
    if(!supports_dot(grant->population, embedding.dimension()))
        return {ProductStatus::UnsupportedQuery, {}};
    return read_current_product(query,
        {*m_retriever.m_context, prefix, m_scope_id, m_options, sources.units, sources.projections,
         sources.manifests, sources.joins, sources.catalog, m_retriever.m_candidate_hook_for_testing},
        DotRequest{sources.exact, *grant, limits}, grant->targets, grant->valid_until, limits.common);
}

MdbxKb0ProductResponse MdbxKb0RetrievalFacade::retrieve_product_hybrid(
    const RetrievalQuery& query,
    const MdbxKb0HybridSources& sources,
    const MdbxKb0TrustedLocalHybridGrant* grant,
    const MdbxKb0ExactDotLimits& limits
) const {
    if(!query.has_text() || !query.has_embedding() || !query.metadata_filters.empty() || query.limit == 0)
        return {ProductStatus::UnsupportedQuery, {}};
    const auto& embedding = *query.embedding;
    const auto& common = limits.common;
    if(!bounded(common, true) || !bounded_dot(limits) || query.limit > common.candidates ||
       query.text.size() > common.query_bytes ||
       embedding.dimension() > (common.query_bytes - query.text.size()) / sizeof(float))
        return {ProductStatus::BudgetExceeded, {}};
    if(!finite_embedding(embedding)) return {ProductStatus::UnsupportedQuery, {}};
    const auto& prefix = m_retriever.m_table_prefix;
    const auto& descriptor = sources.lexical.descriptor();
    if(!grant || grant->approved_fusion != MdbxKb0HybridFusion::ReciprocalRank60 ||
       !approves_bm25(grant->lexical, prefix, m_scope_id, query, descriptor) ||
       !approves_dot(grant->exact, prefix, m_scope_id, query) ||
       grant->lexical.authenticated_subject != grant->exact.authenticated_subject ||
       grant->lexical.audience != grant->exact.audience)
        return {ProductStatus::AuthorityUnavailable, {}};
    if(!supports_bm25(descriptor)) return {ProductStatus::Unavailable, {}};
    if(!supports_dot(grant->exact.population, embedding.dimension())) return {ProductStatus::UnsupportedQuery, {}};
    return read_current_product(query,
        {*m_retriever.m_context, prefix, m_scope_id, m_options, sources.units, sources.projections,
         sources.manifests, sources.joins, sources.catalog, m_retriever.m_candidate_hook_for_testing},
        HybridRequest{{sources.lexical}, {sources.exact, grant->exact, limits}}, grant->lexical.targets,
        std::min(grant->lexical.valid_until, grant->exact.valid_until), common);
}

#ifdef AGENT_MEMORY_INTERNAL_PRODUCT_COMPACT
MdbxKb0ProductResponse mdbx_detail::MdbxKb0CompactReadAccess::retrieve(
    const MdbxKb0RetrievalFacade& facade, const RetrievalQuery& query,
    const MdbxKb0CompactSources& sources, const MdbxKb0TrustedLocalCompactGrant* grant,
    const MdbxKb0CompactLimits& limits
) {
    if(!query.text.empty() || !query.has_embedding() || !query.metadata_filters.empty() || query.limit == 0)
        return {ProductStatus::UnsupportedQuery, {}};
    const auto& embedding = *query.embedding;
    if(embedding.dimension() != compact_int8_dimensions || !finite_embedding(embedding) ||
       std::none_of(embedding.values.begin(), embedding.values.end(), [](float x) { return x != 0.0F; }))
        return {ProductStatus::UnsupportedQuery, {}};
    if(!bounded_compact(limits, query.limit) || embedding.dimension() > limits.common.query_bytes / sizeof(float))
        return {ProductStatus::BudgetExceeded, {}};
    const auto& retriever = facade.m_retriever;
    const auto& prefix = retriever.m_table_prefix;
    const auto& scope = facade.m_scope_id;
    if(!grant || !approves_operation(*grant, prefix, query.limit) || grant->generation.id == 0 ||
       grant->generation.seal == CompactDigest{} ||
       grant->index_name.empty() || grant->index_name.size() > 96 || grant->population.scope != scope ||
       grant->approved_embedding.size() != embedding.dimension() ||
       std::memcmp(grant->approved_embedding.data(), embedding.values.data(), embedding.dimension() * sizeof(float)) != 0)
        return {ProductStatus::AuthorityUnavailable, {}};
    if(grant->population.packed.has_value() != (sources.models != nullptr) ||
       (grant->approved_shortlist && (!sources.models || grant->approved_shortlist < query.limit ||
                                     grant->approved_shortlist > limits.common.candidates)) ||
       !sources.index.matches_index(*retriever.m_context, grant->index_name))
        return {ProductStatus::AuthorityUnavailable, {}};
    return read_current_product(query,
        {*retriever.m_context, prefix, scope, facade.m_options, sources.units, sources.projections,
         sources.manifests, sources.joins, sources.catalog, retriever.m_candidate_hook_for_testing},
        CompactRequest{sources.index, *grant, limits, sources.models}, grant->targets, grant->valid_until, limits.common);
}
#endif

void MdbxKb0RetrievalFacade::set_read_hook_for_testing(std::function<void()> hook) {
    m_retriever.set_read_hook_for_testing(std::move(hook));
}

void MdbxKb0RetrievalFacade::set_candidate_hook_for_testing(
    std::function<void()> hook) {
    m_retriever.set_candidate_hook_for_testing(std::move(hook));
}

} // namespace agent_memory

#endif // AGENT_MEMORY_HAS_MDBX
