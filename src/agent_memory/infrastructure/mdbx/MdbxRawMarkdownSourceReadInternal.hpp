#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_RAW_MARKDOWN_SOURCE_READ_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_RAW_MARKDOWN_SOURCE_READ_INTERNAL_HPP_INCLUDED

#include "MdbxArtifactMetadataReadInternal.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include <agent_memory/retrieval/RevisionBoundRetrieval.hpp>

namespace agent_memory {
struct KnowledgeUnitEnvelope;
}

namespace agent_memory::mdbx_detail {

// Form the private source observation only after the caller has verified the
// current Original and its exact resource revision in the operation snapshot.
[[nodiscard]] RevisionBoundRetrievalResult make_current_original_summary(
    const KnowledgeUnitEnvelope& unit, const SourceRefSummary& source, float score);

// Remaining operation capacity, not process RSS or observed physical I/O.
// Each object/range is charged independently; no digest reuse is implied.
struct RawMarkdownSourceBudget final {
    std::size_t metadata_bytes = 0;
    std::size_t cas_opens = 0;
    std::uint64_t verification_bytes = 0;
    std::uint64_t returned_bytes = 0;
};

enum class RawMarkdownSourceStatus {
    Ready,
    InvalidEvidence,
    Missing,
    Corrupt,
    Incompatible,
    BudgetExceeded,
    Unavailable
};

class RawMarkdownSourcePlan final {
public:
    RawMarkdownSourcePlan(RawMarkdownSourcePlan&&) noexcept = default;
    RawMarkdownSourcePlan& operator=(RawMarkdownSourcePlan&&) noexcept = default;

private:
    RawMarkdownSourcePlan() = default;
    friend struct RawMarkdownSourceReadAccess;
    struct Source final {
        ArtifactId artifact_id;
        std::uint64_t artifact_size;
        TextRange range;
        std::string expected_chunk;
    };
    std::vector<Source> sources;
    std::filesystem::path cas_root;
};

struct RawMarkdownSourcePreparation final {
    RawMarkdownSourceStatus status = RawMarkdownSourceStatus::Unavailable;
    std::optional<RawMarkdownSourcePlan> plan;
};

struct RawMarkdownSourceVerification final {
    RawMarkdownSourceStatus status = RawMarkdownSourceStatus::Unavailable;
    // Same order as the admitted units, and empty on any refusal.
    std::vector<std::string> bytes;
    // Operator-only accounting, including work before a later source fails.
    std::size_t opened_objects = 0;
    std::uint64_t object_bytes_read = 0;
};

struct RawMarkdownSourceReadAccess final {
    // Admitted observations must come from this same T0 and logical namespace.
    // This does not independently establish canonical admission or host rights.
    // Metadata is charged as it is read; the complete CAS/output reservation
    // is charged on success. A zero limit is a real zero.
    [[nodiscard]] static RawMarkdownSourcePreparation prepare(
        const ScopeId& scope,
        std::string_view physical_prefix,
        const std::vector<RevisionBoundRetrievalResult>& admitted,
        const MdbxResourceArtifactBindingStore& joins,
        const MdbxArtifactCatalog& catalog,
        const mdbxc::Transaction& transaction,
        RawMarkdownSourceBudget& budget);

    // Consume an owning plan outside the MDBX transaction. No reservation is
    // refunded on failure. Keep the bytes private until T1 and host release
    // checks; Ready here is only a source-verification result.
    [[nodiscard]] static RawMarkdownSourceVerification verify(
        const FileRawBlobStore& cas, RawMarkdownSourcePlan&& plan);
};

} // namespace agent_memory::mdbx_detail

#endif

#endif
