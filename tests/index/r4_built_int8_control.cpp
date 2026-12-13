#include <agent_memory/index/ModernR4RouteInternal.hpp>
#include <agent_memory/index/SharedInt8ScoringInternal.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
namespace am = agent_memory;
namespace r4 = agent_memory::index_detail;

constexpr std::size_t kGroups = 64;
constexpr std::uint32_t kPerGroup = 81;
constexpr std::uint32_t kDocuments = kGroups * kPerGroup;
constexpr std::size_t kDimensions = 4;
constexpr std::size_t kLanes = 32;
constexpr std::size_t kRepresentatives = 16;
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
static_assert(kDocuments > 5000 && kDocuments <= r4::kMaxR4ReferenceDocuments);

struct Document final {
    am::KnowledgeUnitId unit;
    std::array<float, kDimensions> vector;
    std::array<std::uint16_t, r4::kModernR4SeedOrder.size()> addresses;
};

struct Code final {
    am::KnowledgeUnitId unit;
    am::ByteBuffer bytes;
};

struct Generation final {
    r4::ModernR4ReferenceRoute route;
    std::vector<Code> by_ordinal;
};

void expect(bool success, const char* message) {
    if(!success) throw std::runtime_error(message);
}

template<class Fn>
void rejects(Fn&& fn, const char* message) {
    try { fn(); }
    catch(const std::invalid_argument&) { return; }
    throw std::runtime_error(message);
}

float scale_for(double maximum) {
    // Keep an exactly-zero K1 dimension admissible, even if a mean cancels.
    return maximum == 0 ? 1.0F : std::max(static_cast<float>(maximum / 127), std::numeric_limits<float>::min());
}

int quantized(double value, float scale) {
    return static_cast<int>(std::clamp(std::round(value / scale), -127.0, 127.0));
}

void append_scale(am::ByteBuffer& bytes, float scale) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &scale, sizeof(bits));
    for(unsigned shift = 0; shift < 32; shift += 8)
        bytes.push_back(static_cast<std::uint8_t>(bits >> shift));
}

// Limited builder control: supplied partitions, unnormalized means of unit
// vectors for K1, first actual documents for K16. No training or scorer choice.
Generation build(const std::vector<Document>& documents) {
    if(documents.empty() || documents.size() > r4::kMaxR4ReferenceDocuments)
        throw std::invalid_argument("invalid compact builder population");
    r4::R4ReferenceInput route{"synthetic-built-three-stream-v1", static_cast<std::uint32_t>(documents.size()), {}};
    std::vector<Code> codes;
    std::vector<float> scales;
    std::set<am::KnowledgeUnitId> seen;
    codes.reserve(documents.size());
    scales.reserve(documents.size());
    for(const auto& doc : documents) {
        double norm_sq = 0, maximum = 0;
        for(double x : doc.vector) {
            norm_sq += x * x;
            maximum = std::max(maximum, std::abs(x));
        }
        if(doc.unit.empty() || !seen.insert(doc.unit).second || !std::isfinite(norm_sq) || std::abs(norm_sq - 1) > 2.0e-6)
            throw std::invalid_argument("invalid compact builder unit or vector");
        const auto scale = scales.emplace_back(scale_for(maximum));
        auto& code = codes.emplace_back(Code{doc.unit, {}}).bytes;
        code.reserve(kDimensions);
        for(double x : doc.vector) code.push_back(static_cast<std::uint8_t>(quantized(x, scale)));
    }

    for(std::size_t s = 0; s < route.seeds.size(); ++s) {
        auto& seed = route.seeds[s];
        seed.seed = r4::kModernR4SeedOrder[s];
        seed.supplied_model_id = "synthetic-k1-mean-k16-prefix-v1";
        std::map<std::uint16_t, std::vector<std::uint32_t>> postings;
        for(std::uint32_t ordinal = 0; ordinal < route.document_count; ++ordinal) {
            auto at = postings.try_emplace(documents[ordinal].addresses[s]);
            if(at.second && postings.size() > kGroups)
                throw std::invalid_argument("compact builder address cap exceeded");
            at.first->second.push_back(ordinal);
        }

        std::array<double, kDimensions> maxima{};
        std::vector<std::array<double, kDimensions>> means;
        const auto padded = (postings.size() + kLanes - 1) / kLanes * kLanes;
        seed.k1_aosoa32.resize(padded * kDimensions);
        for(auto& [address, members] : postings) {
            auto& mean = means.emplace_back(std::array<double, kDimensions>{});
            for(const auto ordinal : members)
                for(std::size_t d = 0; d < kDimensions; ++d) mean[d] += documents[ordinal].vector[d];
            for(std::size_t d = 0; d < kDimensions; ++d) {
                mean[d] /= static_cast<double>(members.size());
                maxima[d] = std::max(maxima[d], std::abs(mean[d]));
            }
            const auto first = static_cast<std::uint32_t>(seed.k16_records.size() / (kDimensions + sizeof(float)));
            const auto count = std::min(kRepresentatives, members.size());
            for(std::size_t i = 0; i < count; ++i) {
                const auto ordinal = members[i];
                for(int byte : codes[ordinal].bytes) {
                    const int signed_value = byte < 128 ? byte : byte - 256;
                    seed.k16_records.push_back(static_cast<std::uint8_t>(signed_value + 127));
                }
                append_scale(seed.k16_records, scales[ordinal]);
            }
            seed.addresses.push_back({address, first, static_cast<std::uint8_t>(count), std::move(members)});
        }
        for(double maximum : maxima) seed.k1_dimension_scales.push_back(scale_for(maximum));
        for(std::size_t row = 0; row < means.size(); ++row)
            for(std::size_t d = 0; d < kDimensions; ++d) {
                const auto at = (row / kLanes * kDimensions + d) * kLanes + row % kLanes;
                seed.k1_aosoa32[at] = static_cast<std::uint8_t>(quantized(means[row][d], seed.k1_dimension_scales[d]));
            }
    }
    return {r4::ModernR4ReferenceRoute(std::move(route)), std::move(codes)};
}

std::vector<Document> population() {
    std::vector<Document> data;
    for(std::uint32_t i = 0; i < kDocuments; ++i) {
        const auto group = static_cast<std::uint16_t>(i / kPerGroup);
        // Put the last two document groups first within the fourth direction,
        // so the control actually retrieves ordinals beyond the old cap.
        const auto address = static_cast<std::uint16_t>(group ^ (group >= 48U ? 14U : 0U));
        // Descending, sparse canonical IDs differ from ordinal ordering.
        Document doc{am::KnowledgeUnitId{1000U + 7U * (kDocuments - i)}, {},
            {address, static_cast<std::uint16_t>(address ^ 16U), static_cast<std::uint16_t>(address ^ 1U)}};
        doc.vector[group / 16U] = 1;
        if(group >= 48U) {
            // Equal fourth-coordinate means; group 63 has a better K16 max.
            doc.vector = {0.5F, 0.5F, 0.5F, 0.5F};
            if(group == 63U && i % kPerGroup == 0) doc.vector = {0, 0, 0, 1};
            if(group == 63U && i % kPerGroup == 1) doc.vector = {1, 0, 0, 0};
        }
        data.push_back(doc);
    }
    return data;
}

void check_query(const Generation& built, std::size_t direction) {
    am::Embedding query{std::vector<float>(kDimensions)};
    query.values[direction] = 1;
    const bool refine_first = direction == 3;
    const auto posting_budget = (refine_first ? 2 : 3) * kPerGroup;
    const r4::R4ReferenceLimits limits{1, 2 * kPerGroup - 1, 1, 3 * kGroups,
        3 * kRepresentatives, posting_budget, 2 * kPerGroup};
    const auto routed = built.route.generate(query.values, limits);
    expect(routed.status == r4::R4ReferenceStatus::TargetReached && routed.unique_accepted == 2 * kPerGroup &&
           routed.overshoot == 1, "built route did not deduplicate and keep whole postings");
    for(std::size_t s = 0; s < routed.work.size(); ++s) {
        const auto& work = routed.work[s];
        const auto opened = refine_first && s == 1 ? 0U : 1U;
        expect(work.coarse_addresses == kGroups && work.representatives == kRepresentatives &&
               work.opened_postings == opened && work.posting_entries == opened * kPerGroup, "built route work differs");
    }

    // The independently enumerated oracle does not decode or inspect any K1,
    // K16 or membership payload. Stream 1 repeats stream 0 for direction zero.
    // For direction three, seed 2 leads despite equal means and seed 1 is skipped.
    std::vector<r4::SharedInt8Row> candidates;
    expect(routed.candidates.size() == 2 * kPerGroup, "duplicate or missing candidate in built route");
    for(std::uint32_t i = 0; i < 2 * kPerGroup; ++i) {
        const auto expected = refine_first ? (i + kPerGroup) % (2 * kPerGroup) + 62 * kPerGroup : i;
        expect(routed.candidates[i] == expected, "wrong candidate ordinal or posting order");
        const auto& code = built.by_ordinal.at(routed.candidates[i]);
        expect(code.unit.value() == 1000U + 7U * (kDocuments - expected), "ordinal was bound to the wrong unit");
        candidates.push_back({code.unit, {code.bytes.data(), code.bytes.size()}});
    }
    const auto bytes = 2 * kPerGroup * kDimensions;
    const auto ranked = r4::rank_shared_int8(query, candidates, 5, bytes);
    expect(ranked && ranked->size() == 5, "shared INT8 did not score the full deduplicated window");
    for(std::uint32_t i = 0; i < ranked->size(); ++i) {
        const auto ordinal = !refine_first ? 2 * kPerGroup - 1U - i : i == 0 ? 63U * kPerGroup : kDocuments - i;
        const auto expected = 1000U + 7U * (kDocuments - ordinal);
        const auto score = refine_first && i != 0 ? 0.5 : 1.0;
        expect((*ranked)[i].unit.value() == expected && std::abs((*ranked)[i].score - score) < 1e-14,
               "shared INT8 changed the canonical ID, score, or cutoff order");
    }
    expect(!r4::rank_shared_int8(query, candidates, 5, bytes - 1), "shared INT8 ignored the exact byte budget");
    auto tighter = limits;
    --tighter.max_posting_entries;
    const auto refused = built.route.generate(query.values, tighter);
    expect(refused.status == r4::R4ReferenceStatus::BudgetExceeded && refused.candidates.empty(),
           "post-dedup result escaped a raw membership-visit budget refusal");
}

void check_historical_target(const Generation& built) {
    constexpr std::size_t target = 5000;
    constexpr std::size_t unique = 62 * kPerGroup;
    constexpr std::size_t visits = (62 + 32 + 32) * kPerGroup;
    constexpr std::size_t overshoot = unique - target;
    const am::Embedding query{{1, 0, 0, 0}};
    const r4::R4ReferenceLimits limits{kGroups, target, overshoot, 3 * kGroups,
        3 * kGroups * kRepresentatives, visits, unique};
    const auto routed = built.route.generate(query.values, limits);
    expect(routed.status == r4::R4ReferenceStatus::TargetReached && routed.unique_accepted == unique &&
           routed.overshoot == overshoot, "5,000 target did not preserve the whole posting");
    expect(routed.work[0].opened_postings == 62 && routed.work[1].opened_postings == 32 &&
           routed.work[2].opened_postings == 32, "5,000 target did not charge duplicate postings");
    std::set<std::uint32_t> actual(routed.candidates.begin(), routed.candidates.end());
    expect(actual.size() == unique && routed.candidates.size() == unique, "duplicate at 5,000 target");
    for(std::uint32_t ordinal = 0; ordinal < kDocuments; ++ordinal) {
        // All positive groups precede zero-score groups 16..47. With the
        // first seed winning equal heads, groups 46 and 47 remain unopened.
        const auto group = ordinal / kPerGroup;
        expect(actual.count(ordinal) == (group != 46 && group != 47), "wrong 5,000-target membership");
    }
    std::vector<r4::SharedInt8Row> candidates;
    for(const auto ordinal : routed.candidates) {
        const auto& code = built.by_ordinal.at(ordinal);
        candidates.push_back({code.unit, {code.bytes.data(), code.bytes.size()}});
    }
    const auto ranked = r4::rank_shared_int8(query, candidates, 5, unique * kDimensions);
    expect(ranked && ranked->size() == 5, "5,000-target INT8 scoring failed");
    for(std::uint32_t i = 0; i < ranked->size(); ++i) {
        const auto ordinal = i == 0 ? 63U * kPerGroup + 1U : 16U * kPerGroup - i;
        expect((*ranked)[i].unit.value() == 1000U + 7U * (kDocuments - ordinal) &&
               (*ranked)[i].score == 1, "wrong 5,000-target INT8 leaders");
    }

    for(auto bound : {&r4::R4ReferenceLimits::max_posting_entries, &r4::R4ReferenceLimits::max_candidates,
                      &r4::R4ReferenceLimits::max_overshoot}) {
        auto tighter = limits;
        --(tighter.*bound);
        const auto rejected = built.route.generate(query.values, tighter);
        expect(rejected.status == r4::R4ReferenceStatus::BudgetExceeded && rejected.candidates.empty(),
               "one-short 5,000-target budget leaked a candidate window");
    }
}

} // namespace

int main() try {
    const auto built = build(population()); // No FP32 document population retained at query time.
    expect(built.by_ordinal.size() == kDocuments, "generation did not store exactly one code per document");
    check_query(built, 0);
    check_query(built, 3); // The winning group lives in the second K1 tile.
    check_historical_target(built);
    auto invalid = population();
    invalid.back().unit = invalid.front().unit;
    rejects([&] { (void)build(invalid); }, "builder accepted two ordinals for one unit");
    invalid.back().unit = am::KnowledgeUnitId{1007};
    invalid.back().vector.fill(0);
    rejects([&] { (void)build(invalid); }, "builder accepted a zero document vector");
    invalid.resize(r4::kMaxR4ReferenceDocuments + 1);
    rejects([&] { (void)build(invalid); }, "builder accepted a population beyond the document cap");
    std::cout << "5184 documents; 5000 target, 10206 visits, 5022 unique, 22 whole-posting overshoot\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
