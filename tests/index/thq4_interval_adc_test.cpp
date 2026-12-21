#include <agent_memory/index/Thq4IntervalAdcInternal.hpp>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using agent_memory::ByteBuffer;
using agent_memory::ByteView;
using agent_memory::detail::Thq4IntervalAdc;

ByteView view(const ByteBuffer& code) { return {code.data(), code.size()}; }

void check(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

template<typename Work>
void rejects(Work work) {
    try { work(); } catch(const std::invalid_argument&) { return; }
    throw std::runtime_error("invalid THQ4 input was accepted");
}

void test() {
    const Thq4IntervalAdc scalar({{-1, 0, 1}});
    const float epsilon = std::nextafter(0.0F, 1.0F);
    check(scalar.encode({-1})[0] == 0 && scalar.encode({0})[0] == 1 &&
          scalar.encode({epsilon})[0] == 2 && scalar.encode({1})[0] == 2 &&
          scalar.encode({2})[0] == 3, "strict threshold equality changed");
    const std::array<unsigned, 4> thermometer{0, 1, 3, 7};
    for(unsigned a = 0; a < 4; ++a) {
        for(unsigned b = 0; b < 4; ++b) {
            const auto x = thermometer[a] ^ thermometer[b];
            const auto hamming = (x & 1U) + ((x >> 1U) & 1U) + ((x >> 2U) & 1U);
            const ByteBuffer left{static_cast<std::uint8_t>(a)};
            const ByteBuffer right{static_cast<std::uint8_t>(b)};
            check(Thq4IntervalAdc::ordinal_l1(view(left), view(right), 1) == hamming,
                  "ordinal L1 differs from unary thermometer Hamming");
        }
    }

    const Thq4IntervalAdc odd(std::vector<Thq4IntervalAdc::Thresholds>(5, {-1, 0, 1}));
    const auto code = odd.encode({-2, 0, 0.5F, 2, 0.5F});
    check(code == ByteBuffer({0xe4, 0x02}) && Thq4IntervalAdc::ordinal_bytes(384) == 96,
          "packed ordinal wire order or tail differs");
    // Independent wire input from Audit B CODE-306: ordinals 0,1,2,3,2
    // select squared costs 4,0,4,1,1. A fixed coordinate or LUT scores 22 or 5.
    const ByteBuffer mixed{0xe4, 0x02};
    check(Thq4IntervalAdc::score(odd.prepare({1, 0, 3, 0, -1}), view(mixed), 1, 2) ==
          std::vector<double>{10.0}, "mixed-coordinate ADC lost ordinal or table alignment");

    // Distinct thresholds, and a permutation that moves old dimension five
    // across the byte boundary. Expected costs are 4,4,4,9,16 in original order.
    const Thq4IntervalAdc varied({{-4, -2, 0}, {2, 4, 5}, {-2, 1, 2}, {3, 6, 8}, {-3, 0, 5}});
    const Thq4IntervalAdc permuted({{-3, 0, 5}, {2, 4, 5}, {-2, 1, 2}, {3, 6, 8}, {-4, -2, 0}});
    const ByteBuffer permuted_code{0xe6, 0x00};  // Ordinals 2,1,2,3,0.
    check(varied.encode({-4, 4, 2, 9, 5}) == mixed &&
          permuted.encode({5, 4, 2, 9, -4}) == permuted_code &&
          Thq4IntervalAdc::score(varied.prepare({-2, 0, 4, 5, 9}), view(mixed), 1, 2) ==
              std::vector<double>{37.0} &&
          Thq4IntervalAdc::score(permuted.prepare({9, 0, 4, 5, -2}), view(permuted_code), 1, 2) ==
              std::vector<double>{37.0}, "heterogeneous intervals or permuted byte boundary differ");
    // Independent interval oracle clamps the query coordinate to an interval
    // described by explicit end points, rather than building a lookup table.
    const double inf = (std::numeric_limits<double>::infinity)();
    const std::array<double, 5> borders{-inf, -1, 0, 1, inf};
    for(const float q : {-3.0F, -1.0F, 0.0F, 0.25F, 1.0F, 3.0F}) {
        const auto prepared = odd.prepare(std::vector<float>(5, q));
        ByteBuffer codes;
        std::vector<double> oracle;
        for(std::uint8_t i = 0; i < 4; ++i) {
            const auto row = odd.encode(std::vector<float>(5, static_cast<float>(i) - 1.0F));
            codes.insert(codes.end(), row.begin(), row.end());
            const double closest = std::clamp<double>(q, borders[i], borders[i + 1]);
            oracle.push_back(5.0 * (q - closest) * (q - closest));
        }
        check(Thq4IntervalAdc::score(prepared, view(codes), 4, codes.size()) == oracle,
              "interval ADC differs from independent clamped-distance oracle");
        check(!Thq4IntervalAdc::score(prepared, view(codes), 4, codes.size() - 1),
              "out-of-budget batch was admitted");
        codes.back() |= 0x80;
        check(!Thq4IntervalAdc::score(prepared, view(codes), 4, codes.size()) &&
              !Thq4IntervalAdc::score(prepared, {nullptr, codes.size()}, 4, codes.size()) &&
              !Thq4IntervalAdc::score(prepared, view(codes), 3, codes.size()),
              "malformed code was admitted or yielded a prefix");
    }
    const float bad = (std::numeric_limits<float>::infinity)();
    rejects([&] { static_cast<void>(scalar.prepare({bad})); });
    rejects([&] { static_cast<void>(odd.encode({1})); });
    rejects([&] { static_cast<void>(Thq4IntervalAdc({{0, -1, 1}})); });
    rejects([&] { static_cast<void>(Thq4IntervalAdc({{0, 1, bad}})); });
}

void test_limits() {
    using Adc = Thq4IntervalAdc;
    const auto nan = (std::numeric_limits<float>::quiet_NaN)();
    const auto big = (std::numeric_limits<float>::max)();
    const auto size = (std::numeric_limits<std::size_t>::max)();
    const Adc model({{-big, 0, big}});
    rejects([] { static_cast<void>(Adc({})); });
    rejects([] { static_cast<void>(Adc(std::vector<Adc::Thresholds>(Adc::max_dimensions + 1))); });
    rejects([&] { static_cast<void>(Adc({{-1, nan, 1}})); });
    rejects([&] { static_cast<void>(model.encode({nan})); });
    rejects([&] { static_cast<void>(model.prepare_bound({nan}, {})); });
    const ByteBuffer zero{0};
    const auto costs = model.prepare({big});
    const double span = 2.0 * big;
    check(Adc::score(costs, view(zero), 1, 1) == std::vector<double>{span * span},
          "finite binary32 endpoints lost binary64 range");
    const auto max_cost = (std::numeric_limits<double>::max)();
    check(!Adc::score({{0, 0, 0, nan}}, view(zero), 1, 1) &&
          !Adc::score({{0, -1, 0, 0}}, view(zero), 1, 1) &&
          !Adc::score({{max_cost}, {max_cost}}, view(zero), 1, 1),
          "invalid or overflowing cost table accepted");
    const ByteView oversized{zero.data(), size};
    check(!Adc::score(costs, oversized, size, size) &&
          !Adc::score_bound(model.prepare_bound({big}, {}), model.profile_id({}), oversized, size, size),
          "impossible result count reached allocation or row access");
}

void test_prepared_lifetime() {
    using Adc = Thq4IntervalAdc;
    Adc::Digest transform{};
    std::vector<float> query{2, -2};
    const auto prepared = Adc({{-1, 0, 1}, {-1, 0, 1}}).prepare_bound(query, transform);
    const auto id = Adc({{-1, 0, 1}, {-1, 0, 1}}).profile_id(transform);
    query.assign(2, 0);
    transform.back() = 1;
    const ByteBuffer rows{0x0c, 0x03, 0x00};
    const ByteBuffer reversed{0x00, 0x03, 0x0c};
    check(Adc::score_bound(prepared, id, view(rows), 3, 3) == std::vector<double>{18, 0, 9} &&
          Adc::score_bound(prepared, id, view(reversed), 3, 3) == std::vector<double>{9, 0, 18} &&
          Adc::score_bound(prepared, id, {}, 0, 0) == std::vector<double>{},
          "prepared costs or identity borrowed from the query, transform or model");
    for(const auto& foreign : {Adc({{-1, 0, 1}, {-1, 0, 1}}).profile_id(transform),
                               Adc({{-1, 0, 1}, {-1, 0, std::nextafter(1.0F, 2.0F)}}).profile_id({}),
                               Adc({{-1, 0, 1}}).profile_id({})}) {
        check(!Adc::score_bound(prepared, foreign, view(rows), 3, 3) &&
              !Adc::score_bound(prepared, foreign, {}, 0, 0),
              "same-width profile mismatch accepted");
    }
}

void test_bound() {
    test_prepared_lifetime();
    Thq4IntervalAdc::Digest transform{};
    transform[0] = 42;
    // Independent SHA-256 over the tagged bytes and LE <Ifff> (1,-1,0,1).
    const Thq4IntervalAdc::Digest golden{
        0xfb, 0xb5, 0x77, 0xfa, 0xcd, 0x23, 0x9b, 0x16, 0x4f, 0x21, 0x4c, 0x6c, 0xd3, 0xbe, 0x2f, 0x01,
        0xfa, 0x87, 0xca, 0xb5, 0xa9, 0xf6, 0xc8, 0xc7, 0x1f, 0x49, 0x81, 0x98, 0x9c, 0x60, 0x1f, 0xc2};
    check(Thq4IntervalAdc({{-1, 0, 1}}).profile_id(transform) == golden,
          "THQ profile identity wire bytes changed");
    auto other_transform = transform;
    other_transform[0] ^= 1U;
    for(const std::size_t dim : {1U, 4U, 5U, 7U, 384U}) {
        std::vector<Thq4IntervalAdc::Thresholds> thresholds;
        std::vector<float> query;
        for(std::size_t i = 0; i < dim; ++i) {
            const auto x = static_cast<float>(i % 7);
            thresholds.push_back({x - 3.125F, x + 0.1F, x + 1.25F});
            query.push_back(static_cast<float>(i % 9) * 0.31415927F);
        }
        const Thq4IntervalAdc model(thresholds);
        const auto id = model.profile_id(transform);
        check(id == Thq4IntervalAdc(thresholds).profile_id(transform), "profile identity is not stable");
        thresholds.front()[0] -= 1.0F;
        const Thq4IntervalAdc other_model(thresholds);
        const auto prepared = model.prepare_bound(query, transform);
        ByteBuffer codes;
        for(std::size_t row = 0; row < 17; ++row) {
            std::vector<float> input(dim);
            for(std::size_t i = 0; i < dim; ++i) input[i] = static_cast<float>((i + 3 * row) % 17) - 6.25F;
            const auto code = model.encode(input);
            codes.insert(codes.end(), code.begin(), code.end());
        }
        const auto expected = Thq4IntervalAdc::score(model.prepare(query), view(codes), 17, codes.size());
        check(expected && Thq4IntervalAdc::score_bound(prepared, id, view(codes), 17, codes.size()) == expected,
              "bound packed scan differs from scalar coordinate order");
        check(!Thq4IntervalAdc::score_bound(prepared, other_model.profile_id(transform), view(codes), 17, codes.size()) &&
              !Thq4IntervalAdc::score_bound(prepared, model.profile_id(other_transform), view(codes), 17, codes.size()) &&
              !Thq4IntervalAdc::score_bound(prepared, id, view(codes), 17, codes.size() - 1),
              "bound scan ignored model, thresholds or byte budget");
        if(dim % 4 != 0) {
            codes.back() |= 0x80;
            check(!Thq4IntervalAdc::score_bound(prepared, id, view(codes), 17, codes.size()),
                  "bound scan accepted nonzero tail padding");
        }
    }
}
} // namespace

int main() {
    try {
        test();
        test_limits();
        test_bound();
    } catch(const std::exception& e) {
        std::cerr << e.what() << '\n';
        return EXIT_FAILURE;
    }
}
