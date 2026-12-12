#include <agent_memory/index/ModernR4RouteInternal.hpp>
#include <agent_memory/index/SharedInt8ScoringInternal.hpp>
#include <agent_memory/index/Thq4IntervalAdcInternal.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <utility>

namespace {

namespace index = agent_memory::index_detail;
using agent_memory::ByteBuffer;
using agent_memory::ByteView;
using agent_memory::Embedding;
using agent_memory::KnowledgeUnitId;
using agent_memory::detail::Thq4IntervalAdc;
constexpr std::size_t kDimension = 3;

struct Original final {
    std::uint64_t id;
    std::array<int, kDimension> coordinates;
};

// Fixture evidence only, not the serving payload.
constexpr std::array<Original, 7> kOriginals{{
    {10, {1, 0, 0}}, {2, {1, 0, 0}}, {21, {0, 1, 0}}, {6, {7, 1, 0}},
    {7, {-1, 0, 0}}, {3, {0, 2, 0}}, {1, {1, 1, 0}}
}};

struct Codes final {
    KnowledgeUnitId unit;
    ByteBuffer int8;
    ByteBuffer thq;
};

struct ByteLimits final {
    std::size_t direct_int8, adc, filtered_int8;
};

struct Matched final {
    std::vector<index::SharedInt8Score> direct, filtered;
    ByteLimits read;
};

void check(bool valid, const char* message) {
    if(!valid) throw std::runtime_error(message);
}

std::vector<Codes> prepare_population(const Thq4IntervalAdc& model) {
    std::vector<Codes> population;
    for(const auto& original : kOriginals) {
        std::vector<float> coordinates;
        Codes codes{KnowledgeUnitId{original.id}, {}, {}};
        for(const auto value : original.coordinates) {
            coordinates.push_back(static_cast<float>(value));
            // These integer inputs have exact reconstructed cosine at scale 1.
            codes.int8.push_back(static_cast<std::uint8_t>(value));
        }
        codes.thq = model.encode(coordinates);
        population.push_back(std::move(codes));
    }
    return population;
}

index::ModernR4ReferenceRoute route_fixture() {
    index::R4ReferenceInput input{
        "synthetic-compact-matched-axes-v1", static_cast<std::uint32_t>(kOriginals.size()), {}};
    using Postings = std::array<std::vector<std::uint32_t>, 2>;
    const std::array<Postings, 3> postings{{
        {{{0, 3, 6}, {1, 2, 4, 5}}}, {{{2, 3, 5}, {0, 1, 4, 6}}}, {{{1, 3, 4}, {0, 2, 5, 6}}}
    }};
    for(std::size_t s = 0; s < input.seeds.size(); ++s) {
        auto& stream = input.seeds[s];
        stream.seed = index::kModernR4SeedOrder[s];
        stream.supplied_model_id = "compact-axes-fixture-" + std::to_string(stream.seed);
        stream.k1_dimension_scales.assign(kDimension, 1.0F);
        stream.k1_aosoa32.resize(32 * kDimension);
        stream.k1_aosoa32[0] = 4;
        stream.k1_aosoa32[32 + 1] = 4;
        // Historical K16 record shape: shifted u8 coordinates, then FP32 LE scale.
        stream.k16_records = {131, 127, 127, 0, 0, 128, 63, 127, 131, 127, 0, 0, 128, 63};
        stream.addresses = {{2, 0, 1, postings[s][0]}, {7, 1, 1, postings[s][1]}};
    }
    return index::ModernR4ReferenceRoute(std::move(input));
}

std::optional<Matched> compose(
    const index::R4ReferenceResult& routed, const std::vector<Codes>& population,
    const Embedding& query, const Thq4IntervalAdc& model, std::size_t prefilter_k,
    std::size_t final_k, ByteLimits limits
) {
    const auto dim = query.values.size();
    const auto n = routed.candidates.size();
    if(routed.status == index::R4ReferenceStatus::BudgetExceeded ||
       dim == 0 || dim != model.dimensions() || prefilter_k == 0 || final_k == 0 || n == 0) return std::nullopt;
    const auto stride = Thq4IntervalAdc::ordinal_bytes(dim);
    const auto shortlist_size = std::min(prefilter_k, n);
    if(n > limits.direct_int8 / dim || n > limits.adc / stride ||
       shortlist_size > limits.filtered_int8 / dim) return std::nullopt;

    // Both arms consume exactly this single generation-relative routing result.
    std::vector<index::SharedInt8Row> rows;
    ByteBuffer packed;
    rows.reserve(n);
    packed.reserve(n * stride);
    for(const auto ordinal : routed.candidates) {
        if(ordinal >= population.size()) return std::nullopt;
        const auto& row = population[ordinal];
        if(row.thq.size() != stride) return std::nullopt;
        rows.push_back({row.unit, {row.int8.data(), row.int8.size()}});
        packed.insert(packed.end(), row.thq.begin(), row.thq.end());
    }
    auto scores = Thq4IntervalAdc::score(model.prepare(query.values), {packed.data(), packed.size()}, n, limits.adc);
    if(!scores) return std::nullopt;
    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::partial_sort(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(shortlist_size), order.end(),
        [&](std::size_t lhs, std::size_t rhs) {
            if((*scores)[lhs] != (*scores)[rhs]) return (*scores)[lhs] < (*scores)[rhs];
            return rows[lhs].unit < rows[rhs].unit;
        });
    std::vector<index::SharedInt8Row> shortlisted;
    shortlisted.reserve(shortlist_size);
    for(std::size_t i = 0; i < shortlist_size; ++i) shortlisted.push_back(rows[order[i]]);

    auto direct = index::rank_shared_int8(query, rows, final_k, limits.direct_int8);
    auto filtered = index::rank_shared_int8(query, shortlisted, final_k, limits.filtered_int8);
    if(!direct || !filtered) return std::nullopt;
    return Matched{std::move(*direct), std::move(*filtered), {n * dim, packed.size(), shortlist_size * dim}};
}

// Independent exhaustive reference on original coordinates, not on the
// selected route, INT8 payload, ADC lookup table or either final result.
std::vector<std::uint64_t> exact_order(const Embedding& query) {
    std::vector<std::pair<long double, std::uint64_t>> all;
    for(const auto& doc : kOriginals) {
        const auto q = std::hypot(static_cast<long double>(query.values[0]), query.values[1], query.values[2]);
        const auto d = std::hypot(static_cast<long double>(doc.coordinates[0]), doc.coordinates[1],
                                  doc.coordinates[2]);
        long double score = 0.0;
        for(std::size_t i = 0; i < kDimension; ++i) score += (query.values[i] / q) * (doc.coordinates[i] / d);
        all.emplace_back(-score, doc.id);
    }
    std::sort(all.begin(), all.end());
    std::vector<std::uint64_t> ids;
    for(const auto& row : all) ids.push_back(row.second);
    return ids;
}

void test() {
    using Status = index::R4ReferenceStatus;
    const Thq4IntervalAdc model(std::vector<Thq4IntervalAdc::Thresholds>(kDimension, {-0.5F, 0.0F, 0.5F}));
    const auto population = prepare_population(model);
    const auto route = route_fixture();
    constexpr auto n = kOriginals.size();
    const index::R4ReferenceLimits route_limits{2, n, 0, 6, 6, 3 * n, n};
    const ByteLimits all{n * kDimension, n, n * kDimension};
    for(const auto& control : std::array<Embedding, 3>{{{{1, 0, 0}}, {{0, 1, 0}}, {{7, 1, 0}}}}) {
        const auto routed = route.generate(control.values, route_limits);
        auto coverage = routed.candidates;
        std::sort(coverage.begin(), coverage.end());
        check(routed.status == Status::TargetReached && coverage == std::vector<std::uint32_t>{0, 1, 2, 3, 4, 5, 6},
              "both arms require the same full fixture population");
        const auto exact = exact_order(control);
        const auto full = compose(routed, population, control, model, n, n, all);
        check(full && full->direct.size() == n && full->filtered.size() == n,
              "keep-all composition returned an incomplete order");
        for(std::size_t i = 0; i < n; ++i) {
            check(full->direct[i].unit.value() == exact[i] && full->direct[i].unit == full->filtered[i].unit &&
                  full->direct[i].score == full->filtered[i].score,
                  "keep-all ADC changed the shared final scorer or independent exact order");
        }
        const auto filtered = compose(routed, population, control, model, 1, 1, {n * kDimension, n, kDimension});
        check(filtered && filtered->direct.size() == 1 && filtered->filtered.size() == 1 &&
              filtered->direct.front().unit.value() == exact.front() &&
              filtered->read.direct_int8 == n * kDimension && filtered->read.adc == n &&
              filtered->read.filtered_int8 == kDimension, "incorrect matched top-one evidence");
        const bool loss = control.values[0] == 7;
        check(loss ? (filtered->direct.front().unit.value() == 6 && filtered->filtered.front().unit.value() == 1)
                   : (filtered->direct.front().unit == filtered->filtered.front().unit),
              "ADC recall changes must stay visible (including equal ADC bins)");
    }

    const Embedding query{{1, 0, 0}};
    auto routed = route.generate(query.values, route_limits);
    for(const auto& small : {ByteLimits{n * kDimension - 1, n, kDimension},
                            ByteLimits{n * kDimension, n - 1, kDimension},
                            ByteLimits{n * kDimension, n, kDimension - 1}}) {
        check(!compose(routed, population, query, model, 1, 1, small), "budget refusal leaked one arm");
    }
    auto corrupted = population;
    corrupted.back().thq.back() |= 0xc0U; // D=3 has two zero padding bits.
    check(!compose(routed, corrupted, query, model, 1, 1, all), "malformed ADC tail returned a result");
    corrupted = population;
    corrupted.back().int8.clear();
    check(!compose(routed, corrupted, query, model, 1, 1, all), "missing INT8 code returned a result");
    routed.candidates.back() = static_cast<std::uint32_t>(n);
    check(!compose(routed, population, query, model, 1, 1, all), "out-of-generation ordinal returned a result");
    auto limited = route_limits;
    limited.max_posting_entries = 0;
    check(!compose(route.generate(query.values, limited), population, query, model, 1, 1, all),
          "scoring was attempted after the router refused");
}

} // namespace

int main() try {
    test();
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
