#include "ExactCosineScoringInternal.hpp"

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
#error Explicit cosine requires strict floating-point arithmetic.
#endif

namespace agent_memory::index_detail {

    namespace {

        void require_fp_environment() {
            static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559
                && std::numeric_limits<float>::digits == 24);
            static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559
                && std::numeric_limits<double>::digits == 53);
            volatile float subnormal = std::numeric_limits<float>::denorm_min();
            if(std::fegetround() != FE_TONEAREST || static_cast<double>(subnormal) == 0.0) {
                throw std::runtime_error("explicit cosine requires nearest rounding and FP32 subnormal inputs");
            }
        }

        double scaled_norm(const Embedding& embedding) {
            double scale = 0.0;
            for(const auto value : embedding.values) {
                const auto wide = static_cast<double>(value);
                if(!std::isfinite(wide)) {
                    throw std::invalid_argument("explicit cosine requires finite coordinates");
                }
                scale = std::max(scale, std::abs(wide));
            }
            if(scale == 0.0) {
                return 0.0;
            }
            double squares = 0.0;
            for(const auto value : embedding.values) {
                const auto ratio = static_cast<double>(value) / scale;
                squares += ratio * ratio;
            }
            return scale * std::sqrt(squares);
        }

        double compensated_dot(const Embedding& lhs, const Embedding& rhs) noexcept {
            double sum = 0.0;
            double correction = 0.0;
            for(std::size_t i = 0; i < lhs.values.size(); ++i) {
                const auto product = static_cast<double>(lhs.values[i])
                    * static_cast<double>(rhs.values[i]);
                const auto next = sum + product;
                correction += std::abs(sum) >= std::abs(product)
                    ? (sum - next) + product : (product - next) + sum;
                sum = next;
            }
            return sum + correction;
        }

    } // namespace

    std::vector<CosineHit> rank_explicit_cosine(
        const Embedding& query,
        const std::vector<CosineCandidate>& candidates,
        std::size_t limit
    ) {
        const auto dimension = query.values.size();
        if(dimension == 0 || dimension > kCosineMaxDimensions || candidates.empty()
           || candidates.size() > kCosineMaxCandidates || limit == 0) {
            throw std::invalid_argument("explicit cosine dimension, candidate count or limit is out of bounds");
        }
        require_fp_environment();
        const auto query_norm = scaled_norm(query);
        std::vector<CosineHit> hits;
        hits.reserve(candidates.size());
        std::set<std::uint64_t> ids;
        for(const auto& candidate : candidates) {
            const auto& row = candidate.embedding.get();
            if(row.values.size() != dimension || !ids.insert(candidate.id).second) {
                throw std::invalid_argument("explicit cosine requires matched dimensions and unique IDs");
            }
            // Validate even when the query is zero. FP32 ratios and the product
            // of two norms stay representable in binary64 under the bounds.
            const auto row_norm = scaled_norm(row);
            const auto score = row_norm == 0.0 || query_norm == 0.0 ? 0.0
                : compensated_dot(query, row) / (query_norm * row_norm);
            if(!std::isfinite(score)) {
                throw std::overflow_error("explicit cosine produced a nonfinite score");
            }
            hits.push_back({candidate.id, score});
        }
        const auto count = std::min(hits.size(), limit);
        std::partial_sort(hits.begin(), hits.begin() + static_cast<std::ptrdiff_t>(count), hits.end(),
            [](const CosineHit& lhs, const CosineHit& rhs) {
                return lhs.score == rhs.score ? lhs.id < rhs.id : lhs.score > rhs.score;
            });
        hits.resize(count);
        return hits;
    }

} // namespace agent_memory::index_detail
