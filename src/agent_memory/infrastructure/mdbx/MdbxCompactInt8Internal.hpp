#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_COMPACT_INT8_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_COMPACT_INT8_INTERNAL_HPP_INCLUDED

#include "MdbxCompactGenerationInternal.hpp"
#include <agent_memory/domain/SearchProjection.hpp>

#include <map>

namespace agent_memory::mdbx_detail {

constexpr std::uint32_t compact_int8_dimensions = 384;
constexpr std::uint32_t compact_int8_rows_per_block = 64;
constexpr std::uint32_t compact_int8_max_rows = 8192;

// First experimental profile: Original/Chunk, three-stream non-learned
// K1/K16-max, reconstructed cosine, symmetric signed INT8 without side fields.
// A separately identified packed record shares route and canonical geometry.
struct CompactPackedProfile final {
    CompactDigest space;
    CompactDigest transform;
    CompactDigest producer;
    CompactDigest thq;
    CompactDigest final_model;
};

struct CompactInt8Descriptor final {
    ScopeId scope;
    std::string model;
    std::string recipe;
    CompactDigest routing_identity;
    std::uint32_t documents;
    std::optional<CompactPackedProfile> packed = std::nullopt;
};

struct CompactCanonicalBinding final {
    KnowledgeUnitId unit;
    ProjectionVersionRef projection;
    ResourceRevisionRef source;
};

using CompactCanonicalPopulation = std::map<KnowledgeUnitId, CompactCanonicalBinding>;

// Ordinal zero of the Route family holds these exact descriptor bytes.
[[nodiscard]] ByteBuffer encode_compact_int8_descriptor(const CompactInt8Descriptor& descriptor);
[[nodiscard]] CompactDigest compact_int8_profile(const CompactInt8Descriptor& descriptor);
[[nodiscard]] std::uint32_t compact_int8_block_count(const CompactInt8Descriptor& descriptor);

[[nodiscard]] ByteBuffer encode_compact_bindings(const CompactInt8Descriptor& descriptor, std::uint32_t block,
                                                const std::vector<CompactCanonicalBinding>& rows);

// Caller provides the independently selected *complete* canonical population
// from this T0, including ineligible rows. Validation here does not acquire
// canonical data, authorize a query, or verify CAS bytes.
[[nodiscard]] std::vector<CompactCanonicalBinding> read_compact_int8_population(
    const MdbxCompactGeneration::ActiveRead& opened, const mdbxc::Transaction& read,
    const CompactInt8Descriptor& descriptor, const CompactCanonicalPopulation& expected,
    std::size_t& bytes_remaining);

[[nodiscard]] ByteBuffer encode_compact_memberships(const std::vector<std::uint32_t>& ordinals,
                                                   std::uint32_t documents);
[[nodiscard]] std::vector<std::uint32_t> decode_compact_memberships(ByteView value, std::uint32_t documents);

// Keeps the returned view within a caller-owned verified code block.
[[nodiscard]] ByteView compact_int8_code_row(const CompactInt8Descriptor& descriptor,
                                            std::uint32_t block, ByteView codes, std::uint32_t ordinal);

} // namespace agent_memory::mdbx_detail

#endif
