#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_COMPACT_GENERATION_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_COMPACT_GENERATION_INTERNAL_HPP_INCLUDED

#include <agent_memory/domain/ByteView.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mdbxc { class Transaction; }

namespace agent_memory {
class MdbxStorageContext;

namespace mdbx_detail {

using CompactDigest = std::array<std::uint8_t, 32>;

enum class CompactBlockFamily : std::uint8_t { Route = 1, Membership, CanonicalBinding, DocumentCode };

struct CompactBlockAddress final {
    CompactBlockFamily family;
    std::uint32_t ordinal;
};

struct CompactBlockLayout final {
    CompactDigest profile; // Digest of the caller's frozen space, model, route and codec contract.
    std::array<std::uint32_t, 4> block_counts;
};

struct CompactBlockRead final {
    std::uint64_t generation;
    std::vector<ByteBuffer> blocks;
};

// Experimental physical lifecycle only. Payload interpretation and current
// canonical/revision admission belong to the owning search operation.
class MdbxCompactGeneration final {
public:
    MdbxCompactGeneration(std::shared_ptr<MdbxStorageContext> context, std::string name);

    // Explicit creation and writes in a caller-owned transaction. Abort on
    // exceptions. A failed or interrupted build does not move the selector.
    void begin(const mdbxc::Transaction& write, std::uint64_t generation, const CompactBlockLayout& layout) const;
    void put(const mdbxc::Transaction& write, std::uint64_t generation, CompactBlockAddress address,
             ByteView payload) const;
    // expected_active is the generation the builder observed before staging;
    // nullopt explicitly requires that no generation has been published.
    void seal_and_activate(const mdbxc::Transaction& write, std::uint64_t generation,
                           std::optional<std::uint64_t> expected_active, std::size_t& bytes_remaining) const;

    // Requires an active read-only transaction; cannot export staged bytes.
    // No DBI creation or writer acquisition. The budget counts sealed metadata
    // and block record bytes, before copying or hashing them. Repeated addresses
    // are charged repeatedly. Return owned bytes, never MDBX-backed pointers.
    [[nodiscard]] std::optional<CompactBlockRead>
    read_active(const mdbxc::Transaction& read, const CompactDigest& expected_profile,
                const std::vector<CompactBlockAddress>& addresses, std::size_t& bytes_remaining) const;

private:
    std::shared_ptr<MdbxStorageContext> m_context;
    std::string m_name;
};

} // namespace mdbx_detail
} // namespace agent_memory

#endif
