#pragma once
#ifndef AGENT_MEMORY_HEADER_INDEX_SHARED_INT8_SCORING_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INDEX_SHARED_INT8_SCORING_INTERNAL_HPP_INCLUDED

#include <agent_memory/domain/ByteView.hpp>
#include <agent_memory/domain/KnowledgeUnit.hpp>
#include <agent_memory/embedding/embedding_types.hpp>

#include <optional>
#include <vector>

namespace agent_memory::index_detail {

// One signed byte per dimension, produced with a positive scalar scale per
// row. The scale cancels in reconstructed cosine. Rows borrow bytes only
// for the call; generation binding and eligibility precede this function.
struct SharedInt8Row final {
    KnowledgeUnitId unit;
    ByteView code;
};

struct SharedInt8Score final {
    KnowledgeUnitId unit;
    double score;
};

// Research reference for both direct and prefiltered arms. This ranks only
// supplied rows, not a canonical population. Nullopt is refusal (no prefix).
[[nodiscard]] std::optional<std::vector<SharedInt8Score>> rank_shared_int8(
    const Embedding& query, const std::vector<SharedInt8Row>& rows,
    std::size_t top_k, std::size_t max_code_bytes);

} // namespace agent_memory::index_detail

#endif
