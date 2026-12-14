#include "NonlearnedR4BuilderInternal.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
#error The non-learned R4 builder requires unreassociated floating-point arithmetic.
#endif

namespace agent_memory::index_detail {
namespace {

constexpr auto dimensions = kNonlearnedR4Dimensions;
constexpr std::size_t representative_bytes = dimensions + sizeof(float);
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
static_assert(kMaxR4ReferenceDocuments * dimensions <= std::numeric_limits<std::uint32_t>::max());

float scale_for(double maximum) {
    // A positive unit scale encodes an all-zero K1 dimension without a special row.
    if(maximum == 0) return 1.0F;
    return std::max(static_cast<float>(maximum / 127), std::numeric_limits<float>::min());
}

int quantized(double value, float scale) {
    return static_cast<int>(std::clamp(std::round(value / scale), -127.0, 127.0));
}

void append_scale(ByteBuffer& bytes, float scale) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &scale, sizeof(bits));
    for(unsigned shift = 0; shift < 32; shift += 8)
        bytes.push_back(static_cast<std::uint8_t>(bits >> shift));
}

using Posting = std::vector<std::uint32_t>;
using Partition = std::map<std::uint16_t, Posting>;

Partition build_partition(const std::vector<NonlearnedR4Document>& documents, std::size_t stream) {
    Partition postings;
    for(std::uint32_t ordinal = 0; ordinal < documents.size(); ++ordinal) {
        auto at = postings.try_emplace(documents[ordinal].addresses[stream]);
        if(at.second && postings.size() > kMaxR4ReferenceAddresses)
            throw std::invalid_argument("non-learned R4 address cap exceeded");
        at.first->second.push_back(ordinal);
    }
    return postings;
}

R4ReferenceSeed build_stream(
    const std::vector<NonlearnedR4Document>& documents, const ByteBuffer& codes,
    const std::vector<float>& scales, std::size_t stream) {
    R4ReferenceSeed seed{};
    seed.seed = kModernR4SeedOrder[stream];
    seed.supplied_model_id = "nonlearned-r4-384-k1-mean-k16-prefix-v1";
    auto postings = build_partition(documents, stream);
    std::array<double, dimensions> maxima{};
    std::vector<std::array<double, dimensions>> means;
    means.reserve(postings.size());
    seed.addresses.reserve(postings.size());

    for(auto& [address, members] : postings) {
        auto& mean = means.emplace_back(std::array<double, dimensions>{});
        for(const auto ordinal : members)
            for(std::size_t d = 0; d < dimensions; ++d) mean[d] += documents[ordinal].coordinates[d];
        for(std::size_t d = 0; d < dimensions; ++d) {
            mean[d] /= static_cast<double>(members.size());
            maxima[d] = std::max(maxima[d], std::abs(mean[d]));
        }
        const auto first = static_cast<std::uint32_t>(seed.k16_records.size() / representative_bytes);
        const auto count = std::min(kMaxR4RepresentativesPerAddress, members.size());
        for(std::size_t i = 0; i < count; ++i) {
            const auto ordinal = members[i];
            const auto offset = static_cast<std::size_t>(ordinal) * dimensions;
            for(std::size_t d = 0; d < dimensions; ++d) {
                // Translate the signed document code to the existing biased K16 wire byte.
                const int code = codes[offset + d];
                seed.k16_records.push_back(static_cast<std::uint8_t>((code < 128 ? code : code - 256) + 127));
            }
            append_scale(seed.k16_records, scales[ordinal]);
        }
        seed.addresses.push_back({address, first, static_cast<std::uint8_t>(count), std::move(members)});
    }
    for(double maximum : maxima) seed.k1_dimension_scales.push_back(scale_for(maximum));
    const auto padded = (means.size() + kR4CoarseLanes - 1) / kR4CoarseLanes * kR4CoarseLanes;
    seed.k1_aosoa32.resize(padded * dimensions);
    for(std::size_t row = 0; row < means.size(); ++row)
        for(std::size_t d = 0; d < dimensions; ++d) {
            const auto at = (row / kR4CoarseLanes * dimensions + d) * kR4CoarseLanes + row % kR4CoarseLanes;
            seed.k1_aosoa32[at] = static_cast<std::uint8_t>(quantized(means[row][d], seed.k1_dimension_scales[d]));
        }
    return seed;
}

} // namespace

NonlearnedR4Build build_nonlearned_r4(
    std::string generation_id, const std::vector<NonlearnedR4Document>& documents) {
    if(generation_id.empty() || generation_id.size() > 128 ||
       documents.empty() || documents.size() > kMaxR4ReferenceDocuments)
        throw std::invalid_argument("invalid non-learned R4 generation or population");
    NonlearnedR4Build result{};
    result.route.generation_id = std::move(generation_id);
    result.route.document_count = static_cast<std::uint32_t>(documents.size());
    result.units_by_ordinal.reserve(documents.size());
    result.document_codes.reserve(documents.size() * dimensions);
    std::vector<float> scales;
    scales.reserve(documents.size());
    std::set<KnowledgeUnitId> seen;
    for(const auto& doc : documents) {
        double norm_sq = 0, maximum = 0;
        for(double x : doc.coordinates) {
            norm_sq += x * x;
            maximum = std::max(maximum, std::abs(x));
        }
        if(doc.unit.empty() || !seen.insert(doc.unit).second || !std::isfinite(norm_sq) ||
           std::abs(norm_sq - 1) > 2.0e-6)
            throw std::invalid_argument("invalid non-learned R4 unit or vector");
        const auto scale = scales.emplace_back(scale_for(maximum));
        result.units_by_ordinal.push_back(doc.unit);
        for(double x : doc.coordinates) result.document_codes.push_back(static_cast<std::uint8_t>(quantized(x, scale)));
    }
    for(std::size_t s = 0; s < result.route.seeds.size(); ++s)
        result.route.seeds[s] = build_stream(documents, result.document_codes, scales, s);
    return result;
}

} // namespace agent_memory::index_detail
