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
} // namespace

int main() {
    try {
        test();
    } catch(const std::exception& e) {
        std::cerr << e.what() << '\n';
        return EXIT_FAILURE;
    }
}
