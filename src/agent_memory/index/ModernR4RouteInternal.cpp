#include "ModernR4RouteInternal.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
#error The Modern R4 reference needs unreassociated FP32 scoring.
#endif

namespace agent_memory::index_detail {
namespace {

constexpr std::size_t kMaxDimension = 384;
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

void validate_identity(std::string_view id, std::uint32_t count) {
    require(!id.empty() && id.size() <= 128 && count > 0 && count <= kMaxR4ReferenceDocuments,
            "invalid Modern R4 reference generation identity or document count");
}

void validate(const R4StagedInput& input) {
    validate_identity(input.generation_id, input.document_count);
    const auto dimensions = input.seeds[0].k1_dimension_scales.size();
    require(dimensions > 0 && dimensions <= kMaxDimension, "invalid Modern R4 dimension");
    const auto record_bytes = dimensions + sizeof(float);
    for(std::size_t s = 0; s < input.seeds.size(); ++s) {
        const auto& seed = input.seeds[s];
        const auto count = seed.addresses.size();
        require(seed.seed == kModernR4SeedOrder[s] && !seed.supplied_model_id.empty() &&
                seed.supplied_model_id.size() <= 128 && count > 0 && count <= kMaxR4ReferenceAddresses,
                "invalid Modern R4 seed, model identity or address count");
        const auto padded = ((count + kR4CoarseLanes - 1) / kR4CoarseLanes) * kR4CoarseLanes;
        require(seed.k1_dimension_scales.size() == dimensions &&
                std::all_of(seed.k1_dimension_scales.begin(), seed.k1_dimension_scales.end(), positive_finite) &&
                seed.k1_aosoa32.size() == padded * dimensions && seed.k16_records.size() % record_bytes == 0,
                "malformed Modern R4 K1/K16 sidecar shape");
        std::size_t representative_offset = 0;
        std::size_t declared_members = 0;
        for(std::size_t i = 0; i < count; ++i) {
            const auto& address = seed.addresses[i];
            require(address.numeric_address <= std::numeric_limits<std::uint16_t>::max() &&
                    (i == 0 || seed.addresses[i - 1].numeric_address < address.numeric_address) &&
                    address.first_representative == representative_offset && address.representative_count > 0 &&
                    address.representative_count <= kMaxR4RepresentativesPerAddress &&
                    address.representative_count <= address.posting_count &&
                    address.posting_count <= input.document_count - declared_members,
                    "malformed Modern R4 address, posting or representative extent");
            representative_offset += address.representative_count;
            declared_members += address.posting_count;
        }
        require(declared_members == input.document_count &&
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
    const R4StagedSeed& seed, const std::vector<float>& query, std::size_t take
) {
    // Same per-lane operation order as the historical AoSoA32 AVX2 branch.
    // Padding lanes do not enter the address order.
    std::vector<RankedAddress> scores(seed.addresses.size());
    for(std::size_t i = 0; i < scores.size(); ++i) scores[i].index = i;
    for(std::size_t first = 0; first < scores.size(); first += kR4CoarseLanes) {
        const auto valid = std::min(kR4CoarseLanes, scores.size() - first);
        for(std::size_t d = 0; d < query.size(); ++d) {
            const auto base = first * query.size() + d * kR4CoarseLanes;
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
    const R4StagedSeed& seed, const R4StagedAddress& address, const std::vector<float>& query
) {
    const auto record_bytes = query.size() + sizeof(float);
    float maximum = -std::numeric_limits<float>::infinity();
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

using RankedStreams = std::array<std::vector<RankedAddress>, kModernR4SeedOrder.size()>;

bool rank_address_streams(
    const R4StagedInput& input, const std::vector<float>& query, const R4ReferenceLimits& limits,
    RankedStreams& streams, R4ReferenceResult& result
) {
    const auto dimension = input.seeds[0].k1_dimension_scales.size();
    require(query.size() == dimension &&
            std::all_of(query.begin(), query.end(), [](float v) { return std::isfinite(v); }),
            "invalid Modern R4 query dimension or nonfinite coordinate");
    require(limits.target_candidates > 0 && limits.refine_addresses_per_seed > 0,
            "Modern R4 requires positive target and refinement depth");
    std::size_t remaining_coarse = limits.max_coarse_addresses;
    for(const auto& seed : input.seeds) {
        const auto count = seed.addresses.size();
        require(limits.refine_addresses_per_seed <= count, "Modern R4 refinement exceeds seed address count");
        if(count > remaining_coarse) return false;
        remaining_coarse -= count;
    }
    if(limits.target_candidates > limits.max_candidates) return false;

    std::size_t remaining_representatives = limits.max_representatives;
    for(std::size_t s = 0; s < streams.size(); ++s) {
        const auto& seed = input.seeds[s];
        streams[s] = select_coarse(seed, query, limits.refine_addresses_per_seed);
        result.work[s].coarse_addresses = seed.addresses.size();
        for(const auto& picked : streams[s]) {
            const auto count = seed.addresses[picked.index].representative_count;
            if(count > remaining_representatives) return false;
            remaining_representatives -= count;
        }
    }
    for(std::size_t s = 0; s < streams.size(); ++s) {
        const auto& seed = input.seeds[s];
        for(auto& picked : streams[s]) {
            const auto& address = seed.addresses[picked.index];
            picked.score = refine(seed, address, query);
            ++result.work[s].refined_addresses;
            result.work[s].representatives += address.representative_count;
        }
        std::sort(streams[s].begin(), streams[s].end(), better);
    }
    return true;
}

R4ReferenceResult fuse_ranked_streams(
    const R4StagedInput& input, const R4ReferenceLimits& limits, const RankedStreams& streams,
    const R4PostingReader& read_posting, const R4OrdinalAdmission& admit, R4ReferenceResult result
) {
    const auto max_unique = limits.target_candidates +
        std::min(limits.max_overshoot, limits.max_candidates - limits.target_candidates);
    std::vector<std::uint32_t> candidates;
    candidates.reserve(std::min<std::size_t>(input.document_count, max_unique));
    // The last list that visited each ordinal distinguishes permitted
    // cross-list deduplication from corruption inside a single posting.
    std::vector<std::uint32_t> seen(input.document_count);
    std::uint32_t list_number = 0;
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
        const auto& seed = input.seeds[winner];
        const auto& address = seed.addresses[streams[winner][next[winner]++].index];
        if(address.posting_count > remaining_postings) return result;
        remaining_postings -= address.posting_count;
        require(static_cast<bool>(read_posting), "Modern R4 posting reader is required");
        const auto list = read_posting({seed.seed, address.numeric_address}, address.posting_count);
        if(!list.ordinals || list.count != address.posting_count)
            throw std::runtime_error("Modern R4 posting does not match the route extent");
        ++list_number;
        ++result.work[winner].opened_postings;
        for(std::size_t i = 0; i < list.count; ++i) {
            const auto doc = list.ordinals[i];
            ++result.work[winner].posting_entries;
            if(doc >= seen.size() || seen[doc] == list_number)
                throw std::runtime_error("duplicate or invalid ordinal in Modern R4 posting");
            const bool is_repeat = seen[doc] != 0;
            seen[doc] = list_number;
            // Denied ordinals still cost a posting visit, but cannot fill the window.
            if(is_repeat || (admit && !admit(doc))) continue;
            if(candidates.size() == max_unique) return result;
            candidates.push_back(doc);
            ++result.unique_accepted;
        }
    }
    result.overshoot = candidates.size() - limits.target_candidates;
    result.status = R4ReferenceStatus::TargetReached;
    result.candidates = std::move(candidates);
    return result;
}

} // namespace

ModernR4StagedRoute::ModernR4StagedRoute(R4StagedInput&& input) {
    validate(input);
    m_input = std::move(input);
}

R4ReferenceResult ModernR4StagedRoute::generate(
    const std::vector<float>& query, const R4ReferenceLimits& limits, const R4PostingReader& read_posting,
    const R4OrdinalAdmission& admit
) const {
    RankedStreams streams;
    R4ReferenceResult result;
    if(!rank_address_streams(m_input, query, limits, streams, result)) return result;
    return fuse_ranked_streams(m_input, limits, streams, read_posting, admit, std::move(result));
}

R4StagedInput ModernR4ReferenceRoute::separate(R4ReferenceInput&& input, Postings& postings) {
    validate_identity(input.generation_id, input.document_count);
    R4StagedInput staged{std::move(input.generation_id), input.document_count, {}};
    for(std::size_t s = 0; s < input.seeds.size(); ++s) {
        auto& from = input.seeds[s];
        require(from.addresses.size() <= kMaxR4ReferenceAddresses, "invalid Modern R4 address count");
        auto& to = staged.seeds[s];
        to = {from.seed, std::move(from.supplied_model_id), std::move(from.k1_aosoa32),
            std::move(from.k1_dimension_scales), std::move(from.k16_records), {}};
        std::vector<bool> seen(input.document_count);
        for(auto& address : from.addresses) {
            require(address.documents.size() <= input.document_count, "invalid Modern R4 posting extent");
            for(const auto ordinal : address.documents) {
                require(ordinal < seen.size() && !seen[ordinal], "duplicate or invalid Modern R4 document");
                seen[ordinal] = true;
            }
            to.addresses.push_back({address.numeric_address, address.first_representative,
                address.representative_count, static_cast<std::uint32_t>(address.documents.size())});
            postings[s].push_back({address.numeric_address, std::move(address.documents)});
        }
    }
    return staged;
}

ModernR4ReferenceRoute::ModernR4ReferenceRoute(R4ReferenceInput&& input)
    : m_route(separate(std::move(input), m_postings)) {}

R4ReferenceResult ModernR4ReferenceRoute::generate(
    const std::vector<float>& query, const R4ReferenceLimits& limits
) const {
    return m_route.generate(query, limits, [this](R4PostingRef ref, std::size_t) -> R4PostingView {
        const auto seed = std::find(kModernR4SeedOrder.begin(), kModernR4SeedOrder.end(), ref.seed);
        const auto& postings = m_postings.at(static_cast<std::size_t>(seed - kModernR4SeedOrder.begin()));
        const auto at = std::lower_bound(postings.begin(), postings.end(), ref.numeric_address,
            [](const Posting& posting, std::uint32_t address) { return posting.numeric_address < address; });
        if(at == postings.end() || at->numeric_address != ref.numeric_address) return {nullptr, 0};
        return {at->documents.data(), at->documents.size()};
    });
}

} // namespace agent_memory::index_detail
