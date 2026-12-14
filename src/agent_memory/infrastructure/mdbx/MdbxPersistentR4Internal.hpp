#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_PERSISTENT_R4_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_PERSISTENT_R4_INTERNAL_HPP_INCLUDED

#include "MdbxCompactInt8Internal.hpp"
#include <agent_memory/index/NonlearnedR4BuilderInternal.hpp>
#include <agent_memory/index/SharedInt8ScoringInternal.hpp>

#include <set>

namespace agent_memory::mdbx_detail {

class CompactGenerationMismatch final : public std::runtime_error {
public:
    CompactGenerationMismatch() : std::runtime_error("active compact generation was not approved") {}
};

struct CompactGenerationIdentity final {
    std::uint64_t id = 0;
    CompactDigest seal{};
};

struct PersistentR4Result final {
    index_detail::R4ReferenceStatus route_status;
    std::array<index_detail::R4ReferenceWork, index_detail::kModernR4SeedOrder.size()> route_work;
    std::vector<index_detail::SharedInt8Score> provisional_hits;
    bool exhaustive_eligible_coverage = false;
};

// First bounded review profile: <=32 occupied addresses per seed, one route
// parameter block per seed and one membership block per address.
[[nodiscard]] CompactDigest compact_r4_routing_identity(const index_detail::R4ReferenceInput& route);

void publish_compact_r4(const MdbxCompactGeneration& store, const mdbxc::Transaction& write,
                        std::uint64_t id, std::optional<std::uint64_t> expected_active,
                        const CompactInt8Descriptor& descriptor, const index_detail::NonlearnedR4Build& built,
                        const std::vector<CompactCanonicalBinding>& bindings,
                        std::size_t& bytes_remaining);

// Internal candidate generation, not a result-release boundary. The caller
// proves authority, binds expected/eligible sets to the same T0, and verifies
// sources and T1 before releasing any bytes. When an exact generation is
// requested, admission precedes accumulation and all retained rows must fit.
[[nodiscard]] PersistentR4Result query_compact_r4(
    const MdbxCompactGeneration& store, const mdbxc::Transaction& read, const CompactInt8Descriptor& descriptor,
    const CompactCanonicalPopulation& expected, const std::set<KnowledgeUnitId>& eligible,
    const Embedding& query, const index_detail::R4ReferenceLimits& limits, std::size_t limit,
    std::size_t& bytes_remaining, std::size_t max_score_code_bytes,
    std::optional<CompactGenerationIdentity> required_generation = std::nullopt);

} // namespace agent_memory::mdbx_detail

#endif
