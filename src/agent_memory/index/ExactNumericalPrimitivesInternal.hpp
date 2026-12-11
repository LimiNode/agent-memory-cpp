#pragma once
#ifndef AGENT_MEMORY_HEADER_INDEX_EXACT_NUMERICAL_PRIMITIVES_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INDEX_EXACT_NUMERICAL_PRIMITIVES_INTERNAL_HPP_INCLUDED

/// \file ExactNumericalPrimitivesInternal.hpp
/// \brief Private binary64 primitives shared by the exact vector scorers.

#include <agent_memory/embedding/embedding_types.hpp>

#include <cmath>
#include <cstddef>

namespace agent_memory::index_detail {

    // Both callers validate shape and finite inputs before scoring. Internal
    // linkage preserves each translation unit's FP compilation policy.
    [[nodiscard]] static inline double stable_l2_norm(const Embedding& embedding) noexcept {
        double scale = 0.0;
        double scaled_sum = 1.0;
        for(const auto value : embedding.values) {
            const auto magnitude = std::abs(static_cast<double>(value));
            if(magnitude == 0.0) {
                continue;
            }
            if(scale < magnitude) {
                const auto ratio = scale == 0.0 ? 0.0 : scale / magnitude;
                scaled_sum = 1.0 + scaled_sum * ratio * ratio;
                scale = magnitude;
            } else {
                const auto ratio = magnitude / scale;
                scaled_sum += ratio * ratio;
            }
        }
        if(scale == 0.0) {
            return 0.0;
        }
        return scale * std::sqrt(scaled_sum);
    }

    [[nodiscard]] static inline double compensated_dot_product(
        const Embedding& lhs,
        const Embedding& rhs
    ) noexcept {
        double result = 0.0;
        double compensation = 0.0;
        for(std::size_t index = 0; index < lhs.values.size(); ++index) {
            const auto product = static_cast<double>(lhs.values[index])
                * static_cast<double>(rhs.values[index]);
            const auto next = result + product;
            if(std::abs(result) >= std::abs(product)) {
                compensation += (result - next) + product;
            } else {
                compensation += (product - next) + result;
            }
            result = next;
        }
        return result + compensation;
    }

} // namespace agent_memory::index_detail

#endif
