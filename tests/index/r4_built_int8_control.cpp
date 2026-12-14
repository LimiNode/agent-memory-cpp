#include <agent_memory/index/NonlearnedR4BuilderInternal.hpp>
#include <agent_memory/index/SharedInt8ScoringInternal.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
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
constexpr auto kDimensions = r4::kNonlearnedR4Dimensions;
constexpr auto kRepresentatives = r4::kMaxR4RepresentativesPerAddress;
constexpr std::array<std::size_t, 4> kAxes{0, 127, 255, 383};
static_assert(kDocuments > 5000 && kDocuments <= r4::kMaxR4ReferenceDocuments);

struct Generation final {
    r4::ModernR4ReferenceRoute route;
    std::vector<am::KnowledgeUnitId> units;
    am::ByteBuffer codes;

    r4::SharedInt8Row row(std::uint32_t ordinal) const {
        return {units.at(ordinal), {codes.data() + kDimensions * ordinal, kDimensions}};
    }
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

std::vector<r4::NonlearnedR4Document> population() {
    std::vector<r4::NonlearnedR4Document> data;
    data.reserve(kDocuments);
    for(std::uint32_t i = 0; i < kDocuments; ++i) {
        const auto group = static_cast<std::uint16_t>(i / kPerGroup);
        // Put the last two document groups first within the fourth direction,
        // so the control actually retrieves ordinals beyond the old cap.
        const auto address = static_cast<std::uint16_t>(group ^ (group >= 48U ? 14U : 0U));
        // Descending, sparse canonical IDs differ from ordinal ordering.
        r4::NonlearnedR4Document doc{am::KnowledgeUnitId{1000U + 7U * (kDocuments - i)}, {},
            {address, static_cast<std::uint16_t>(address ^ 16U), static_cast<std::uint16_t>(address ^ 1U)}};
        doc.coordinates[kAxes[group / 16U]] = 1;
        if(group >= 48U) {
            // Equal fourth-direction means; group 63 has a better K16 max.
            for(const auto axis : kAxes) doc.coordinates[axis] = 0.5F;
            if(group == 63U && i % kPerGroup < 2) {
                doc.coordinates.fill(0);
                doc.coordinates[i % kPerGroup == 0 ? kAxes.back() : kAxes.front()] = 1;
            }
        }
        data.push_back(doc);
    }
    return data;
}

void check_packed_bytes() {
    std::vector<r4::NonlearnedR4Document> documents{
        {am::KnowledgeUnitId{0x100000001ULL}, {}, {9, 9, 9}},
        {am::KnowledgeUnitId{7}, {}, {3, 3, 3}}
    };
    documents[0].coordinates[0] = 0.6F;
    documents[0].coordinates[383] = -0.8F;
    documents[1].coordinates[127] = -1;
    const auto built = r4::build_nonlearned_r4("literal-byte-fixture", documents);
    expect(built.units_by_ordinal == std::vector<am::KnowledgeUnitId>{am::KnowledgeUnitId{0x100000001ULL},
           am::KnowledgeUnitId{7}}, "packing sorted or narrowed unit IDs");
    // Literal oracle: round(127 * 0.6 / 0.8) = 95; -127 encodes as 129.
    // The second row starts at byte 384; neither row carries scale or padding.
    am::ByteBuffer expected(768);
    expected[0] = 95;
    expected[383] = 129;
    expected[511] = 129;
    expect(built.document_codes == expected, "384-byte signed code stride or coordinates differ");
    for(const auto& seed : built.route.seeds) {
        expect(seed.addresses.size() == 2 && seed.addresses[0].numeric_address == 3 &&
               seed.addresses[0].documents == std::vector<std::uint32_t>{1} &&
               seed.addresses[1].numeric_address == 9 &&
               seed.addresses[1].documents == std::vector<std::uint32_t>{0},
               "route addresses changed the ordinal bindings");
        expect(seed.k1_aosoa32.size() == 384 * 32 && seed.k1_aosoa32[127 * 32] == 129 &&
               seed.k1_aosoa32[1] == 127 && seed.k1_aosoa32[383 * 32 + 1] == 129 &&
               seed.k1_aosoa32[383 * 32 + 2] == 0, "K1 AoSoA32 layout differs");
        expect(seed.k16_records.size() == 2 * 388 && seed.k16_records[127] == 0 &&
               seed.k16_records[388] == 222 && seed.k16_records[388 + 383] == 0,
               "K16 bias or representative row stride differs");
        // Independent binary32 little-endian encodings of 1/127 and 0.8F/127.
        const std::array<std::uint8_t, 4> scale_one{4, 2, 1, 60}, scale_fraction{160, 105, 206, 59};
        expect(std::equal(scale_one.begin(), scale_one.end(), seed.k16_records.begin() + 384) &&
               std::equal(scale_fraction.begin(), scale_fraction.end(), seed.k16_records.begin() + 388 + 384),
               "K16 scale placement or little-endian representation differs");
    }
}

void check_query(const Generation& built, std::size_t direction) {
    am::Embedding query{std::vector<float>(kDimensions)};
    query.values[kAxes[direction]] = 1;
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
        const auto row = built.row(routed.candidates[i]);
        expect(row.unit.value() == 1000U + 7U * (kDocuments - expected), "ordinal was bound to the wrong unit");
        candidates.push_back(row);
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
    am::Embedding query{std::vector<float>(kDimensions)};
    query.values[kAxes.front()] = 1;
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
    for(const auto ordinal : routed.candidates) candidates.push_back(built.row(ordinal));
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
    check_packed_bytes();
    auto generation = r4::build_nonlearned_r4("synthetic-nonlearned-384-control", population());
    expect(generation.route.generation_id == "synthetic-nonlearned-384-control" &&
           generation.route.document_count == kDocuments && generation.units_by_ordinal.size() == kDocuments &&
           generation.document_codes.size() == kDocuments * kDimensions,
           "built generation lost identity or a code row");
    for(std::uint32_t i = 0; i < kDocuments; ++i)
        expect(generation.units_by_ordinal[i].value() == 1000U + 7U * (kDocuments - i),
               "builder changed source unit-id order");
    const Generation built{r4::ModernR4ReferenceRoute(std::move(generation.route)),
        std::move(generation.units_by_ordinal), std::move(generation.document_codes)};
    check_query(built, 0);
    check_query(built, 3); // The winning group lives in the second K1 tile.
    check_historical_target(built);
    auto invalid = population();
    invalid.back().unit = invalid.front().unit;
    rejects([&] { (void)r4::build_nonlearned_r4("duplicate", invalid); },
            "builder accepted two ordinals for one unit");
    invalid.back().unit = am::KnowledgeUnitId{1007};
    invalid.back().coordinates.fill(0);
    rejects([&] { (void)r4::build_nonlearned_r4("zero", invalid); }, "builder accepted a zero document vector");
    invalid.back().coordinates[383] = std::numeric_limits<float>::quiet_NaN();
    rejects([&] { (void)r4::build_nonlearned_r4("nan", invalid); }, "builder accepted a nonfinite document vector");
    invalid.resize(r4::kMaxR4ReferenceAddresses + 1);
    for(std::size_t i = 0; i < invalid.size(); ++i)
        invalid[i].addresses[0] = static_cast<std::uint16_t>(i);
    rejects([&] { (void)r4::build_nonlearned_r4("too-many-addresses", invalid); },
            "builder accepted a stream beyond the occupied-address cap");
    invalid.resize(r4::kMaxR4ReferenceDocuments + 1);
    rejects([&] { (void)r4::build_nonlearned_r4("over-cap", invalid); }, "builder accepted an over-cap population");
    std::cout << "5184 documents; 5000 target, 10206 visits, 5022 unique, 22 whole-posting overshoot\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
