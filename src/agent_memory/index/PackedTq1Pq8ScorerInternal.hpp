#pragma once
#ifndef AGENT_MEMORY_HEADER_INDEX_PACKED_TQ1_PQ8_SCORER_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INDEX_PACKED_TQ1_PQ8_SCORER_INTERNAL_HPP_INCLUDED

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace agent_memory::detail {

    using PackedTq1Pq8Identity = std::array<std::uint8_t, 32>;

    class PackedTq1Pq8Model;

    /// Internal native-direct-v1 prepared cosine query; not a public codec API.
    /// Owns 311,296 bytes of double LUTs. No model or query lifetime dependency.
    class PackedTq1Pq8Query final {
    public:
        /// Scores row-aligned THQ96 and final64 batches without document decoding.
        /// Final64 is signs[48], FP32LE scale, PQ8[8], FP32LE final norm.
        /// The identity binds the batch's admitted model and numerical profile.
        /// This check does not authenticate bytes or establish storage freshness.
        /// All row validation precedes output writes; no allocation on success.
        /// Caller owns row_count writable doubles, not overlapping either input.
        /// Throws invalid_argument on identity, shape, budget or numeric errors.
        void score_batch(
            const PackedTq1Pq8Identity& identity,
            std::string_view thq_rows,
            std::string_view final_rows,
            double* scores,
            std::size_t row_count,
            std::size_t max_rows
        ) const;

    private:
        friend class PackedTq1Pq8Model;
        PackedTq1Pq8Query(const PackedTq1Pq8Model& model, const std::vector<float>& query);

        const PackedTq1Pq8Identity m_identity;
        double m_query_norm = 0.0;
        std::vector<double> m_luts;
    };

    /// Fixed 384D TQ1+PQ8 final-only model extracted from the qualified native gate.
    /// Stores THQ centroids[384][4] and PQ centroids[8][256][48], 399,360 bytes.
    /// The fixed transform, reduction order and FP32LE model bytes form identity().
    /// Model admission validates shape/finiteness; code provenance remains external.
    class PackedTq1Pq8Model final {
    public:
        PackedTq1Pq8Model(std::vector<float> thq_centroids, std::vector<float> pq_centroids);

        [[nodiscard]] const PackedTq1Pq8Identity& identity() const noexcept;
        /// Experimental build only: derive the residual from the exact THQ
        /// row emitted by the same producer. Not historical bit parity.
        [[nodiscard]] std::array<std::uint8_t, 64> encode_side(
            const std::vector<float>& values, const std::vector<std::uint8_t>& base) const;
        /// Requires exactly 384 finite coordinates and a nonzero query norm.
        /// A moved-from model/query rejects operations that require its tables.
        [[nodiscard]] PackedTq1Pq8Query prepare(const std::vector<float>& query) const;

    private:
        friend class PackedTq1Pq8Query;
        std::vector<float> m_thq_centroids;
        std::vector<float> m_pq_centroids;
        const PackedTq1Pq8Identity m_identity;
    };

} // namespace agent_memory::detail

#endif
