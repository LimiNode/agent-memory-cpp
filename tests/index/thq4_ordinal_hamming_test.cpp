#include <agent_memory/index/Thq4OrdinalHammingInternal.hpp>

#include <agent_memory/index/BinarySignature.hpp>
#include <agent_memory/index/Thq4IntervalAdcInternal.hpp>

#include <cstdlib>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>

namespace {
using namespace agent_memory;
using Adc = detail::Thq4IntervalAdc;
using Backend = detail::Thq4HammingBackend;
using detail::thq4_ordinal_hamming;
using Output = std::vector<std::uint16_t>;

void check(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

ByteView view(const ByteBuffer& code) { return {code.data(), code.size()}; }

BinarySignature thermometer(ByteView code, std::size_t dim) {
    BinarySignature result(3 * dim);
    for(std::size_t i = 0; i < dim; ++i) {
        const auto level = detail::thq4_packed_level(code.data, i);
        for(unsigned j = 0; j < level; ++j) result.set_bit(3 * i + j);
    }
    return result;
}

bool compare(ByteView query, ByteView codes, std::size_t dim) {
    const auto stride = query.size;
    const auto count = codes.size / stride;
    Output automatic(count), scalar(count), forced(count);
    const auto backend = thq4_ordinal_hamming(query, codes, dim, codes.size, automatic);
    check(backend.has_value(), "valid automatic batch rejected");
    check(thq4_ordinal_hamming(query, codes, dim, codes.size, scalar, Backend::Scalar) ==
          Backend::Scalar && scalar == automatic, "scalar mismatch");
    const auto simd = thq4_ordinal_hamming(query, codes, dim, codes.size, forced, Backend::Avx2);
    check((backend == Backend::Avx2) == simd.has_value(), "inconsistent runtime dispatch");
    if(simd) check(stride >= 32 && simd == Backend::Avx2 && forced == scalar, "SIMD mismatch");
    const auto unary = thermometer(query, dim);
    for(std::size_t i = 0; i < count; ++i) {
        const ByteView code{codes.data + i * stride, stride};
        check(Adc::ordinal_l1(query, code, dim) == automatic[i] &&
              hamming_distance(unary, thermometer(code, dim)) == automatic[i], "oracle mismatch");
    }
    return simd.has_value();
}

void pairs() {
    // All byte pairs across every SIMD plane, including 1 vs 2 (not XOR).
    ByteBuffer codes(32 * 256);
    for(std::size_t i = 0; i < codes.size(); ++i) codes[i] = static_cast<std::uint8_t>(i / 32);
    for(unsigned a = 0; a < 256; ++a) {
        compare(view(ByteBuffer(32, static_cast<std::uint8_t>(a))), view(codes), 128);
    }
}

void dimensions() {
    std::mt19937 rng(20261221);
    bool wide = false;
    for(const std::size_t d : {1, 2, 3, 4, 5, 63, 64, 124, 125, 126, 127, 128, 129, 255,
                               256, 257, 383, 384, 385, 768, 1024, 1536, 4095, 4096}) {
        Adc model(std::vector<Adc::Thresholds>(d, {-1, 0, 1}));
        std::vector<float> values(d, -1.0F);
        ByteBuffer codes{0};
        auto append = [&] {
            auto bytes = model.encode(values);
            codes.insert(codes.end(), bytes.begin(), bytes.end());
        };
        append();
        std::fill(values.begin(), values.end(), 2.0F);
        append();
        for(unsigned row = 0; row < 31; ++row) {
            for(auto& x : values) x = static_cast<float>(rng() % 4) - 1.0F;
            append();
        }
        const auto width = Adc::ordinal_bytes(d);
        const ByteView rows{codes.data() + 1, codes.size() - 1};
        const auto used = compare({rows.data, width}, rows, d);
        if(d == 125) wide = used;
        check(used == (width >= 32 && wide), "backend width mismatch");
        compare({rows.data + 2 * width, width}, rows, d);
    }
    std::cout << "wide dispatch: " << (wide ? "AVX2" : "scalar") << '\n';
}

void malformed() {
    ByteBuffer q(33, 1), docs(66, 0);
    Output output{9, 8};
    auto reject = [&](ByteView query, ByteView rows, std::size_t dim, std::size_t max,
                      std::optional<Backend> backend = std::nullopt) {
        check(!thq4_ordinal_hamming(query, rows, dim, max, output, backend) &&
              output == Output{9, 8}, "invalid or partial result");
    };
    reject(view(q), view(docs), 0, 66);
    reject(view(q), view(docs), 4097, 66);
    reject(view(q), view(docs), std::numeric_limits<std::size_t>::max(), 66);
    reject(view(q), view(docs), 129, 65);
    reject({nullptr, 33}, view(docs), 129, 66);
    reject(view(q), {nullptr, 66}, 129, 66);
    reject({q.data(), 32}, view(docs), 129, 66);
    reject(view(q), {docs.data(), 65}, 129, 66);
    reject(view(q), {docs.data(), std::numeric_limits<std::size_t>::max()}, 129, 66);
    reject(view(q), view(docs), 129, 66, static_cast<Backend>(99));
    reject({q.data(), 1}, {docs.data(), 2}, 4, 2, Backend::Avx2);
    const auto* alias = reinterpret_cast<const std::uint8_t*>(output.data());
    reject({alias, 1}, {docs.data(), 2}, 4, 2);
    reject({q.data(), 1}, {alias, 2}, 4, 2);
    docs.back() = 4;
    reject(view(q), view(docs), 129, 66);
    docs.back() = 0;
    q.back() = 4;
    reject(view(q), view(docs), 129, 66);
    q.back() = 1;
    Output empty;
    check(thq4_ordinal_hamming(view(q), {}, 129, 0, empty).has_value(), "empty scan failed");
}
} // namespace

int main() {
    try {
        pairs();
        dimensions();
        malformed();
        return EXIT_SUCCESS;
    } catch(const std::exception& e) {
        std::cerr << e.what() << '\n';
        return EXIT_FAILURE;
    }
}
