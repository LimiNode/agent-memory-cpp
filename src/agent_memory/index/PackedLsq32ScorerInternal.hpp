#pragma once
#ifndef AGENT_MEMORY_HEADER_INDEX_PACKED_LSQ32_SCORER_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INDEX_PACKED_LSQ32_SCORER_INTERNAL_HPP_INCLUDED

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace agent_memory::detail {

    using PackedLsq32Identity = std::array<std::uint8_t, 32>;
    class PackedLsq32Model;

    /// Internal native additive-cosine query, not an installed codec/search API.
    /// Owns 262,144 logical bytes of binary64 LUTs independently of its inputs.
    class PackedLsq32Query final {
    public:
        /// Each 132-byte row is THQ[96], LSQ stage codes[32], FP32LE final norm.
        /// The attached norm and THQ base are required parts of this row contract.
        /// Returns binary64 reconstructed cosine in caller row order. No top-K or
        /// FP32 heap narrowing is performed. No allocation on successful scoring.
        /// Identity/shape/budget/all norms are checked before any output write.
        /// Caller owns valid input and row_count writable, non-overlapping doubles.
        /// Model digest is admission evidence, not row authentication/freshness.
        /// Throws invalid_argument on invalid identity, input, budget or moved-from state.
        void score_batch(
            const PackedLsq32Identity& identity,
            std::string_view rows,
            double* scores,
            std::size_t row_count,
            std::size_t max_rows
        ) const;

    private:
        friend class PackedLsq32Model;
        PackedLsq32Query(const PackedLsq32Model& model, const std::vector<float>& query);

        const PackedLsq32Identity m_identity;
        double m_query_norm = 0.0;
        std::vector<double> m_luts;
    };

    /// Fixed 384D/32-stage model from the qualified native full-corpus LSQ scorer.
    /// Owns IEEE FP32LE THQ[384][4] and stage[32][256][384] centroid bytes.
    /// SHA-256(profile || THQ bytes || stage bytes) freezes layout and numerics.
    /// Logical shared model size is 12,589,056 bytes; no Faiss runtime is needed.
    class PackedLsq32Model final {
    public:
        PackedLsq32Model(std::string thq_centroids, std::string stage_codebooks);
        [[nodiscard]] const PackedLsq32Identity& identity() const noexcept;
        /// Exactly 384 finite original-coordinate values and nonzero norm required.
        [[nodiscard]] PackedLsq32Query prepare(const std::vector<float>& query) const;

    private:
        friend class PackedLsq32Query;
        std::string m_thq_centroids;
        std::string m_stage_codebooks;
        const PackedLsq32Identity m_identity;
    };

} // namespace agent_memory::detail

#endif
