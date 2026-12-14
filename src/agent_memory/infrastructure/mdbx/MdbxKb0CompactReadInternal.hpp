#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_KB0_COMPACT_READ_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_KB0_COMPACT_READ_INTERNAL_HPP_INCLUDED

#ifndef AGENT_MEMORY_INTERNAL_PRODUCT_COMPACT
#error "Product Compact reference requires the private MDBX research build"
#endif

#include "MdbxKb0RetrievalFacade.hpp"
#include "MdbxPersistentR4Internal.hpp"

namespace agent_memory::mdbx_detail {

struct MdbxKb0CompactSources final {
    const MdbxCompactGeneration& index;
    const MdbxKnowledgeUnitStore& units;
    const MdbxProjectionStore& projections;
    const MdbxResourceManifestStorage& manifests;
    const MdbxResourceArtifactBindingStore& joins;
    const MdbxArtifactCatalog& catalog;
    const PackedR4Models* models = nullptr;
};

// The trusted local host approves the actual DBI, exact selector ID and seal,
// descriptor with its model/recipe labels and routing digest, FP32 query, and
// immutable policy decision through T1. This is not an independent attestation
// of the embedding transform that produced the vectors. The host accepts influence
// of the full routing population on rank and bounded-work outcomes.
struct MdbxKb0TrustedLocalCompactGrant final {
    std::string authenticated_subject;
    std::string audience;
    std::string table_prefix;
    std::string index_name;
    CompactGenerationIdentity generation;
    CompactInt8Descriptor population{};
    std::vector<float> approved_embedding;
    std::size_t approved_limit = 0;
    std::chrono::steady_clock::time_point valid_until{};
    bool permits_ranking_population = false;
    bool permits_environment_influence = false;
    std::vector<MdbxKb0ProductTarget> targets;
    std::size_t approved_shortlist = 0;
};

struct MdbxKb0CompactLimits final {
    MdbxKb0ProductLimits common;
    index_detail::R4ReferenceLimits routing{1, 16, 0, 96, 1536, 1024, 16};
    std::size_t persisted_bytes = 1024U * 1024U;
    std::size_t score_code_bytes = 16U * compact_int8_dimensions;
    std::size_t model_bytes = 403968;
    std::size_t prepared_bytes = 409600;
};

// Explicit opt-in, private profile. Same source release and public hit shape
// as the current Product coordinator; never returns scores or route counters.
struct MdbxKb0CompactReadAccess final {
    [[nodiscard]] static MdbxKb0ProductResponse retrieve(
        const MdbxKb0RetrievalFacade& facade, const RetrievalQuery& query,
        const MdbxKb0CompactSources& sources, const MdbxKb0TrustedLocalCompactGrant* grant,
        const MdbxKb0CompactLimits& limits = {});
};

} // namespace agent_memory::mdbx_detail

#endif
