#include "Thq4IntervalAdcInternal.hpp"

#include <agent_memory/domain/Sha256.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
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

void hash_u32(Sha256Accumulator& hash, std::uint32_t value) noexcept {
    const std::uint8_t bytes[]{static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value >> 8),
                               static_cast<std::uint8_t>(value >> 16), static_cast<std::uint8_t>(value >> 24)};
    hash.update({reinterpret_cast<const char*>(bytes), sizeof(bytes)});
}

template<bool packed>
std::optional<std::vector<double>> scan(const std::vector<Thq4IntervalAdc::Costs>& prepared,
                                       ByteView bytes, std::size_t rows, std::size_t budget) {
    const auto dim = prepared.size();
    const auto stride = Thq4IntervalAdc::ordinal_bytes(dim);
    if(dim == 0 || dim > Thq4IntervalAdc::max_dimensions || rows > budget / stride ||
       rows * stride != bytes.size || (bytes.size != 0 && !bytes.data)) return std::nullopt;
    if constexpr(!packed) {
        for(const auto& costs : prepared) {
            for(const auto c : costs) if(!std::isfinite(c) || c < 0.0) return std::nullopt;
        }
    }
    std::vector<double> result;
    if(rows > result.max_size()) return std::nullopt;
    result.reserve(rows);
    for(std::size_t row = 0; row < rows; ++row) {
        const ByteView code{bytes.data + row * stride, stride};
        if(!valid_tail(code, dim)) return std::nullopt;
        double sum = 0.0;
        std::size_t i = 0;
        if constexpr(packed) {
            // Read each whole byte once and retain scalar coordinate order.
            const auto full = dim - dim % 4;
            for(; i < full; i += 4) {
                const auto ordinal = code.data[i / 4];
                sum += prepared[i][ordinal & 3U];
                sum += prepared[i + 1][(ordinal >> 2) & 3U];
                sum += prepared[i + 2][(ordinal >> 4) & 3U];
                sum += prepared[i + 3][ordinal >> 6];
            }
        }
        for(; i < dim; ++i) sum += prepared[i][thq4_packed_level(code.data, i)];
        if(!std::isfinite(sum)) return std::nullopt;
        result.push_back(sum);
    }
    return result;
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

Thq4IntervalAdc::Prepared::Prepared(Digest profile, std::vector<Costs> costs)
    : m_profile(profile), m_costs(std::move(costs)) {}

Thq4IntervalAdc::Prepared& Thq4IntervalAdc::Prepared::operator=(const Prepared& other) {
    if(this != &other) {
        // Finish the only throwing step before changing either half of the binding.
        auto costs = other.m_costs;
        m_costs.swap(costs);
        m_profile = other.m_profile;
    }
    return *this;
}

Thq4IntervalAdc::Digest Thq4IntervalAdc::profile_id(const Digest& transform) const noexcept {
    static_assert(sizeof(float) == sizeof(std::uint32_t) && std::numeric_limits<float>::is_iec559);
    Sha256Accumulator hash;
    hash.update("agent-memory.thq4.strict-ordinal.interval-squared.v1");
    hash.update({reinterpret_cast<const char*>(transform.data()), transform.size()});
    hash_u32(hash, static_cast<std::uint32_t>(dimensions()));
    for(const auto& coordinate : m_thresholds) {
        for(const auto threshold : coordinate) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &threshold, sizeof(bits));
            hash_u32(hash, bits);
        }
    }
    return hash.finish();
}

Thq4IntervalAdc::Prepared Thq4IntervalAdc::prepare_bound(
    const std::vector<float>& query, const Digest& transform) const {
    return Prepared{profile_id(transform), prepare(query)};
}

std::optional<std::vector<double>> Thq4IntervalAdc::score_bound(
    const Prepared& prepared, const Digest& code_profile, ByteView bytes,
    std::size_t rows, std::size_t budget) {
    if(prepared.m_profile != code_profile) return std::nullopt;
    return scan<true>(prepared.m_costs, bytes, rows, budget);
}

Thq4IntervalAdc::RoutedPrepared::RoutedPrepared(Digest code_profile, std::vector<ByteCosts> tables)
    : m_code_profile(code_profile), m_tables(std::move(tables)) {}

std::optional<Thq4IntervalAdc::RoutedPrepared> Thq4IntervalAdc::prepare_routed_byte_lut(
    const std::vector<float>& query, const Digest& transform, std::size_t max_lut_bytes) const {
    if(dimensions() != routed_dimensions || max_lut_bytes < routed_lut_bytes ||
       !valid_shape(query, routed_dimensions)) return std::nullopt;
    std::vector<RoutedPrepared::ByteCosts> tables(routed_row_bytes);
    for(std::size_t byte = 0; byte < routed_row_bytes; ++byte) {
        std::array<std::array<float, 4>, 4> costs{};
        for(std::size_t lane = 0; lane < 4; ++lane) {
            const auto coordinate = 4 * byte + lane;
            const auto distances = thq4_interval_distances(query[coordinate], m_thresholds[coordinate].data());
            for(std::size_t ordinal = 0; ordinal < 4; ++ordinal)
                costs[lane][ordinal] = distances[ordinal] * distances[ordinal];
        }
        for(std::size_t value = 0; value < 256; ++value) {
            float sum = 0.0F;
            for(std::size_t lane = 0; lane < 4; ++lane)
                sum += costs[lane][(value >> (2 * lane)) & 3U];
            if(!std::isfinite(sum)) return std::nullopt;
            tables[byte][value] = sum;
        }
    }
    return RoutedPrepared{profile_id(transform), std::move(tables)};
}

std::optional<std::vector<float>> Thq4IntervalAdc::score_routed_byte_lut(
    const RoutedPrepared& prepared, const Digest& code_profile,
    const std::vector<ByteView>& codes, std::size_t max_code_bytes) {
    if(prepared.m_code_profile != code_profile || prepared.m_tables.size() != routed_row_bytes ||
       codes.size() > max_code_bytes / routed_row_bytes ||
       !std::all_of(codes.begin(), codes.end(), [](ByteView code) {
           return code.data && code.size == routed_row_bytes;
       })) return std::nullopt;
    std::vector<float> result;
    result.reserve(codes.size());
    // FastScan v3 score_byte_unrolled4: four binary32 accumulators with the
    // historical pairwise final reduction. No dense packing or code copies.
    for(const auto code : codes) {
        float s0 = 0.0F, s1 = 0.0F, s2 = 0.0F, s3 = 0.0F;
        for(std::size_t byte = 0; byte < routed_row_bytes; byte += 4) {
            s0 += prepared.m_tables[byte][code.data[byte]];
            s1 += prepared.m_tables[byte + 1][code.data[byte + 1]];
            s2 += prepared.m_tables[byte + 2][code.data[byte + 2]];
            s3 += prepared.m_tables[byte + 3][code.data[byte + 3]];
        }
        const float sum = (s0 + s1) + (s2 + s3);
        if(!std::isfinite(sum)) return std::nullopt;
        result.push_back(sum);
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
    return scan<false>(prepared, bytes, rows, max_code_bytes);
}

} // namespace agent_memory::detail
