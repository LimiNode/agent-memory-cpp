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
#include <agent_memory/lexical/PersistentLexicalIndex.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace agent_memory {

class MdbxArtifactCatalog;
class MdbxPersistentLexicalIndex;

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
    std::vector<MdbxKb0ProductTarget> targets;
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
    std::size_t metadata_bytes = 256U * 1024U;
    std::size_t cas_opens = 16;
    std::uint64_t verification_bytes = 8U * 1024U * 1024U;
    std::uint64_t result_bytes = 256U * 1024U;
};

enum class MdbxKb0ProductStatus : std::uint8_t {
    Complete,
    UnsupportedQuery,
    BudgetExceeded,
    AuthorityUnavailable,
    InconsistentSnapshot,
    SourceUnavailable,
    Unavailable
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

/// \brief Composes KB-0 snapshot reads and the explicit Product BM25 reference.
///
/// The legacy entry points retain bounded lexical candidate production and
/// `SummaryOnly` materialization. The distinct Product BM25 entry point verifies
/// source bytes before release; it adds no DBI, fallback or default activation.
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
    /// \note Requires a pre-opened lexical index and CAS catalog in this facade's
    /// exact context and namespace. Only the trusted host invokes this method;
    /// it authenticates the subject, routes to the grant's audience, and keeps
    /// the operation-bound approval current through T1. No network or policy
    /// callback runs inside the datastore. Every refusal has no hits.
    [[nodiscard]] MdbxKb0ProductResponse retrieve_product_bm25(
        const RetrievalQuery& query,
        const MdbxPersistentLexicalIndex& lexical,
        const MdbxArtifactCatalog& catalog,
        const MdbxKb0TrustedLocalGrant* grant,
        const MdbxKb0ProductLimits& limits = {}) const;

    void set_read_hook_for_testing(std::function<void()> hook);
    /// \brief Sets an interleaving hook before final admission; for Product
    /// BM25 it runs outside MDBX after byte verification and before T1.
    void set_candidate_hook_for_testing(std::function<void()> hook);

private:
    MdbxSnapshotRevisionBoundRetriever m_retriever;
    ProjectionAwareLexicalRetrieverOptions m_options;
    ScopeId m_scope_id;
};

} // namespace agent_memory

#endif // AGENT_MEMORY_HAS_MDBX

#endif
