#pragma once
#ifndef AGENT_MEMORY_HEADER_INDEX_NONLEARNED_R4_BUILDER_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INDEX_NONLEARNED_R4_BUILDER_INTERNAL_HPP_INCLUDED

#include "ModernR4RouteInternal.hpp"
#include <agent_memory/domain/KnowledgeUnit.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace agent_memory::index_detail {

inline constexpr std::size_t kNonlearnedR4Dimensions = 384;

struct NonlearnedR4Document final {
    KnowledgeUnitId unit;
    std::array<float, kNonlearnedR4Dimensions> coordinates;
    std::array<std::uint16_t, kModernR4SeedOrder.size()> addresses;
};

struct NonlearnedR4Build final {
    R4ReferenceInput route;
    // Both arrays use the input ordinal. Document codes are signed INT8,
    // one byte per dimension, with no row header and no per-stream copies.
    std::vector<KnowledgeUnitId> units_by_ordinal;
    ByteBuffer document_codes;
};

// Requires nonzero distinct IDs and finite unit vectors. Addresses come
// from the caller; no partition or learned model is trained. The result
// owns its bytes and unit IDs, not an FP32 population or admission proof.
[[nodiscard]] NonlearnedR4Build build_nonlearned_r4(
    std::string generation_id, const std::vector<NonlearnedR4Document>& documents);

} // namespace agent_memory::index_detail

#endif
