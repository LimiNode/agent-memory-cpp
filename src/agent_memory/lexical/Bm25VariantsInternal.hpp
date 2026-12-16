#pragma once
#ifndef AGENT_MEMORY_HEADER_LEXICAL_BM25_VARIANTS_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_LEXICAL_BM25_VARIANTS_INTERNAL_HPP_INCLUDED

#include "Lexical.hpp"

#include <cmath>
#include <limits>
#include <stdexcept>

namespace agent_memory::lexical_detail {

// The caller owns the admitted population and the matched posting.
// Unlike Classic, variants round only the completed contribution to FP32.
inline double matched_idf(std::uint64_t n, std::uint64_t df) {
    if(!df || df > n) throw std::invalid_argument("invalid matched document frequency");
    return std::log1p((static_cast<double>(n - df) + 0.5) / (static_cast<double>(df) + 0.5));
}

inline double normalized_tf(std::uint64_t tf, std::uint64_t length,
                            std::uint64_t total, std::uint64_t n, double b) {
    if(!n || tf > length || length > total) throw std::invalid_argument("invalid field length");
    if(!tf) return 0;
    const auto average = static_cast<double>(total) / static_cast<double>(n);
    return static_cast<double>(tf) / (1.0 - b + b * static_cast<double>(length) / average);
}

// Shift normalized TF before saturation for L, the result after it
// for Plus. Never call this for a missing term or an empty field union.
inline float matched_contribution(double frequency, double idf, double k1,
                                  double before, double after) {
    if(!(frequency > 0)) throw std::invalid_argument("missing matched frequency");
    frequency += before;
    const double factor = (k1 + 1.0) * frequency / (k1 + frequency);
    const double value = idf * (factor + after);
    if(!std::isfinite(value) || value > std::numeric_limits<float>::max())
        throw std::invalid_argument("invalid selected contribution");
    return static_cast<float>(value);
}

} // namespace agent_memory::lexical_detail

#endif
