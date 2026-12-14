#pragma once
#ifndef AGENT_MEMORY_HEADER_INDEX_MODERN_R4_ROUTE_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INDEX_MODERN_R4_ROUTE_INTERNAL_HPP_INCLUDED

#include <agent_memory/domain/ByteView.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace agent_memory::index_detail {

inline constexpr std::array<std::uint32_t, 3> kModernR4SeedOrder{2026082701U, 2026082702U, 2026082703U};
inline constexpr std::size_t kMaxR4ReferenceDocuments = 8192;
inline constexpr std::size_t kMaxR4ReferenceAddresses = 1024;
inline constexpr std::size_t kMaxR4RepresentativesPerAddress = 16;
inline constexpr std::size_t kR4CoarseLanes = 32;

struct R4ReferenceAddress final {
    std::uint32_t numeric_address;
    std::uint32_t first_representative;
    std::uint8_t representative_count;
    // Historical posting order, not score order of individual documents.
    std::vector<std::uint32_t> documents;
};

struct R4ReferenceSeed final {
    std::uint32_t seed;
    std::string supplied_model_id;
    ByteBuffer k1_aosoa32;
    std::vector<float> k1_dimension_scales;
    // Each K16 record: dimension u8 values (biased by 127), then FP32 LE scale.
    ByteBuffer k16_records;
    std::vector<R4ReferenceAddress> addresses;
};

struct R4ReferenceInput final {
    std::string generation_id;
    std::uint32_t document_count;
    std::array<R4ReferenceSeed, kModernR4SeedOrder.size()> seeds;
};

struct R4ReferenceLimits final {
    std::size_t refine_addresses_per_seed;
    std::size_t target_candidates;
    std::size_t max_overshoot;
    std::size_t max_coarse_addresses;
    std::size_t max_representatives;
    std::size_t max_posting_entries;
    std::size_t max_candidates;
};

enum class R4ReferenceStatus { TargetReached, StreamsExhausted, BudgetExceeded };

struct R4ReferenceWork final {
    std::size_t coarse_addresses = 0;
    std::size_t refined_addresses = 0;
    std::size_t representatives = 0;
    std::size_t opened_postings = 0;
    std::size_t posting_entries = 0;
};

struct R4ReferenceResult final {
    R4ReferenceStatus status = R4ReferenceStatus::BudgetExceeded;
    std::array<R4ReferenceWork, kModernR4SeedOrder.size()> work{};
    std::size_t unique_accepted = 0;
    std::size_t overshoot = 0;
    // Shared document ordinals in whole-posting encounter order. Not ranked
    // product hits, and always empty on budget refusal.
    std::vector<std::uint32_t> candidates;
};

// Bounded internal reproduction of the 880398e5 K1/K16-max route and fusion
// subset. Supplied seed sidecars are owned; this is not the learned R0 stage,
// canonical admission, final scoring or a persistent generation format.
class ModernR4ReferenceRoute final {
public:
    explicit ModernR4ReferenceRoute(R4ReferenceInput&& input);
    [[nodiscard]] R4ReferenceResult generate(
        const std::vector<float>& query, const R4ReferenceLimits& limits
    ) const;
private:
    R4ReferenceInput m_input;
};

} // namespace agent_memory::index_detail

#endif
