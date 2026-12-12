#pragma once
#ifndef AGENT_MEMORY_HEADER_INDEX_EXACT_COSINE_SCORING_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INDEX_EXACT_COSINE_SCORING_INTERNAL_HPP_INCLUDED

#include <agent_memory/embedding/embedding_types.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace agent_memory::index_detail {

    inline constexpr std::size_t kCosineMaxDimensions = 4096;
    inline constexpr std::size_t kCosineMaxCandidates = 1024;

    struct CosineCandidate final {
        std::uint64_t id;
        std::reference_wrapper<const Embedding> embedding;
    };

    struct CosineHit final {
        std::uint64_t id;
        double score;
    };

    // Scores a caller-supplied, bounded set. Operands are borrowed for this
    // call; returned hits own no vector data. This makes no coverage claim.
    // Requests must have a positive limit, finite nonempty matched vectors,
    // and unique IDs. Both precision and tie ordering concern computed scores.
    // Rejects unsupported FP environments rather than silently flushing FP32.
    [[nodiscard]] std::vector<CosineHit> rank_explicit_cosine(
        const Embedding& query,
        const std::vector<CosineCandidate>& candidates,
        std::size_t limit
    );

    // Same bounded candidate and ordering contract, but raw compensated dot
    // (no normalization) with binary64 results. Does not select a legacy
    // VectorSimilarityComputer backend or reinterpret a durable descriptor.
    [[nodiscard]] std::vector<CosineHit> rank_stable_dot(
        const Embedding& query,
        const std::vector<CosineCandidate>& candidates,
        std::size_t limit
    );

} // namespace agent_memory::index_detail

#endif
