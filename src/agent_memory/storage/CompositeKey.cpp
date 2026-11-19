#include "CompositeKey.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

namespace agent_memory {

    namespace {

        constexpr std::array<std::uint8_t, 5> CODEC_MAGIC{{'A', 'M', 'C', 'K', 1}};
        constexpr std::size_t MAX_PARTS = 5;

        void append_uint32(std::vector<std::uint8_t>& output, std::uint32_t value) {
            for(int shift = 24; shift >= 0; shift -= 8) {
                output.push_back(static_cast<std::uint8_t>(value >> shift));
            }
        }

        void append_uint64(std::vector<std::uint8_t>& output, std::uint64_t value) {
            for(int shift = 56; shift >= 0; shift -= 8) {
                output.push_back(static_cast<std::uint8_t>(value >> shift));
            }
        }

        std::uint32_t read_uint32(const std::vector<std::uint8_t>& bytes, std::size_t& offset) {
            if(bytes.size() - offset < 4) {
                throw std::runtime_error("Composite key is truncated before part length");
            }

            std::uint32_t value = 0;
            for(std::size_t index = 0; index < 4; ++index) {
                value = static_cast<std::uint32_t>(value << 8)
                    | bytes[offset++];
            }
            return value;
        }

        std::uint64_t read_uint64(const std::vector<std::uint8_t>& bytes) {
            if(bytes.size() != 8) {
                throw std::runtime_error("Composite integer part must contain exactly eight bytes");
            }

            std::uint64_t value = 0;
            for(const auto byte : bytes) {
                value = static_cast<std::uint64_t>(value << 8) | byte;
            }
            return value;
        }

        bool is_valid_part_kind(CompositeKeyPartKind kind) noexcept {
            switch(kind) {
            case CompositeKeyPartKind::UnsignedInteger:
            case CompositeKeyPartKind::SignedInteger:
            case CompositeKeyPartKind::Text:
            case CompositeKeyPartKind::Bytes:
                return true;
            }
            return false;
        }

        void validate_part(const CompositeKeyPart& part) {
            if(!is_valid_part_kind(part.kind)) {
                throw std::invalid_argument("Composite key contains an unknown part kind");
            }
            if(
                (part.kind == CompositeKeyPartKind::UnsignedInteger
                    || part.kind == CompositeKeyPartKind::SignedInteger)
                && part.bytes.size() != 8
            ) {
                throw std::invalid_argument("Composite integer parts must contain exactly eight bytes");
            }
            if(part.bytes.size() > std::numeric_limits<std::uint32_t>::max()) {
                throw std::length_error("Composite key part exceeds the canonical size limit");
            }
        }

    } // namespace

    CompositeKeyPart CompositeKeyPart::unsigned_integer(std::uint64_t value) {
        CompositeKeyPart part;
        part.kind = CompositeKeyPartKind::UnsignedInteger;
        append_uint64(part.bytes, value);
        return part;
    }

    CompositeKeyPart CompositeKeyPart::signed_integer(std::int64_t value) {
        CompositeKeyPart part;
        part.kind = CompositeKeyPartKind::SignedInteger;
        std::uint64_t bits = 0;
        static_assert(sizeof(bits) == sizeof(value), "64-bit integer sizes must match");
        std::memcpy(&bits, &value, sizeof(bits));
        append_uint64(part.bytes, bits ^ (std::uint64_t{1} << 63));
        return part;
    }

    CompositeKeyPart CompositeKeyPart::text(std::string value) {
        CompositeKeyPart part;
        part.kind = CompositeKeyPartKind::Text;
        part.bytes.assign(value.begin(), value.end());
        return part;
    }

    CompositeKeyPart CompositeKeyPart::binary(std::vector<std::uint8_t> value) {
        CompositeKeyPart part;
        part.kind = CompositeKeyPartKind::Bytes;
        part.bytes = std::move(value);
        return part;
    }

    std::vector<std::uint8_t> encode_composite_key(const CompositeKey& key) {
        if(key.empty() || key.size() > MAX_PARTS) {
            throw std::invalid_argument("Canonical composite keys require one to five parts");
        }

        std::vector<std::uint8_t> encoded;
        encoded.reserve(CODEC_MAGIC.size() + key.size() * 5);
        encoded.insert(encoded.end(), CODEC_MAGIC.begin(), CODEC_MAGIC.end());
        for(const auto& part : key) {
            validate_part(part);
            encoded.push_back(static_cast<std::uint8_t>(part.kind));
            append_uint32(encoded, static_cast<std::uint32_t>(part.bytes.size()));
            encoded.insert(encoded.end(), part.bytes.begin(), part.bytes.end());
        }
        return encoded;
    }

    CompositeKey decode_composite_key(const std::vector<std::uint8_t>& bytes) {
        if(bytes.size() < CODEC_MAGIC.size() || !std::equal(
            CODEC_MAGIC.begin(), CODEC_MAGIC.end(), bytes.begin()
        )) {
            throw std::runtime_error("Unsupported canonical composite-key format");
        }

        CompositeKey result;
        std::size_t offset = CODEC_MAGIC.size();
        while(offset < bytes.size()) {
            if(result.size() == MAX_PARTS) {
                throw std::runtime_error("Composite key contains more than five parts");
            }

            const auto kind = static_cast<CompositeKeyPartKind>(bytes[offset++]);
            if(!is_valid_part_kind(kind)) {
                throw std::runtime_error("Composite key contains an unknown part kind");
            }
            const auto length = static_cast<std::size_t>(read_uint32(bytes, offset));
            if(length > bytes.size() - offset) {
                throw std::runtime_error("Composite key part exceeds the available data");
            }

            CompositeKeyPart part;
            part.kind = kind;
            part.bytes.insert(
                part.bytes.end(), bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                bytes.begin() + static_cast<std::ptrdiff_t>(offset + length)
            );
            offset += length;
            validate_part(part);
            result.push_back(std::move(part));
        }

        if(result.empty()) {
            throw std::runtime_error("Composite key must contain at least one part");
        }
        return result;
    }

    std::uint64_t composite_key_unsigned_value(const CompositeKeyPart& part) {
        if(part.kind != CompositeKeyPartKind::UnsignedInteger) {
            throw std::runtime_error("Composite key part is not an unsigned integer");
        }
        return read_uint64(part.bytes);
    }

    std::int64_t composite_key_signed_value(const CompositeKeyPart& part) {
        if(part.kind != CompositeKeyPartKind::SignedInteger) {
            throw std::runtime_error("Composite key part is not a signed integer");
        }

        const auto bits = read_uint64(part.bytes) ^ (std::uint64_t{1} << 63);
        std::int64_t value = 0;
        static_assert(sizeof(bits) == sizeof(value), "64-bit integer sizes must match");
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }

    std::string composite_key_text_value(const CompositeKeyPart& part) {
        if(part.kind != CompositeKeyPartKind::Text) {
            throw std::runtime_error("Composite key part is not text");
        }
        return std::string(part.bytes.begin(), part.bytes.end());
    }

} // namespace agent_memory
