#include "Sha256.hpp"

#include <array>
#include <algorithm>

namespace agent_memory {
namespace {
constexpr std::array<std::uint32_t, 64> K{{
    0x428A2F98U,0x71374491U,0xB5C0FBCFU,0xE9B5DBA5U,0x3956C25BU,0x59F111F1U,0x923F82A4U,0xAB1C5ED5U,
    0xD807AA98U,0x12835B01U,0x243185BEU,0x550C7DC3U,0x72BE5D74U,0x80DEB1FEU,0x9BDC06A7U,0xC19BF174U,
    0xE49B69C1U,0xEFBE4786U,0x0FC19DC6U,0x240CA1CCU,0x2DE92C6FU,0x4A7484AAU,0x5CB0A9DCU,0x76F988DAU,
    0x983E5152U,0xA831C66DU,0xB00327C8U,0xBF597FC7U,0xC6E00BF3U,0xD5A79147U,0x06CA6351U,0x14292967U,
    0x27B70A85U,0x2E1B2138U,0x4D2C6DFCU,0x53380D13U,0x650A7354U,0x766A0ABBU,0x81C2C92EU,0x92722C85U,
    0xA2BFE8A1U,0xA81A664BU,0xC24B8B70U,0xC76C51A3U,0xD192E819U,0xD6990624U,0xF40E3585U,0x106AA070U,
    0x19A4C116U,0x1E376C08U,0x2748774CU,0x34B0BCB5U,0x391C0CB3U,0x4ED8AA4AU,0x5B9CCA4FU,0x682E6FF3U,
    0x748F82EEU,0x78A5636FU,0x84C87814U,0x8CC70208U,0x90BEFFFAU,0xA4506CEBU,0xBEF9A3F7U,0xC67178F2U
}};
constexpr std::uint32_t rotr(std::uint32_t x, unsigned n) { return (x >> n) | (x << (32U - n)); }
// Eight rotated argument calls avoid the per-round register-shuffle assignments.
// Unsigned arithmetic, schedule, constants and digest representation are unchanged.
inline void sha_round(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t& d,
    std::uint32_t e, std::uint32_t f, std::uint32_t g, std::uint32_t& h, std::uint32_t word) noexcept {
    const auto first = h + (rotr(e, 6U) ^ rotr(e, 11U) ^ rotr(e, 25U)) + ((e & f) ^ ((~e) & g)) + word;
    const auto second = (rotr(a, 2U) ^ rotr(a, 13U) ^ rotr(a, 22U)) + ((a & b) ^ (a & c) ^ (b & c));
    d += first;
    h = first + second;
}
}

Sha256Accumulator::Sha256Accumulator() noexcept
    : m_state{{0x6A09E667U, 0xBB67AE85U, 0x3C6EF372U, 0xA54FF53AU,
               0x510E527FU, 0x9B05688CU, 0x1F83D9ABU, 0x5BE0CD19U}} {}

void Sha256Accumulator::process_block(const std::uint8_t* block) noexcept {
    std::array<std::uint32_t, 64> w{};
    for(unsigned i = 0; i < 16U; ++i) {
        w[i] = (static_cast<std::uint32_t>(block[i * 4U]) << 24U) |
            (static_cast<std::uint32_t>(block[i * 4U + 1U]) << 16U) |
            (static_cast<std::uint32_t>(block[i * 4U + 2U]) << 8U) |
            static_cast<std::uint32_t>(block[i * 4U + 3U]);
    }
    for(unsigned i = 16U; i < 64U; ++i) {
        const auto s0 = rotr(w[i - 15U], 7U) ^ rotr(w[i - 15U], 18U) ^
            (w[i - 15U] >> 3U);
        const auto s1 = rotr(w[i - 2U], 17U) ^ rotr(w[i - 2U], 19U) ^
            (w[i - 2U] >> 10U);
        w[i] = w[i - 16U] + s0 + w[i - 7U] + s1;
    }
    auto a = m_state[0]; auto b = m_state[1]; auto c = m_state[2]; auto d = m_state[3];
    auto e = m_state[4]; auto f = m_state[5]; auto g = m_state[6]; auto h = m_state[7];
    for(unsigned i = 0; i < 64U; i += 8U) {
        sha_round(a, b, c, d, e, f, g, h, K[i] + w[i]);
        sha_round(h, a, b, c, d, e, f, g, K[i + 1U] + w[i + 1U]);
        sha_round(g, h, a, b, c, d, e, f, K[i + 2U] + w[i + 2U]);
        sha_round(f, g, h, a, b, c, d, e, K[i + 3U] + w[i + 3U]);
        sha_round(e, f, g, h, a, b, c, d, K[i + 4U] + w[i + 4U]);
        sha_round(d, e, f, g, h, a, b, c, K[i + 5U] + w[i + 5U]);
        sha_round(c, d, e, f, g, h, a, b, K[i + 6U] + w[i + 6U]);
        sha_round(b, c, d, e, f, g, h, a, K[i + 7U] + w[i + 7U]);
    }
    m_state[0] += a; m_state[1] += b; m_state[2] += c; m_state[3] += d;
    m_state[4] += e; m_state[5] += f; m_state[6] += g; m_state[7] += h;
}

void Sha256Accumulator::update(std::string_view bytes) noexcept {
    m_bit_count += static_cast<std::uint64_t>(bytes.size()) * 8U;
    std::size_t offset = 0;
    if(m_block_size != 0) {
        const auto copied = std::min<std::size_t>(64U - m_block_size, bytes.size());
        std::copy_n(bytes.data(), copied, m_block.data() + m_block_size);
        m_block_size += copied;
        offset += copied;
        if(m_block_size == 64U) {
            process_block(m_block.data());
            m_block_size = 0;
        }
    }
    while(offset + 64U <= bytes.size()) {
        process_block(reinterpret_cast<const std::uint8_t*>(bytes.data() + offset));
        offset += 64U;
    }
    if(offset < bytes.size()) {
        m_block_size = bytes.size() - offset;
        std::copy_n(bytes.data() + offset, m_block_size, m_block.data());
    }
}

std::array<std::uint8_t, 32> Sha256Accumulator::finish() const noexcept {
    auto copy = *this;
    copy.m_block[copy.m_block_size++] = 0x80U;
    if(copy.m_block_size > 56U) {
        std::fill(copy.m_block.begin() + copy.m_block_size, copy.m_block.end(),
                  static_cast<std::uint8_t>(0));
        copy.process_block(copy.m_block.data());
        copy.m_block_size = 0;
    }
    std::fill(copy.m_block.begin() + copy.m_block_size, copy.m_block.begin() + 56U,
              static_cast<std::uint8_t>(0));
    for(unsigned i = 0; i < 8U; ++i) {
        copy.m_block[56U + i] = static_cast<std::uint8_t>(
            copy.m_bit_count >> (56U - i * 8U));
    }
    copy.process_block(copy.m_block.data());
    std::array<std::uint8_t, 32> result{};
    for(unsigned i = 0; i < 8U; ++i) {
        result[i * 4U] = static_cast<std::uint8_t>(copy.m_state[i] >> 24U);
        result[i * 4U + 1U] = static_cast<std::uint8_t>(copy.m_state[i] >> 16U);
        result[i * 4U + 2U] = static_cast<std::uint8_t>(copy.m_state[i] >> 8U);
        result[i * 4U + 3U] = static_cast<std::uint8_t>(copy.m_state[i]);
    }
    return result;
}

std::array<std::uint8_t, 32> sha256(std::string_view input) noexcept {
    Sha256Accumulator accumulator;
    accumulator.update(input);
    return accumulator.finish();
}
} // namespace agent_memory
