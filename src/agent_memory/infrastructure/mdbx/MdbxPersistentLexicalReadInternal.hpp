#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_PERSISTENT_LEXICAL_READ_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_PERSISTENT_LEXICAL_READ_INTERNAL_HPP_INCLUDED

#include "MdbxPersistentLexicalCandidateAdapter.hpp"

#if AGENT_MEMORY_HAS_MDBX

namespace mdbxc {
class Transaction;
}

namespace agent_memory {

class MdbxKnowledgeUnitStore;
class MdbxProjectionStore;
class MdbxResourceManifestStorage;

namespace mdbx_detail {

struct OwnedPersistentLexicalView final {
    FlatLexicalIndex index;
    LexicalReadFrontier frontier;
};

struct PersistentLexicalReadAccess final {
    // The operation owns an active read transaction on the calling thread.
    // The returned view owns its data and does not pin the transaction.
    [[nodiscard]] static OwnedPersistentLexicalView capture(
        const MdbxPersistentLexicalIndex& source,
        const mdbxc::Transaction& transaction);
};

void require_persistent_read_transaction(
    const MdbxStorageContext& context,
    const mdbxc::Transaction& transaction);

[[nodiscard]] inline bool same_projection_version(
    const ProjectionVersionRef& left,
    const ProjectionVersionRef& right
) noexcept {
    return left.unit_revision_at_build == right.unit_revision_at_build &&
           left.projection_revision == right.projection_revision &&
           left.derivation_generation == right.derivation_generation &&
           left.derivation_fingerprint == right.derivation_fingerprint;
}

// Scores a bounded window without touching MDBX. The lexical frontier
// alone does not establish canonical or whole-query completeness.
[[nodiscard]] PersistentLexicalCandidateResponse score_persistent_lexical_window(
    const OwnedPersistentLexicalView& view,
    const RetrievalQuery& query,
    ITokenizer& tokenizer,
    const PersistentLexicalCandidateOptions& options);

// Revalidates one full persistent observation in the supplied operation
// snapshot. Stores must name the same canonical namespace and environment.
// Neither admission nor the owning result proves coverage, authority or CAS
// bytes. The coordinator retains the original full version observation.
[[nodiscard]] RevisionBoundRetrievalResult admit_persistent_lexical_candidate_in_transaction(
    const PersistentLexicalCandidate& candidate,
    const ScopeId& scope,
    const MdbxStorageContext& context,
    const MdbxKnowledgeUnitStore& units,
    const MdbxProjectionStore& projections,
    const MdbxResourceManifestStorage& manifests,
    const mdbxc::Transaction& transaction,
    const ProjectionAwareLexicalRetrieverOptions& options);

} // namespace mdbx_detail
} // namespace agent_memory

#endif

#endif
