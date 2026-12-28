#pragma once
#ifndef AGENT_MEMORY_HEADER_INDEX_THQ4_ORDINAL_HAMMING_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INDEX_THQ4_ORDINAL_HAMMING_INTERNAL_HPP_INCLUDED

#include <agent_memory/domain/ByteView.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace agent_memory::detail {

enum class Thq4HammingBackend { Scalar, Avx2 };

// The caller must attest the same THQ4 model and coordinate transform on
// both sides. A ByteView can prove neither. Distances are thermometer bit
// differences, not packed-bit XOR or interval ADC costs.
//
// Exactly distances.size() contiguous rows; the budget covers their bytes.
// Returns the selected backend, or nullopt without modifying distances on
// invalid input or an unsupported forced backend. No result allocation.
[[nodiscard]] std::optional<Thq4HammingBackend> thq4_ordinal_hamming(
    ByteView query, ByteView packed_rows, std::size_t dimensions,
    std::size_t max_code_bytes, std::vector<std::uint16_t>& distances,
    std::optional<Thq4HammingBackend> force = std::nullopt) noexcept;

} // namespace agent_memory::detail

#endif
