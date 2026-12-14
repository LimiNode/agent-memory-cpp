#pragma once
#ifndef AGENT_MEMORY_HEADER_INDEX_MODERN_R4_ROUTE_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INDEX_MODERN_R4_ROUTE_INTERNAL_HPP_INCLUDED

#include <agent_memory/domain/ByteView.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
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

struct R4StagedAddress final {
    std::uint32_t numeric_address;
    std::uint32_t first_representative;
    std::uint8_t representative_count;
    std::uint32_t posting_count;
};

template<class Address>
struct R4SeedInput final {
    std::uint32_t seed;
    std::string supplied_model_id;
    ByteBuffer k1_aosoa32;
    std::vector<float> k1_dimension_scales;
    // Each K16 record: dimension u8 values (biased by 127), then FP32 LE scale.
    ByteBuffer k16_records;
    std::vector<Address> addresses;
};

template<class Seed>
struct R4RouteInput final {
    std::string generation_id;
    std::uint32_t document_count;
    std::array<Seed, kModernR4SeedOrder.size()> seeds;
};

using R4ReferenceSeed = R4SeedInput<R4ReferenceAddress>;
using R4ReferenceInput = R4RouteInput<R4ReferenceSeed>;
using R4StagedSeed = R4SeedInput<R4StagedAddress>;
using R4StagedInput = R4RouteInput<R4StagedSeed>;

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

struct R4PostingRef final {
    std::uint32_t seed;
    std::uint32_t numeric_address;
};

struct R4PostingView final {
    const std::uint32_t* ordinals;
    std::size_t count;
};

// Borrowed list must stay valid through traversal (until the next call or
// return). Return a null view for a missing list; do not truncate to the limit.
using R4PostingReader = std::function<R4PostingView(R4PostingRef, std::size_t expected_count)>;
// Invoked once per first-seen ordinal, after charging the posting visit.
using R4OrdinalAdmission = std::function<bool(std::uint32_t)>;

// Owns route parameters, not memberships. The caller must bind the reader to
// this same generation and independently verify the complete partition when
// activating it. Query-time checks only cover lists this operation opens.
class ModernR4StagedRoute final {
public:
    explicit ModernR4StagedRoute(R4StagedInput&& input);
    [[nodiscard]] R4ReferenceResult generate(
        const std::vector<float>& query, const R4ReferenceLimits& limits, const R4PostingReader& read_posting,
        const R4OrdinalAdmission& admit = {}
    ) const;
private:
    R4StagedInput m_input;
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
    struct Posting final {
        std::uint32_t numeric_address;
        std::vector<std::uint32_t> documents;
    };
    using Postings = std::array<std::vector<Posting>, kModernR4SeedOrder.size()>;
    static R4StagedInput separate(R4ReferenceInput&& input, Postings& postings);

    Postings m_postings;
    ModernR4StagedRoute m_route;
};

} // namespace agent_memory::index_detail

#endif
