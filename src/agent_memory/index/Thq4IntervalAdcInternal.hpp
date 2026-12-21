#pragma once
#ifndef AGENT_MEMORY_HEADER_INDEX_THQ4_INTERVAL_ADC_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INDEX_THQ4_INTERVAL_ADC_INTERNAL_HPP_INCLUDED

#include <agent_memory/domain/ByteView.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <vector>

namespace agent_memory::detail {

[[nodiscard]] inline unsigned thq4_packed_level(const std::uint8_t* packed,
                                               std::size_t coordinate) noexcept {
    return (packed[coordinate / 4] >> (2 * (coordinate % 4))) & 3U;
}

template<typename Number>
[[nodiscard]] std::array<Number, 4> thq4_interval_distances(Number x, const float* t) {
    // Distance to the closure of each ordinal interval, in ascending order.
    return {std::max(x - t[0], Number{0}),
            std::max({static_cast<Number>(t[0]) - x, x - t[1], Number{0}}),
            std::max({static_cast<Number>(t[1]) - x, x - t[2], Number{0}}),
            std::max(t[2] - x, Number{0})};
}

// Research profile: strict x > threshold, increasing threshold order and
// little bit order within a byte. One model instance supplies all query tables.
class Thq4IntervalAdc final {
public:
    using Thresholds = std::array<float, 3>;
    using Costs = std::array<double, 4>;
    using Digest = std::array<std::uint8_t, 32>;
    static constexpr std::size_t max_dimensions = 4096;

    class Prepared final {
    public:
        Prepared(const Prepared&) = default;
        Prepared(Prepared&&) = default;
        Prepared& operator=(const Prepared& other);
        Prepared& operator=(Prepared&&) = default;
    private:
        friend class Thq4IntervalAdc;
        Prepared(Digest profile, std::vector<Costs> costs);
        Digest m_profile;
        std::vector<Costs> m_costs;
    };

    // Historical FastScan v3 routed numerical policy. This is not the scalar
    // binary64 coordinate-order scorer, even though it reads the same codes.
    static constexpr std::size_t routed_dimensions = 384;
    static constexpr std::size_t routed_row_bytes = routed_dimensions / 4;
    static constexpr std::size_t routed_lut_bytes = routed_row_bytes * 256 * sizeof(float);
    class RoutedPrepared final {
        friend class Thq4IntervalAdc;
        using ByteCosts = std::array<float, 256>;
        RoutedPrepared(Digest code_profile, std::vector<ByteCosts> tables);
        Digest m_code_profile;
        std::vector<ByteCosts> m_tables;
    };

    explicit Thq4IntervalAdc(std::vector<Thresholds> thresholds);

    [[nodiscard]] ByteBuffer encode(const std::vector<float>& values) const;
    [[nodiscard]] std::vector<Costs> prepare(const std::vector<float>& query) const;
    // The transform digest identifies the coordinate space in which the
    // supplied thresholds, query, and stored codes were produced.
    [[nodiscard]] Digest profile_id(const Digest& transform) const noexcept;
    [[nodiscard]] Prepared prepare_bound(const std::vector<float>& query, const Digest& transform) const;
    // Code provenance must come from the encoder or a verified generation
    // manifest: a naked ByteView cannot attest which model produced it.
    [[nodiscard]] static std::optional<std::vector<double>> score_bound(
        const Prepared& prepared, const Digest& code_profile, ByteView packed_rows,
        std::size_t rows, std::size_t max_code_bytes);
    [[nodiscard]] std::optional<RoutedPrepared> prepare_routed_byte_lut(
        const std::vector<float>& query, const Digest& transform, std::size_t max_lut_bytes) const;
    // Borrow independently verified doc-major rows in route order; do not
    // repack them. Preflight every row and charge duplicates as input work.
    [[nodiscard]] static std::optional<std::vector<float>> score_routed_byte_lut(
        const RoutedPrepared& prepared, const Digest& code_profile,
        const std::vector<ByteView>& codes, std::size_t max_code_bytes);
    [[nodiscard]] std::size_t dimensions() const noexcept { return m_thresholds.size(); }
    [[nodiscard]] static std::size_t ordinal_bytes(std::size_t dimensions) noexcept;
    [[nodiscard]] static std::optional<std::size_t> ordinal_l1(
        ByteView lhs, ByteView rhs, std::size_t dimensions);
    // Scalar oracle for untagged fixtures. Limit is on total code bytes, before
    // row access or result allocation. Failure never returns partial scores.
    [[nodiscard]] static std::optional<std::vector<double>> score(
        const std::vector<Costs>& prepared, ByteView packed_rows, std::size_t rows,
        std::size_t max_code_bytes);
private:
    std::vector<Thresholds> m_thresholds;
};

} // namespace agent_memory::detail

#endif
