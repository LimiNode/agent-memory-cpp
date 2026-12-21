#include "Thq4OrdinalHammingInternal.hpp"

#include "BinarySignature.hpp"
#include "Thq4IntervalAdcInternal.hpp"

#include <functional>
#include <limits>

#if (defined(__GNUC__) || defined(__clang__)) && (defined(__x86_64__) || defined(__i386__))
#include <immintrin.h>
#define AGENT_MEMORY_THQ4_AVX2 __attribute__((target("avx2"), noinline))
#elif defined(_MSC_VER) && defined(_M_X64) && !defined(_M_ARM64EC)
#include <intrin.h>
#include <immintrin.h>
#define AGENT_MEMORY_THQ4_AVX2 __declspec(noinline)
#endif

namespace agent_memory::detail {
namespace {

using Backend = Thq4HammingBackend;
using Adc = Thq4IntervalAdc;
static_assert(3 * Adc::max_dimensions <= std::numeric_limits<std::uint16_t>::max());

bool avx2_available() noexcept {
#if !defined(AGENT_MEMORY_THQ4_AVX2)
    return false;
#elif defined(_MSC_VER) && !defined(__clang__)
    // BinarySignature does not enable its GNU-targeted backend on MSVC.
    // Check OS support for saving XMM/YMM before entering AVX2 code.
    int cpu[4]{};
    __cpuid(cpu, 0);
    if(cpu[0] < 7) return false;
    __cpuidex(cpu, 1, 0);
    constexpr int required = (1 << 27) | (1 << 28);
    if((cpu[2] & required) != required || (_xgetbv(0) & 6) != 6) return false;
    __cpuidex(cpu, 7, 0);
    return (cpu[1] & (1 << 5)) != 0;
#else
    return hamming_distance_backend_supported(HammingDistanceBackend::Avx2Simd);
#endif
}

bool aliases(ByteView input, const std::vector<std::uint16_t>& output) noexcept {
    const std::less<const void*> before;
    return !output.empty() && input.size &&
           before(input.data, output.data() + output.size()) &&
           before(output.data(), input.data + input.size);
}

// Padding levels are canonical zero on both sides. A partial last byte
// can therefore be included in either the vector or the scalar loop.
unsigned scalar(const std::uint8_t* lhs, const std::uint8_t* rhs, std::size_t bytes) noexcept {
    unsigned sum = 0;
    for(std::size_t i = 0; i < 4 * bytes; ++i) {
        const auto a = thq4_packed_level(lhs, i);
        const auto b = thq4_packed_level(rhs, i);
        sum += a < b ? b - a : a - b;
    }
    return sum;
}

#ifdef AGENT_MEMORY_THQ4_AVX2
// Keep the complete AVX2 loop out of the baseline dispatcher. No global
// /arch:AVX2 or -mavx2; the query planes are shared across the batch.
AGENT_MEMORY_THQ4_AVX2 void avx2(ByteView query, const std::uint8_t* rows,
                                 std::vector<std::uint16_t>& out) noexcept {
    const auto blocks = query.size / 32;
    const auto tail = query.size % 32;
    const auto mask = _mm256_set1_epi8(3);
    __m256i levels[Adc::max_dimensions / 128][4];
    for(std::size_t i = 0; i < blocks; ++i) {
        const auto v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(query.data + 32 * i));
        levels[i][0] = _mm256_and_si256(v, mask);
        levels[i][1] = _mm256_and_si256(_mm256_srli_epi16(v, 2), mask);
        levels[i][2] = _mm256_and_si256(_mm256_srli_epi16(v, 4), mask);
        levels[i][3] = _mm256_and_si256(_mm256_srli_epi16(v, 6), mask);
    }
    for(auto& result : out) {
        auto total = _mm256_setzero_si256();
        for(std::size_t i = 0; i < blocks; ++i) {
            const auto v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(rows + 32 * i));
            const auto a = _mm256_sad_epu8(levels[i][0], _mm256_and_si256(v, mask));
            const auto b = _mm256_sad_epu8(levels[i][1], _mm256_and_si256(_mm256_srli_epi16(v, 2), mask));
            const auto c = _mm256_sad_epu8(levels[i][2], _mm256_and_si256(_mm256_srli_epi16(v, 4), mask));
            const auto d = _mm256_sad_epu8(levels[i][3], _mm256_and_si256(_mm256_srli_epi16(v, 6), mask));
            total = _mm256_add_epi64(total, _mm256_add_epi64(_mm256_add_epi64(a, b), _mm256_add_epi64(c, d)));
        }
        const auto half = _mm_add_epi64(_mm256_castsi256_si128(total), _mm256_extracti128_si256(total, 1));
        auto sum = static_cast<unsigned>(_mm_cvtsi128_si32(_mm_add_epi64(half, _mm_srli_si128(half, 8))));
        if(tail) sum += scalar(query.data + 32 * blocks, rows + 32 * blocks, tail);
        result = static_cast<std::uint16_t>(sum);
        rows += query.size;
    }
}
#endif

} // namespace

std::optional<Thq4HammingBackend> thq4_ordinal_hamming(
    ByteView query, ByteView rows, std::size_t dim, std::size_t budget,
    std::vector<std::uint16_t>& distances, std::optional<Backend> force) noexcept {
    const auto stride = Adc::ordinal_bytes(dim);
    if(!dim || dim > Adc::max_dimensions || !query.data || query.size != stride ||
       distances.size() > budget / stride || distances.size() * stride != rows.size ||
       (rows.size && !rows.data) || aliases(query, distances) || aliases(rows, distances)) {
        return std::nullopt;
    }
    static const bool supported = avx2_available();
    const auto backend = force.value_or(supported && stride >= 32 ? Backend::Avx2 : Backend::Scalar);
    if(backend != Backend::Scalar && !(backend == Backend::Avx2 && supported && stride >= 32)) {
        return std::nullopt;
    }
    const auto used = 2 * (dim % 4);
    if(used) {
        if(query.data[stride - 1] >> used) return std::nullopt;
        for(std::size_t offset = 0; offset < rows.size; offset += stride) {
            if(rows.data[offset + stride - 1] >> used) return std::nullopt;
        }
    }
#ifdef AGENT_MEMORY_THQ4_AVX2
    if(backend == Backend::Avx2) {
        avx2(query, rows.data, distances);
        return backend;
    }
#endif
    const auto* row = rows.data;
    for(auto& result : distances) {
        result = static_cast<std::uint16_t>(scalar(query.data, row, stride));
        row += stride;
    }
    return backend;
}

} // namespace agent_memory::detail
