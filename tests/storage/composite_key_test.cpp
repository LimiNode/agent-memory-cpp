#include <agent_memory/storage/CompositeKey.hpp>

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

    int fail(std::string_view message) {
        std::cerr << message << '\n';
        return 1;
    }

} // namespace

int main() {
    const agent_memory::CompositeKey key{
        agent_memory::CompositeKeyPart::unsigned_integer(42),
        agent_memory::CompositeKeyPart::signed_integer(-7),
        agent_memory::CompositeKeyPart::text("scope:alpha"),
        agent_memory::CompositeKeyPart::binary({0, 1, 2, 255})
    };

    const auto encoded = agent_memory::encode_composite_key(key);
    if(encoded != agent_memory::encode_composite_key(key)) {
        return fail("composite encoding must be deterministic");
    }

    const auto decoded = agent_memory::decode_composite_key(encoded);
    if(
        decoded.size() != 4
        || agent_memory::composite_key_unsigned_value(decoded[0]) != 42
        || agent_memory::composite_key_signed_value(decoded[1]) != -7
        || agent_memory::composite_key_text_value(decoded[2]) != "scope:alpha"
        || decoded[3].bytes != std::vector<std::uint8_t>({0, 1, 2, 255})
    ) {
        return fail("composite key must preserve every typed part exactly");
    }

    auto truncated = encoded;
    truncated.pop_back();
    try {
        static_cast<void>(agent_memory::decode_composite_key(truncated));
        return fail("truncated composite key must be rejected");
    } catch(const std::runtime_error&) {
    }

    try {
        static_cast<void>(agent_memory::encode_composite_key({}));
        return fail("empty composite key must be rejected");
    } catch(const std::invalid_argument&) {
    }

    try {
        static_cast<void>(agent_memory::composite_key_unsigned_value(decoded[2]));
        return fail("typed composite-key access must fail closed");
    } catch(const std::runtime_error&) {
    }

    return 0;
}
