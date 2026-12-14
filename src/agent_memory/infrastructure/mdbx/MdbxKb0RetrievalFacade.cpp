#include "MdbxKb0RetrievalFacade.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include "MdbxExactIndexGenerationStoreInternal.hpp"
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

bool matches_target(const MdbxKb0ProductTarget& target, const SourceRefSummary& source,
                    const ProjectionVersionRef& version) noexcept {
    if(!source.resource_revision) return false;
    const auto& revision = *source.resource_revision;
    return mdbx_detail::same_projection_version(target.projection, version) &&
           target.resource.resource_id == revision.resource_id &&
           target.resource.generation == revision.generation &&
           target.resource.body_digest.algorithm == revision.body_digest.algorithm &&
           target.resource.body_digest.bytes == revision.body_digest.bytes &&
           target.range.offset == source.excerpt.offset &&
           target.range.length == source.excerpt.length;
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

MdbxKb0ProductResponse read_current_product(
    const RetrievalQuery& query,
    const ProductReadContext& sources,
    const std::variant<Bm25Request, DotRequest>& ranker,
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
    const auto* bm25 = std::get_if<Bm25Request>(&ranker);
    const auto* dot = std::get_if<DotRequest>(&ranker);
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
            } else {
                // The independent current Original proof above used this same point value.
                const auto point = originals.emplace(unit.id, std::move(*original)).first;
                exact_population.emplace(unit.id, MdbxExactDotExpectedMember{unit, point->second});
            }
        }
        if(eligible.size() != allowed.size()) return {ProductStatus::AuthorityUnavailable, {}};

        std::vector<RevisionBoundRetrievalResult> admitted;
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
            admitted.reserve(ranked.candidates.size());
            for(const auto& candidate : ranked.candidates) {
                auto hit = admit_persistent_lexical_candidate_in_transaction(candidate, scope, context,
                    prefix, units, projections, manifests, t0, options, admission_limits);
                const auto authority = allowed.find(hit.knowledge_unit_id);
                if(hit.freshness != RevisionBoundFreshness::Current || !hit.source ||
                   authority == allowed.end() ||
                   !matches_target(*authority->second, *hit.source, candidate.projection_version)) {
                    return {ProductStatus::InconsistentSnapshot, {}};
                }
                admitted.push_back(std::move(hit));
            }
        } else {
            // Every authorized canonical member is a dot candidate, including
            // negative and zero scores. The complete window must fit before scoring.
            if(eligible.size() > limits.candidates) return {ProductStatus::BudgetExceeded, {}};
            const auto ranked = MdbxExactDotReadAccess::capture_population(dot->exact, t0, prefix,
                dot->grant.population, query.embedding->values, exact_population, eligible,
                {dot->limits.generation_payload_bytes, dot->limits.binding_input_bytes, dot->limits.score_coordinates},
                dot->grant.generation_id);
            if(ranked.hits.size() != eligible.size()) return {ProductStatus::InconsistentSnapshot, {}};
            admitted.reserve(ranked.hits.size());
            for(const auto& hit : ranked.hits) {
                const auto& unit = exact_population.at(hit.unit).unit;
                // Dot ranking was already applied in double. The raw source
                // plan needs the verified binding, not a narrowed score.
                admitted.push_back(make_current_original_summary(unit, unit.sources.front(), 0.0F));
            }
        }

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
        MdbxKb0ProductResponse result{ProductStatus::Complete, {}};
        for(std::size_t i = 0; i < admitted.size() && i < query.limit; ++i)
            result.hits.push_back({admitted[i].knowledge_unit_id, std::move(verified_bytes[i])});
        return result;
    } catch(const ProjectionAwareLexicalRetrievalBudgetExceeded&) {
        return {ProductStatus::BudgetExceeded, {}};
    } catch(const MdbxExactDotReadBudgetExceeded&) {
        return {ProductStatus::BudgetExceeded, {}};
    } catch(const std::length_error&) {
        return {ProductStatus::BudgetExceeded, {}};
    } catch(const IndexGenerationError& error) {
        if(error.code() == IndexGenerationFailure::Conflict)
            return {ProductStatus::AuthorityUnavailable, {}};
        return {ProductStatus::InconsistentSnapshot, {}};
    } catch(const MdbxPersistedMetadataError&) {
        return {ProductStatus::InconsistentSnapshot, {}};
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
    if(!grant || !approves_operation(*grant, prefix, query.limit) || grant->population != descriptor.ref ||
       grant->population.scope_id != m_scope_id || grant->approved_query != query.text)
        return {ProductStatus::AuthorityUnavailable, {}};
    if(descriptor.ref.projection_kind != ProjectionKind::Original ||
       descriptor.projection_schema_id != "original" || descriptor.projection_schema_version != 1 ||
       descriptor.tokenizer_fingerprint != "standard-v1" || descriptor.normalization_fingerprint != "lowercase-v1")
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
    const auto& embedding = query.embedding->values;
    const MdbxKb0ExactDotLimits ceilings;
    if(!bounded(limits.common, false) || embedding.size() > limits.common.query_bytes / sizeof(float) ||
       query.limit > limits.common.candidates || limits.generation_payload_bytes > ceilings.generation_payload_bytes ||
       limits.binding_input_bytes > ceilings.binding_input_bytes || limits.score_coordinates > ceilings.score_coordinates)
        return {ProductStatus::BudgetExceeded, {}};
    if(!std::all_of(embedding.begin(), embedding.end(), [](float value) { return std::isfinite(value); }))
        return {ProductStatus::UnsupportedQuery, {}};
    const auto& prefix = m_retriever.m_table_prefix;
    if(!grant || !approves_operation(*grant, prefix, query.limit) || grant->index_name.empty() ||
       grant->index_name.size() > 128 || grant->generation_id.empty() || grant->generation_id.size() > 128 ||
       grant->population.scope_id != m_scope_id || grant->approved_embedding.size() != embedding.size() ||
       std::memcmp(grant->approved_embedding.data(), embedding.data(), embedding.size() * sizeof(float)) != 0)
        return {ProductStatus::AuthorityUnavailable, {}};
    const auto& space = grant->population;
    if(space.schema_version != 1 || space.scalar_bits != 32 || space.metric != "dot" ||
       space.normalization != "none" || space.codec != "fp32-le-v1" ||
       space.projection_kind != ProjectionKind::Original || space.dimensions != embedding.size() ||
       space.model_id.empty() || space.model_id.size() > 256 || space.recipe_id.empty() || space.recipe_id.size() > 256)
        return {ProductStatus::UnsupportedQuery, {}};
    return read_current_product(query,
        {*m_retriever.m_context, prefix, m_scope_id, m_options, sources.units, sources.projections,
         sources.manifests, sources.joins, sources.catalog, m_retriever.m_candidate_hook_for_testing},
        DotRequest{sources.exact, *grant, limits}, grant->targets, grant->valid_until, limits.common);
}

void MdbxKb0RetrievalFacade::set_read_hook_for_testing(std::function<void()> hook) {
    m_retriever.set_read_hook_for_testing(std::move(hook));
}

void MdbxKb0RetrievalFacade::set_candidate_hook_for_testing(
    std::function<void()> hook) {
    m_retriever.set_candidate_hook_for_testing(std::move(hook));
}

} // namespace agent_memory

#endif // AGENT_MEMORY_HAS_MDBX
