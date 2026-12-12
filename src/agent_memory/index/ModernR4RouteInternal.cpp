#include "ModernR4RouteInternal.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
#error The Modern R4 reference needs unreassociated FP32 scoring.
#endif

namespace agent_memory::index_detail {
namespace {

constexpr std::size_t kLanes = 32;
constexpr std::size_t kMaxDimension = 384;
constexpr std::size_t kMaxReferenceAddresses = 1024;
constexpr std::size_t kMaxReferenceDocuments = 4096;
constexpr std::size_t kMaxRepresentativesPerAddress = 16;
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);

void require(bool valid, const char* message) {
    if(!valid) throw std::invalid_argument(message);
}

bool positive_finite(float value) { return value > 0.0F && std::isfinite(value); }

float fp32_le(const std::uint8_t* bytes) {
    std::uint32_t bits = 0;
    for(unsigned i = 0; i < sizeof(bits); ++i) bits |= std::uint32_t(bytes[i]) << (8U * i);
    float result{};
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

void validate(const R4ReferenceInput& input) {
    require(!input.generation_id.empty() && input.generation_id.size() <= 128 &&
            input.document_count > 0 && input.document_count <= kMaxReferenceDocuments,
            "invalid Modern R4 reference generation identity or document count");
    const auto dimensions = input.seeds[0].k1_dimension_scales.size();
    require(dimensions > 0 && dimensions <= kMaxDimension, "invalid Modern R4 dimension");
    const auto record_bytes = dimensions + sizeof(float);
    for(std::size_t s = 0; s < input.seeds.size(); ++s) {
        const auto& seed = input.seeds[s];
        const auto count = seed.addresses.size();
        require(seed.seed == kModernR4SeedOrder[s] && !seed.supplied_model_id.empty() &&
                seed.supplied_model_id.size() <= 128 && count > 0 && count <= kMaxReferenceAddresses,
                "invalid Modern R4 seed, model identity or address count");
        const auto padded = ((count + kLanes - 1) / kLanes) * kLanes;
        require(seed.k1_dimension_scales.size() == dimensions &&
                std::all_of(seed.k1_dimension_scales.begin(), seed.k1_dimension_scales.end(), positive_finite) &&
                seed.k1_aosoa32.size() == padded * dimensions && seed.k16_records.size() % record_bytes == 0,
                "malformed Modern R4 K1/K16 sidecar shape");
        std::vector<bool> membership(input.document_count);
        std::size_t representative_offset = 0;
        for(std::size_t i = 0; i < count; ++i) {
            const auto& address = seed.addresses[i];
            require(address.numeric_address <= std::numeric_limits<std::uint16_t>::max() &&
                    (i == 0 || seed.addresses[i - 1].numeric_address < address.numeric_address) &&
                    address.first_representative == representative_offset && address.representative_count > 0 &&
                    address.representative_count <= kMaxRepresentativesPerAddress &&
                    address.representative_count <= address.documents.size() &&
                    address.documents.size() <= input.document_count,
                    "malformed Modern R4 address, posting or representative extent");
            representative_offset += address.representative_count;
            for(const auto doc : address.documents) {
                require(doc < membership.size() && !membership[doc], "duplicate or invalid Modern R4 document");
                membership[doc] = true;
            }
        }
        require(std::all_of(membership.begin(), membership.end(), [](bool found) { return found; }) &&
                seed.k16_records.size() / record_bytes == representative_offset,
                "missing Modern R4 membership or representative extent");
        for(std::size_t offset = 0; offset < seed.k16_records.size(); offset += record_bytes) {
            const auto* row = seed.k16_records.data() + offset;
            require(std::none_of(row, row + dimensions, [](std::uint8_t v) { return v == 255; }) &&
                    positive_finite(fp32_le(row + dimensions)), "invalid Modern R4 representative record");
        }
    }
}

struct RankedAddress final {
    float score;
    std::size_t index;
};

bool better(const RankedAddress& lhs, const RankedAddress& rhs) {
    return lhs.score == rhs.score ? lhs.index < rhs.index : lhs.score > rhs.score;
}

std::vector<RankedAddress> select_coarse(
    const R4ReferenceSeed& seed, const std::vector<float>& query, std::size_t take
) {
    // Same per-lane operation order as the historical AoSoA32 AVX2 branch.
    // Padding lanes do not enter the address order.
    std::vector<RankedAddress> scores(seed.addresses.size());
    for(std::size_t i = 0; i < scores.size(); ++i) scores[i].index = i;
    for(std::size_t first = 0; first < scores.size(); first += kLanes) {
        const auto valid = std::min(kLanes, scores.size() - first);
        for(std::size_t d = 0; d < query.size(); ++d) {
            const auto base = first * query.size() + d * kLanes;
            const auto multiplier = seed.k1_dimension_scales[d] * query[d];
            for(std::size_t lane = 0; lane < valid; ++lane) {
                const int code = seed.k1_aosoa32[base + lane];
                scores[first + lane].score += static_cast<float>(code < 128 ? code : code - 256) * multiplier;
            }
        }
    }
    require(std::all_of(scores.begin(), scores.end(), [](const RankedAddress& a) { return std::isfinite(a.score); }),
            "nonfinite Modern R4 coarse score");
    std::partial_sort(scores.begin(), scores.begin() + static_cast<std::ptrdiff_t>(take), scores.end(), better);
    scores.resize(take);
    return scores;
}

float refine(
    const R4ReferenceSeed& seed, const R4ReferenceAddress& address, const std::vector<float>& query
) {
    const auto record_bytes = query.size() + sizeof(float);
    float maximum = -1.0e30F; // Historical K16-max initial value, not learned R0.
    for(std::size_t slot = 0; slot < address.representative_count; ++slot) {
        const auto row = seed.k16_records.data() + (address.first_representative + slot) * record_bytes;
        const auto scale = fp32_le(row + query.size());
        float score = 0.0F;
        for(std::size_t d = 0; d < query.size(); ++d)
            score += static_cast<float>(static_cast<int>(row[d]) - 127) * scale * query[d];
        require(std::isfinite(score), "nonfinite Modern R4 representative score");
        maximum = std::max(maximum, score);
    }
    return maximum;
}

} // namespace

ModernR4ReferenceRoute::ModernR4ReferenceRoute(R4ReferenceInput&& input) {
    validate(input);
    m_input = std::move(input);
}

R4ReferenceResult ModernR4ReferenceRoute::generate(
    const std::vector<float>& query, const R4ReferenceLimits& limits
) const {
    const auto dimension = m_input.seeds[0].k1_dimension_scales.size();
    require(query.size() == dimension &&
            std::all_of(query.begin(), query.end(), [](float v) { return std::isfinite(v); }),
            "invalid Modern R4 query dimension or nonfinite coordinate");
    require(limits.target_candidates > 0 && limits.refine_addresses_per_seed > 0,
            "Modern R4 requires positive target and refinement depth");
    R4ReferenceResult result;
    std::size_t remaining_coarse = limits.max_coarse_addresses;
    for(const auto& seed : m_input.seeds) {
        const auto count = seed.addresses.size();
        require(limits.refine_addresses_per_seed <= count, "Modern R4 refinement exceeds seed address count");
        if(count > remaining_coarse) return result;
        remaining_coarse -= count;
    }
    if(limits.target_candidates > limits.max_candidates) return result;

    std::array<std::vector<RankedAddress>, kModernR4SeedOrder.size()> streams;
    std::size_t remaining_representatives = limits.max_representatives;
    for(std::size_t s = 0; s < streams.size(); ++s) {
        const auto& seed = m_input.seeds[s];
        streams[s] = select_coarse(seed, query, limits.refine_addresses_per_seed);
        result.work[s].coarse_addresses = seed.addresses.size();
        for(const auto& picked : streams[s]) {
            const auto count = seed.addresses[picked.index].representative_count;
            if(count > remaining_representatives) return result;
            remaining_representatives -= count;
        }
    }
    for(std::size_t s = 0; s < streams.size(); ++s) {
        const auto& seed = m_input.seeds[s];
        for(auto& picked : streams[s]) {
            const auto& address = seed.addresses[picked.index];
            picked.score = refine(seed, address, query);
            ++result.work[s].refined_addresses;
            result.work[s].representatives += address.representative_count;
        }
        std::sort(streams[s].begin(), streams[s].end(), better);
    }

    const auto max_unique = limits.target_candidates +
        std::min(limits.max_overshoot, limits.max_candidates - limits.target_candidates);
    std::vector<std::uint32_t> candidates;
    candidates.reserve(std::min<std::size_t>(m_input.document_count, max_unique));
    std::vector<bool> seen(m_input.document_count);
    std::array<std::size_t, kModernR4SeedOrder.size()> next{};
    std::size_t remaining_postings = limits.max_posting_entries;
    while(candidates.size() < limits.target_candidates) {
        std::size_t winner = streams.size();
        for(std::size_t s = 0; s < streams.size(); ++s) {
            if(next[s] == streams[s].size()) continue;
            // Equal stream heads keep the earlier configured seed.
            if(winner == streams.size() || streams[s][next[s]].score > streams[winner][next[winner]].score)
                winner = s;
        }
        if(winner == streams.size()) {
            result.status = R4ReferenceStatus::StreamsExhausted;
            result.candidates = std::move(candidates);
            return result;
        }
        const auto address = streams[winner][next[winner]++].index;
        const auto& list = m_input.seeds[winner].addresses[address].documents;
        if(list.size() > remaining_postings) return result;
        remaining_postings -= list.size();
        ++result.work[winner].opened_postings;
        for(const auto doc : list) {
            ++result.work[winner].posting_entries;
            if(seen[doc]) continue;
            if(candidates.size() == max_unique) return result;
            seen[doc] = true;
            candidates.push_back(doc);
            ++result.unique_accepted;
        }
    }
    result.overshoot = candidates.size() - limits.target_candidates;
    result.status = R4ReferenceStatus::TargetReached;
    result.candidates = std::move(candidates);
    return result;
}

} // namespace agent_memory::index_detail
