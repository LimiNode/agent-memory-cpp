#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_KB0_RETRIEVAL_FACADE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_KB0_RETRIEVAL_FACADE_HPP_INCLUDED

/// \file MdbxKb0RetrievalFacade.hpp
/// \brief Small host-facing composition of KB-0 retrieval and trace.

#include "MdbxSnapshotRevisionBoundRetriever.hpp"

#include <agent_memory/retrieval/RevisionBoundRetrievalTrace.hpp>

#include <functional>
#include <memory>
#include <string>

#if AGENT_MEMORY_HAS_MDBX
#include "MdbxExactIndexGenerationStore.hpp"
#include <agent_memory/lexical/PersistentLexicalIndex.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace agent_memory {

class MdbxArtifactCatalog;
class MdbxKnowledgeUnitStore;
class MdbxPersistentLexicalIndex;
class MdbxProjectionStore;
class MdbxResourceArtifactBindingStore;
class MdbxResourceManifestStorage;

/// \brief Host-opened storage handles for the read-only Product BM25 route.
/// \note Resolve and retain every handle before the operation. All handles
/// must belong to the facade's exact MDBX environment and physical namespace.
struct MdbxKb0ProductSources final {
    const MdbxPersistentLexicalIndex& lexical;
    const MdbxKnowledgeUnitStore& units;
    const MdbxProjectionStore& projections;
    const MdbxResourceManifestStorage& manifests;
    const MdbxResourceArtifactBindingStore& joins;
    const MdbxArtifactCatalog& catalog;
};

/// \brief Host-opened storage handles for the read-only Product Exact Dot route.
struct MdbxKb0ExactDotSources final {
    const MdbxExactIndexGenerationStore& exact;
    const MdbxKnowledgeUnitStore& units;
    const MdbxProjectionStore& projections;
    const MdbxResourceManifestStorage& manifests;
    const MdbxResourceArtifactBindingStore& joins;
    const MdbxArtifactCatalog& catalog;
};

/// \brief One pre-opened lexical and one exact index in the shared T0 namespace.
struct MdbxKb0HybridSources final {
    const MdbxPersistentLexicalIndex& lexical;
    const MdbxExactIndexGenerationStore& exact;
    const MdbxKnowledgeUnitStore& units;
    const MdbxProjectionStore& projections;
    const MdbxResourceManifestStorage& manifests;
    const MdbxResourceArtifactBindingStore& joins;
    const MdbxArtifactCatalog& catalog;
};

/// \brief One exact source range and its public unit identity authorized for delivery.
struct MdbxKb0ProductTarget final {
    KnowledgeUnitId unit;
    ProjectionVersionRef projection;
    ResourceRevisionRef resource;
    TextRange range;
};

/// \brief Operation-bound evidence supplied by an authenticated trusted local host.
/// \note Only the host may mint this evidence. The host must keep its decision
/// immutable through T1; copying a revocable policy decision is not sufficient.
/// The selected descriptor population and its influence on rank/completion are
/// approved independently of the exact target allowlist. No entry means deny.
struct MdbxKb0TrustedLocalGrant final {
    std::string authenticated_subject;
    std::string audience;
    std::string table_prefix;
    LexicalIndexDescriptorRef population;
    std::string approved_query;
    std::size_t approved_limit = 0;
    std::chrono::steady_clock::time_point valid_until{};
    bool permits_ranking_population = false;
    /// \brief Explicitly accepts whole-environment influence on timing and
    /// coarse outcomes for this audience. Does not authorize any extra hits.
    bool permits_environment_influence = false;
    std::vector<MdbxKb0ProductTarget> targets;
};

/// \brief Explicit authorization for a selected FP32 dot generation and query.
/// \note Same trusted-local and immutable-through-T1 rules as BM25. The host
/// attests model/recipe provenance and binds the approved FP32 query bytes;
/// this is not a cryptographic model attestation or a live revocation proof.
struct MdbxKb0TrustedLocalExactDotGrant final {
    std::string authenticated_subject;
    std::string audience;
    std::string table_prefix;
    std::string index_name;
    std::string generation_id;
    ExactIndexSpaceDescriptor population;
    std::vector<float> approved_embedding;
    std::size_t approved_limit = 0;
    std::chrono::steady_clock::time_point valid_until{};
    bool permits_ranking_population = false;
    bool permits_environment_influence = false;
    std::vector<MdbxKb0ProductTarget> targets;
};

enum class MdbxKb0HybridFusion : std::uint8_t {
    Unspecified,
    ReciprocalRank60
};

/// \brief Host approval of the two rankers as one request and one disclosure.
/// \note Both grants must approve the same subject, audience and exact target
/// set. Individually valid grants without explicit fusion approval are not
/// sufficient. Both decisions must remain immutable through T1.
struct MdbxKb0TrustedLocalHybridGrant final {
    MdbxKb0TrustedLocalGrant lexical;
    MdbxKb0TrustedLocalExactDotGrant exact;
    MdbxKb0HybridFusion approved_fusion = MdbxKb0HybridFusion::Unspecified;
};

/// \brief Literal reference-route caps; a caller may lower but not raise them.
struct MdbxKb0ProductLimits final {
    std::size_t primary_rows = 128;
    std::size_t primary_bytes = 256U * 1024U;
    std::size_t query_bytes = 4096;
    std::size_t lexical_bytes = 256U * 1024U;
    std::size_t constructed_postings = 8192;
    std::size_t visited_postings = 8192;
    std::size_t candidates = 16;
    /// Aggregate metadata keys and accepted value bytes across all T0 reads
    /// except the independently capped lexical index payload.
    std::size_t metadata_bytes = 256U * 1024U;
    std::size_t cas_opens = 16;
    std::uint64_t verification_bytes = 8U * 1024U * 1024U;
    std::uint64_t result_bytes = 256U * 1024U;
};

/// \brief Literal Exact Dot caps, independent of the shared metadata/CAS caps.
struct MdbxKb0ExactDotLimits final {
    /// The lexical payload and postings fields are not used by Exact Dot.
    MdbxKb0ProductLimits common;
    std::size_t generation_payload_bytes = 1024U * 1024U;
    std::size_t binding_input_bytes = 256U * 1024U;
    std::size_t score_coordinates = 32768;
};

enum class MdbxKb0ProductStatus : std::uint8_t {
    Complete,
    UnsupportedQuery,
    BudgetExceeded,
    AuthorityUnavailable,
    InconsistentSnapshot,
    SourceUnavailable,
    Unavailable,
    /// A valid source-verified window; unvisited eligible members may remain.
    Approximate
};

/// \brief The only fields the first profile can disclose.
struct MdbxKb0ProductHit final {
    KnowledgeUnitId unit;
    std::string source_bytes;
};

struct MdbxKb0ProductResponse final {
    MdbxKb0ProductStatus status = MdbxKb0ProductStatus::Unavailable;
    std::vector<MdbxKb0ProductHit> hits;
};

/// \brief Composes KB-0 snapshot reads and explicit bounded Product retrieval.
///
/// The legacy entry points retain bounded lexical candidate production and
/// `SummaryOnly` materialization. The opt-in Product routes verify source
/// bytes before release, with no new DBI, fallback or default activation.
class MdbxKb0RetrievalFacade final {
public:
    MdbxKb0RetrievalFacade(
        std::shared_ptr<MdbxStorageContext> context,
        ScopeId scope_id,
        ITokenizer& tokenizer,
        ProjectionAwareLexicalRetrieverOptions options = {},
        std::string table_prefix = "agent_memory");

    [[nodiscard]] RevisionBoundRetrievalTraceResponse retrieve_with_trace(
        const RetrievalQuery& query) const;

    [[nodiscard]] RevisionBoundRetrievalResponse retrieve_detailed(
        const RetrievalQuery& query) const;

    /// \brief Explicit opt-in current Original/Raw Markdown BM25 reference.
    /// \note Requires pre-opened canonical, lexical and source handles. The
    /// request cannot create DBIs or acquire a storage writer. Only the trusted host
    /// invokes this method; it explicitly accepts that other scopes in the environment
    /// can influence timing and coarse outcomes. Do not expose it to a hostile observer.
    /// The host authenticates the subject, routes to the grant's audience, and keeps
    /// the operation-bound approval current through T1. No network or policy
    /// callback runs inside the datastore. Every refusal has no hits.
    [[nodiscard]] MdbxKb0ProductResponse retrieve_product_bm25(
        const RetrievalQuery& query,
        const MdbxKb0ProductSources& sources,
        const MdbxKb0TrustedLocalGrant* grant,
        const MdbxKb0ProductLimits& limits = {}) const;

    /// \brief Explicit opt-in current Original/Raw Markdown Exact Dot reference.
    /// \note Requires one finite embedding with no text or filters. Completeness
    /// requires equality between the selected generation and the independently
    /// checked canonical population in T0. Output remains limited to authorized
    /// IDs and verified bytes, with no score or generation disclosure.
    [[nodiscard]] MdbxKb0ProductResponse retrieve_product_exact_dot(
        const RetrievalQuery& query,
        const MdbxKb0ExactDotSources& sources,
        const MdbxKb0TrustedLocalExactDotGrant* grant,
        const MdbxKb0ExactDotLimits& limits = {}) const;

    /// \brief Explicit opt-in BM25 + Exact Dot with reciprocal rank fusion.
    /// \note Both complete windows must describe the same current canonical
    /// population and share the same eligibility set and metadata budget.
    /// RRF uses equal weights, ranks starting at 1, k=60, and numeric unit-ID
    /// ties. Missing rank contributes zero. No fallback or implicit dispatch.
    /// Both lexical and exact work caps in limits apply, and common.query_bytes
    /// bounds the combined raw text and FP32 input. No scores are disclosed.
    [[nodiscard]] MdbxKb0ProductResponse retrieve_product_hybrid(
        const RetrievalQuery& query,
        const MdbxKb0HybridSources& sources,
        const MdbxKb0TrustedLocalHybridGrant* grant,
        const MdbxKb0ExactDotLimits& limits = {}) const;

    void set_read_hook_for_testing(std::function<void()> hook);
    /// \brief Sets an interleaving hook before final admission; for Product
    /// routes it runs outside MDBX after byte verification and before T1.
    void set_candidate_hook_for_testing(std::function<void()> hook);

private:
    friend struct mdbx_detail::MdbxKb0CompactReadAccess;
    MdbxSnapshotRevisionBoundRetriever m_retriever;
    ProjectionAwareLexicalRetrieverOptions m_options;
    ScopeId m_scope_id;
};

} // namespace agent_memory

#endif // AGENT_MEMORY_HAS_MDBX

#endif
