#pragma once
#ifndef AGENT_MEMORY_HEADER_STORAGE_COMPOSITE_KEY_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_STORAGE_COMPOSITE_KEY_HPP_INCLUDED

/// \file CompositeKey.hpp
/// \brief Application-owned canonical binary composite-key codec.

#include <cstdint>
#include <string>
#include <vector>

namespace agent_memory {

    /// \brief Stable wire kinds accepted by the composite-key codec.
    enum class CompositeKeyPartKind : std::uint8_t {
        UnsignedInteger = 1,
        SignedInteger = 2,
        Text = 3,
        Bytes = 4
    };

    /// \brief One typed part of an application storage key.
    struct CompositeKeyPart final {
        CompositeKeyPartKind kind = CompositeKeyPartKind::Bytes;
        std::vector<std::uint8_t> bytes;

        [[nodiscard]] static CompositeKeyPart unsigned_integer(std::uint64_t value);
        [[nodiscard]] static CompositeKeyPart signed_integer(std::int64_t value);
        [[nodiscard]] static CompositeKeyPart text(std::string value);
        [[nodiscard]] static CompositeKeyPart binary(std::vector<std::uint8_t> value);
    };

    /// \brief An ordered, typed application key with one to five parts.
    using CompositeKey = std::vector<CompositeKeyPart>;

    /// \brief Encodes a canonical, prefix-safe storage key.
    /// \details The format is versioned and length-delimited. It is suitable for
    /// exact and prefix lookups, but is not a general sortable range-key codec.
    [[nodiscard]] std::vector<std::uint8_t> encode_composite_key(
        const CompositeKey& key
    );

    /// \brief Decodes and validates a canonical storage key.
    /// \throws std::runtime_error when the bytes are malformed or unsupported.
    [[nodiscard]] CompositeKey decode_composite_key(
        const std::vector<std::uint8_t>& bytes
    );

    /// \brief Reads an unsigned-integer part emitted by this codec.
    /// \throws std::runtime_error when the part is not a canonical unsigned integer.
    [[nodiscard]] std::uint64_t composite_key_unsigned_value(
        const CompositeKeyPart& part
    );

    /// \brief Reads a signed-integer part emitted by this codec.
    /// \throws std::runtime_error when the part is not a canonical signed integer.
    [[nodiscard]] std::int64_t composite_key_signed_value(
        const CompositeKeyPart& part
    );

    /// \brief Reads a UTF-8 text part emitted by this codec.
    /// \throws std::runtime_error when the part is not a text part.
    [[nodiscard]] std::string composite_key_text_value(const CompositeKeyPart& part);

} // namespace agent_memory

#endif
