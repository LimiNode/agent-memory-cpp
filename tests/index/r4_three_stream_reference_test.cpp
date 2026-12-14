#include <agent_memory/index/ModernR4RouteInternal.hpp>

#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {

namespace r4 = agent_memory::index_detail;
using Status = r4::R4ReferenceStatus;
using Ordinals = std::vector<std::uint32_t>;
constexpr std::size_t kAddresses = 33; // one live lane in the second AoSoA32 tile

void check(bool valid, const char* message) {
    if(!valid) throw std::runtime_error(message);
}

void set_coarse(r4::R4ReferenceSeed& seed, std::size_t row, std::size_t dim, int code) {
    seed.k1_aosoa32.at((row / 32 * 2 + dim) * 32 + row % 32) = static_cast<std::uint8_t>(code);
}

void representative(r4::R4ReferenceSeed& seed, int x, int y, bool halve = false) {
    // Independent fixture encoding: LE binary32 1.0 or 0.5.
    seed.k16_records.insert(seed.k16_records.end(), {
        static_cast<std::uint8_t>(x + 127), static_cast<std::uint8_t>(y + 127), 0, 0,
        static_cast<std::uint8_t>(halve ? 0 : 128), 63});
}

void set_negative_representatives(r4::R4ReferenceSeed& seed, float scale) {
    const auto dimensions = seed.k1_dimension_scales.size();
    const auto record_bytes = dimensions + sizeof(float);
    std::uint32_t bits = 0;
    std::memcpy(&bits, &scale, sizeof(bits));
    for(std::size_t offset = 0; offset < seed.k16_records.size(); offset += record_bytes) {
        seed.k16_records[offset] = 0; // signed code -127 in the query dimension
        for(unsigned byte = 0; byte < sizeof(bits); ++byte)
            seed.k16_records[offset + dimensions + byte] =
                static_cast<std::uint8_t>(bits >> (8U * byte));
    }
}

r4::R4ReferenceInput fixture() {
    r4::R4ReferenceInput data{"deterministic-axes-v1", 36, {}};
    for(std::size_t s = 0; s < data.seeds.size(); ++s) {
        auto& stream = data.seeds[s];
        stream.seed = r4::kModernR4SeedOrder[s];
        stream.supplied_model_id = "fixture-r4-max-axis-seed-" + std::to_string(stream.seed);
        stream.k1_dimension_scales = {0.5F, 2.0F};
        // The padding has the largest signed INT8 code. A buggy tail reader
        // could rank a padded lane instead of a real address.
        stream.k1_aosoa32.assign(128, 127);
        for(std::uint32_t row = 0; row < kAddresses; ++row) {
            const auto first = static_cast<std::uint32_t>(stream.k16_records.size() / 6U);
            stream.addresses.push_back({2U * row + 1U, first, 1, {row}});
            auto& address = stream.addresses.back();
            int x = 1, coarse = -3;
            if(s == 0 && row == 32) {
                coarse = 30; x = 8; address.documents = {32, 33, 34};
            } else if(s == 0 && row == 0) {
                coarse = 20; x = 9; address.documents = {0, 35};
                representative(stream, -9, 1);
                address.representative_count = 2;
            } else if(s == 1 && row == 0) {
                coarse = 30; x = 8; address.documents = {0, 34};
            } else if(s == 1 && row == 1) {
                coarse = 20; x = 7; address.documents = {1, 33};
            } else if(s == 1 && row == 29) {
                address.documents = {29, 35};
            } else if(s == 2 && row == 31) {
                coarse = 30; x = 8; address.documents = {31, 33, 35};
            } else if(s == 2 && row == 2) {
                coarse = 20; x = 6;
            } else if(s == 2 && row == 32) {
                address.documents = {32, 34};
            }
            const auto y = row == 31 ? 4 : row == 32 ? 2 : 1;
            representative(stream, 2 * x, 2 * (y + static_cast<int>(s)), true);
            set_coarse(stream, row, 0, coarse);
            set_coarse(stream, row, 1, static_cast<int>(row) - 16);
        }
    }
    return data;
}

template<class Mutate>
void refuse_generation(const char* diagnostic, const Mutate& mutate) {
    auto invalid = fixture();
    mutate(invalid);
    try {
        static_cast<void>(r4::ModernR4ReferenceRoute(std::move(invalid)));
    } catch(const std::invalid_argument& error) {
        check(std::string_view(error.what()).find(diagnostic) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("invalid sidecar was accepted");
}

void refuse_route(const r4::R4ReferenceResult& result) {
    check(result.status == Status::BudgetExceeded && result.candidates.empty() && result.overshoot == 0,
          "budget refusal carried partial candidates");
}

void same_result(const r4::R4ReferenceResult& direct, const r4::R4ReferenceResult& staged) {
    check(direct.status == staged.status && direct.unique_accepted == staged.unique_accepted &&
          direct.overshoot == staged.overshoot && direct.candidates == staged.candidates,
          "staged generation changed result status or ordinals");
    for(std::size_t s = 0; s < direct.work.size(); ++s) {
        const auto& a = direct.work[s];
        const auto& b = staged.work[s];
        check(a.coarse_addresses == b.coarse_addresses && a.refined_addresses == b.refined_addresses &&
              a.representatives == b.representatives && a.opened_postings == b.opened_postings &&
              a.posting_entries == b.posting_entries, "staged generation changed a work counter");
    }
}

void test_staged() {
    const auto source = fixture();
    const r4::ModernR4ReferenceRoute memory(fixture());
    r4::R4StagedInput tables{source.generation_id, source.document_count, {}};
    for(std::size_t s = 0; s < source.seeds.size(); ++s) {
        const auto& seed = source.seeds[s];
        auto& table = tables.seeds[s];
        table = {seed.seed, seed.supplied_model_id, seed.k1_aosoa32, seed.k1_dimension_scales, seed.k16_records, {}};
        for(const auto& a : seed.addresses)
            table.addresses.push_back({a.numeric_address, a.first_representative, a.representative_count,
                static_cast<std::uint32_t>(a.documents.size())});
    }
    auto invalid_tables = tables;
    --invalid_tables.seeds[0].addresses[32].posting_count;
    bool incomplete = false;
    try { (void)r4::ModernR4StagedRoute(std::move(invalid_tables)); }
    catch(const std::invalid_argument&) { incomplete = true; }
    check(incomplete, "staged route accepted incomplete declared membership counts");
    const r4::ModernR4StagedRoute staged(std::move(tables));

    using Ref = std::pair<std::uint32_t, std::uint32_t>;
    const auto& seeds = r4::kModernR4SeedOrder;
    const std::vector<Ref> trace{{seeds[0], 1}, {seeds[0], 65}, {seeds[1], 1}, {seeds[2], 63}, {seeds[1], 3}};
    const auto check_calls = [&](const std::vector<float>& query, const r4::R4ReferenceLimits& limits,
                                 const std::vector<Ref>& requested) {
        std::size_t next = 0;
        Ordinals scratch;
        const auto result = staged.generate(query, limits, [&](r4::R4PostingRef ref, std::size_t count) {
            check(next < requested.size() && requested[next++] == Ref{ref.seed, ref.numeric_address},
                  "staged route read an unneeded or out-of-order posting");
            for(const auto& seed : source.seeds)
                if(seed.seed == ref.seed)
                    for(const auto& address : seed.addresses)
                        if(address.numeric_address == ref.numeric_address) {
                            check(address.documents.size() == count, "reader received a wrong count bound");
                            scratch.assign(address.documents.begin(), address.documents.end());
                            return r4::R4PostingView{scratch.data(), scratch.size()};
                        }
            throw std::runtime_error("staged route passed a wrong seed/address key");
        });
        check(next == requested.size(), "staged route did not read an expected posting");
        same_result(memory.generate(query, limits), result);
    };

    const r4::R4ReferenceLimits all{2, 7, 0, 99, 7, 12, 7};
    check_calls({1, 0}, all, trace);
    check_calls({0, 1}, {2, 2, 1, 99, 7, 3, 3}, {{seeds[2], 63}});
    check_calls({1, 0}, {2, 4, 1, 99, 7, 5, 5}, {trace.begin(), trace.begin() + 2});
    check_calls({1, 0}, {2, 9, 0, 99, 7, 13, 9},
                {trace[0], trace[1], trace[2], trace[3], trace[4], {seeds[2], 5}});
    auto limited = all;
    --limited.max_posting_entries;
    check_calls({1, 0}, limited, {trace.begin(), trace.end() - 1});
    limited = all;
    --limited.max_coarse_addresses;
    check_calls({1, 0}, limited, {});
    limited = all;
    --limited.max_representatives;
    check_calls({1, 0}, limited, {});

    const Ordinals duplicate{0, 0}, out_of_domain{0, source.document_count};
    const std::array<r4::R4PostingView, 4> malformed{{{nullptr, 0}, {duplicate.data(), 1},
        {duplicate.data(), duplicate.size()}, {out_of_domain.data(), out_of_domain.size()}}};
    for(const auto view : malformed) {
        std::size_t calls = 0;
        bool refused = false;
        try {
            (void)staged.generate({1, 0}, all, [&](r4::R4PostingRef, std::size_t) {
                ++calls;
                return view;
            });
        } catch(const std::runtime_error&) { refused = true; }
        check(refused && calls == 1, "malformed staged posting escaped validation");
    }
}

void test() {
    const r4::ModernR4ReferenceRoute route(fixture());
    const r4::R4ReferenceLimits all{2, 7, 0, 99, 7, 12, 7};
    auto result = route.generate({1, 0}, all);
    // Hand-derived address heads: s0=(9,8), s1=(8,7), s2=(8,6).
    // Tie 8 means streams 0, 1, 2 in order. s1's score-8 posting is
    // entirely redundant, but its two entries still consume budget.
    check(result.status == Status::TargetReached &&
          result.candidates == Ordinals{0, 35, 32, 33, 34, 31, 1} && result.unique_accepted == 7 &&
          result.work[0].representatives == 3 && result.work[1].representatives == 2 &&
          result.work[2].representatives == 2 && result.work[0].opened_postings == 2 &&
          result.work[1].opened_postings == 2 && result.work[2].opened_postings == 1 &&
          result.work[0].posting_entries == 5 && result.work[1].posting_entries == 4 &&
          result.work[2].posting_entries == 3, "three-stream max-K16 fusion disagrees with the fixture oracle");
    for(const auto& seed_work : result.work) {
        check(seed_work.coarse_addresses == kAddresses && seed_work.refined_addresses == 2,
              "K1 or K16 work was not charged per seed");
    }

    // Crossing target 4 requires all three IDs in s0's second posting.
    const r4::R4ReferenceLimits crossing{2, 4, 1, 99, 7, 5, 5};
    result = route.generate({1, 0}, crossing);
    check(result.status == Status::TargetReached && result.overshoot == 1 &&
          result.candidates == Ordinals{0, 35, 32, 33, 34}, "whole-posting overshoot was trimmed");

    // A genuinely fresh direction picks seed 2 / row 31. No frozen query
    // shortlist, teacher result, or preselected addresses entered either call.
    result = route.generate({0, 1}, {2, 2, 1, 99, 7, 3, 3});
    check(result.status == Status::TargetReached && result.candidates == Ordinals{31, 33, 35} &&
          result.work[2].opened_postings == 1, "new query did not recompute the route");
    result = route.generate({1, 0}, {2, 9, 0, 99, 7, 13, 9});
    check(result.status == Status::StreamsExhausted && result.candidates == Ordinals{0, 35, 32, 33, 34, 31, 1, 2},
          "short search was confused with budget refusal");

    auto limited = all;
    --limited.max_coarse_addresses;
    result = route.generate({1, 0}, limited);
    refuse_route(result);
    check(result.work[0].coarse_addresses == 0, "coarse work began before reservation");
    limited = all;
    --limited.max_representatives;
    result = route.generate({1, 0}, limited);
    refuse_route(result);
    check(result.work[0].representatives == 0, "representative scoring began before reservation");
    limited = all;
    --limited.max_posting_entries;
    result = route.generate({1, 0}, limited);
    refuse_route(result);
    check(result.work[1].posting_entries == 2, "oversize posting began traversal");
    limited = crossing;
    --limited.max_overshoot;
    refuse_route(route.generate({1, 0}, limited));
    limited = crossing;
    --limited.max_candidates;
    result = route.generate({1, 0}, limited);
    refuse_route(result);
    check(result.unique_accepted == 4, "refusal did not retain the internal unique work counter");

    refuse_generation("seed", [](auto& bad) { std::swap(bad.seeds[0], bad.seeds[1]); });
    refuse_generation("shape", [](auto& bad) { bad.seeds[1].k1_aosoa32.pop_back(); });
    refuse_generation("extent", [](auto& bad) { bad.seeds[1].addresses[0].first_representative = 4; });
    refuse_generation("representative record", [](auto& bad) { bad.seeds[0].k16_records[0] = 255; });
    refuse_generation("duplicate", [](auto& bad) { bad.seeds[0].addresses[32].documents[1] = 0; });
    refuse_generation("missing", [](auto& bad) { bad.seeds[0].addresses[32].documents.pop_back(); });

    r4::R4ReferenceInput maximum{"full-K16-extent", 16, {}};
    for(std::size_t s = 0; s < maximum.seeds.size(); ++s) {
        auto& stream = maximum.seeds[s];
        stream.seed = r4::kModernR4SeedOrder[s];
        stream.supplied_model_id = "fixture-k16";
        stream.k1_dimension_scales = {1, 1};
        stream.k1_aosoa32.resize(64);
        stream.addresses.push_back({1, 0, 16, {}});
        for(std::uint32_t i = 0; i < 16; ++i) {
            const auto x = (s == 2 && i == 15) ? 25
                : i == 0 ? (s < 2 ? 20 - static_cast<int>(s) : -100) : static_cast<int>(i);
            representative(stream, x, 0);
            stream.addresses.front().documents.push_back(i);
        }
    }
    auto negative = maximum;
    const r4::ModernR4ReferenceRoute full_extent(std::move(maximum));
    result = full_extent.generate({1, 0}, {1, 15, 1, 3, 48, 16, 16});
    check(result.status == Status::TargetReached && result.candidates.size() == 16 &&
          result.work[0].representatives == 16 && result.work[1].representatives == 16 &&
          result.work[2].representatives == 16 && result.work[2].opened_postings == 1,
          "full K16 count or highest final representative did not govern cross-seed order");

    // The historical sentinel -1e30F is below neither all finite FP32 scores
    // nor the declared sidecar domain. These three streams deliberately score
    // below it, with seed 2 still the least-negative winner. A clamp to the
    // sentinel would make all heads tie and select seed 0 instead.
    set_negative_representatives(negative.seeds[0], 1.0e13F);
    set_negative_representatives(negative.seeds[1], 1.0e12F);
    set_negative_representatives(negative.seeds[2], 1.0e11F);
    const r4::ModernR4ReferenceRoute negative_scores(std::move(negative));
    result = negative_scores.generate({1.0e20F, 0.0F}, {1, 1, 15, 3, 48, 16, 16});
    check(result.status == Status::TargetReached && result.unique_accepted == 16 &&
          result.work[0].opened_postings == 0 && result.work[1].opened_postings == 0 &&
          result.work[2].opened_postings == 1,
          "finite negative K16 scores below the sentinel were not ordered by their true maximum");
}

} // namespace

int main() {
    try {
        test();
        test_staged();
    } catch(const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
