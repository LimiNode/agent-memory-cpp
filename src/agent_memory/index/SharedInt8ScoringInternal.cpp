#include "SharedInt8ScoringInternal.hpp"

#include <algorithm>
#include <cmath>
#include <queue>
#include <set>

namespace agent_memory::index_detail {
namespace {

bool better(const SharedInt8Score& a, const SharedInt8Score& b) {
    return a.score != b.score ? a.score > b.score : a.unit < b.unit;
}

int signed_coordinate(std::uint8_t value) {
    return value < 128 ? value : static_cast<int>(value) - 256;
}

} // namespace

std::optional<std::vector<SharedInt8Score>> rank_shared_int8(
    const Embedding& query, const std::vector<SharedInt8Row>& rows,
    std::size_t top_k, std::size_t max_code_bytes
) {
    constexpr std::size_t max_dimensions = 4096;
    constexpr std::size_t max_rows = 8192;
    const auto dim = query.values.size();
    if(dim == 0 || dim > max_dimensions || top_k == 0 || top_k > 1024 ||
       rows.size() > max_rows || rows.size() > max_code_bytes / dim) return std::nullopt;
    std::set<KnowledgeUnitId> seen;
    for(const auto& row : rows) {
        if(row.unit.empty() || !row.code.data || row.code.size != dim ||
           !seen.emplace(row.unit).second) return std::nullopt;
    }

    // FP32 coordinates cannot overflow or underflow a binary64 sum of
    // squares at the admitted dimension. Keep the legacy float scorer separate.
    double query_sq = 0;
    for(const auto value : query.values) {
        if(!std::isfinite(value)) return std::nullopt;
        query_sq += static_cast<double>(value) * value;
    }
    if(query_sq == 0) return std::nullopt;
    const auto inverse_query = 1.0 / std::sqrt(query_sq);
    std::priority_queue<SharedInt8Score, std::vector<SharedInt8Score>, decltype(&better)>
        winners(&better);
    for(const auto& row : rows) {
        double dot = 0.0;
        std::uint64_t code_sq = 0;
        for(std::size_t i = 0; i < dim; ++i) {
            const auto code = signed_coordinate(row.code.data[i]);
            code_sq += static_cast<unsigned>(code * code);
            dot += static_cast<double>(query.values[i]) * code;
        }
        if(code_sq == 0) return std::nullopt; // No direction to compare.
        const auto score = std::clamp(dot * inverse_query / std::sqrt(static_cast<double>(code_sq)),
                                      -1.0, 1.0);
        const SharedInt8Score hit{row.unit, score == 0 ? 0.0 : score};
        if(winners.size() < top_k) winners.push(hit);
        else if(better(hit, winners.top())) {
            winners.pop();
            winners.push(hit);
        }
    }
    std::vector<SharedInt8Score> sorted(winners.size());
    for(auto at = sorted.rbegin(); at != sorted.rend(); ++at) {
        *at = winners.top();
        winners.pop();
    }
    return sorted;
}

} // namespace agent_memory::index_detail
