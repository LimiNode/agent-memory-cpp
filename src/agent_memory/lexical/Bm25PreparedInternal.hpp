#pragma once
#ifndef AGENT_MEMORY_HEADER_LEXICAL_BM25_PREPARED_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_LEXICAL_BM25_PREPARED_INTERNAL_HPP_INCLUDED

#include "Lexical.hpp"

#include <cmath>
#include <stdexcept>

namespace agent_memory::lexical_detail {

// Only for validated, non-empty collections. Preserve the FP32 operation
// order of bm25_term_score, including the division before multiplication.
inline float bm25_idf(std::uint64_t document_count, std::uint64_t document_frequency) {
    const auto count = static_cast<float>(document_count);
    const auto frequency = static_cast<float>(document_frequency);
    return std::log(1.0F + ((count - frequency + 0.5F) / (frequency + 0.5F)));
}

inline float bm25_coefficient(std::uint64_t document_count, std::uint64_t total_token_count,
                              std::uint64_t document_length, const Bm25Options& options) {
    const auto average = static_cast<float>(total_token_count) / static_cast<float>(document_count);
    const auto ratio = static_cast<float>(document_length) / average;
    return options.k1 * (1.0F - options.b + options.b * ratio);
}

inline float bm25_contribution(std::uint64_t term_frequency, float coefficient, float idf,
                               const Bm25Options& options) {
    const auto tf = static_cast<float>(term_frequency);
    const auto numerator = tf * (options.k1 + 1.0F);
    const auto denominator = tf + coefficient;
    if(!std::isfinite(numerator) || !std::isfinite(denominator)) {
        throw std::overflow_error("BM25 term arithmetic overflow");
    }
    const auto score = idf * (numerator / denominator);
    if(!std::isfinite(score)) {
        throw std::overflow_error("BM25 term score overflow");
    }
    return score;
}

} // namespace agent_memory::lexical_detail

#endif
