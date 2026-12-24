#include "Thq4IntervalAdcInternal.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace agent_memory::detail {
namespace {

bool valid_tail(ByteView code, std::size_t dim) {
    const auto used = 2 * (dim % 4);
    return used == 0 || (code.data[code.size - 1] >> used) == 0;
}

bool valid_shape(const std::vector<float>& values, std::size_t dim) {
    return values.size() == dim &&
           std::all_of(values.begin(), values.end(), [](float x) { return std::isfinite(x); });
}

} // namespace

Thq4IntervalAdc::Thq4IntervalAdc(std::vector<Thresholds> thresholds)
    : m_thresholds(std::move(thresholds)) {
    if(dimensions() == 0 || dimensions() > max_dimensions ||
       !std::all_of(m_thresholds.begin(), m_thresholds.end(), [](const auto& t) {
           return std::isfinite(t[0]) && std::isfinite(t[1]) && std::isfinite(t[2]) &&
                  t[0] <= t[1] && t[1] <= t[2];
       })) {
        throw std::invalid_argument("invalid THQ4 threshold table");
    }
}

std::size_t Thq4IntervalAdc::ordinal_bytes(std::size_t dim) noexcept {
    return dim / 4 + (dim % 4 != 0);
}

ByteBuffer Thq4IntervalAdc::encode(const std::vector<float>& values) const {
    if(!valid_shape(values, dimensions())) throw std::invalid_argument("invalid THQ4 input");
    ByteBuffer result(ordinal_bytes(dimensions()));
    for(std::size_t i = 0; i < dimensions(); ++i) {
        unsigned value = 0;
        for(const auto threshold : m_thresholds[i]) value += values[i] > threshold;
        result[i / 4] |= static_cast<std::uint8_t>(value << (2 * (i % 4)));
    }
    return result;
}

std::vector<Thq4IntervalAdc::Costs> Thq4IntervalAdc::prepare(const std::vector<float>& query) const {
    if(!valid_shape(query, dimensions())) throw std::invalid_argument("invalid THQ4 query");
    std::vector<Costs> result(dimensions());
    for(std::size_t i = 0; i < dimensions(); ++i) {
        const auto x = static_cast<double>(query[i]);
        const auto d = thq4_interval_distances(x, m_thresholds[i].data());
        for(std::size_t j = 0; j < d.size(); ++j) result[i][j] = d[j] * d[j];
    }
    return result;
}

std::optional<std::size_t> Thq4IntervalAdc::ordinal_l1(
    ByteView lhs, ByteView rhs, std::size_t dim) {
    if(dim == 0 || dim > max_dimensions || !lhs.data || !rhs.data ||
       lhs.size != ordinal_bytes(dim) || rhs.size != lhs.size ||
       !valid_tail(lhs, dim) || !valid_tail(rhs, dim)) return std::nullopt;
    std::size_t sum = 0;
    for(std::size_t i = 0; i < dim; ++i) {
        const auto a = thq4_packed_level(lhs.data, i), b = thq4_packed_level(rhs.data, i);
        sum += a < b ? b - a : a - b;
    }
    return sum;
}

std::optional<std::vector<double>> Thq4IntervalAdc::score(
    const std::vector<Costs>& prepared, ByteView bytes, std::size_t rows,
    std::size_t max_code_bytes) {
    const auto dim = prepared.size();
    const auto stride = ordinal_bytes(dim);
    if(dim == 0 || dim > max_dimensions || rows > max_code_bytes / stride ||
       rows * stride != bytes.size || (bytes.size != 0 && !bytes.data)) return std::nullopt;
    for(const auto& costs : prepared) {
        for(const auto c : costs) if(!std::isfinite(c) || c < 0.0) return std::nullopt;
    }
    std::vector<double> result;
    result.reserve(rows);
    for(std::size_t row = 0; row < rows; ++row) {
        const ByteView code{bytes.data + row * stride, stride};
        if(!valid_tail(code, dim)) return std::nullopt;
        double sum = 0.0;
        for(std::size_t i = 0; i < dim; ++i) sum += prepared[i][thq4_packed_level(code.data, i)];
        if(!std::isfinite(sum)) return std::nullopt;
        result.push_back(sum);
    }
    return result;
}

} // namespace agent_memory::detail
