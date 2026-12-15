#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_BOUNDED_DESTINATION_READ_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_BOUNDED_DESTINATION_READ_INTERNAL_HPP_INCLUDED

#include "MdbxDerivedPublicationStore.hpp"
#include "MdbxKnowledgeUnitTypedStore.hpp"
#include "MdbxProjectionStore.hpp"

#if AGENT_MEMORY_HAS_MDBX
#include <mdbx_containers/common.hpp>

#include <cstddef>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace agent_memory::mdbx_detail {

/// Application read charges, not allocator or MDBX page-I/O accounting.
struct DestinationReadBudget final {
    std::size_t records;
    std::size_t bytes;
    std::size_t output;

    void consume(std::size_t visits, std::size_t decoded, std::size_t returned) {
        if(visits > records || decoded > bytes || returned > output)
            throw std::runtime_error("shared destination/source read budget exhausted");
        records -= visits;
        bytes -= decoded;
        output -= returned;
    }
};

/// A point reader may only borrow bytes from its own active read snapshot.
inline const MDBX_env* require_destination_snapshot(const mdbxc::Transaction& transaction,
    const MdbxStorageContext& context) {
    auto* handle = transaction.handle();
    const auto* env = context.connection()->env_handle();
    if(!handle || !env || mdbx_txn_env(handle) != env)
        throw std::invalid_argument("destination read requires the local MDBX environment");
    const auto flags = mdbx_txn_flags(handle);
    if(flags == MDBX_TXN_INVALID || (flags & MDBX_TXN_BLOCKED) != 0 || (flags & MDBX_TXN_RDONLY) == 0)
        throw std::invalid_argument("destination read requires an active read-only snapshot");
    return env;
}

/// Borrow only inside a verified transaction. Size-check before owning decode.
inline std::optional<std::string_view> bounded_destination_value(
    const mdbxc::Transaction& transaction, const std::string& table,
    std::string_view key, std::size_t max_value_bytes, DestinationReadBudget& remaining,
    MDBX_db_flags_t flags = MDBX_DB_DEFAULTS) {
    if(!remaining.records || key.size() > remaining.bytes)
        throw std::runtime_error("destination key exceeds remaining read allowance");
    MDBX_dbi db = 0;
    const auto opened = mdbx_dbi_open(transaction.handle(), table.c_str(), flags, &db);
    if(opened != MDBX_SUCCESS) throw std::runtime_error("destination table unavailable");
    MDBX_val input{}, value{};
    input.iov_base = const_cast<char*>(key.data());
    input.iov_len = key.size();
    const auto result = mdbx_get(transaction.handle(), db, &input, &value);
    if(result == MDBX_NOTFOUND) {
        remaining.consume(1, key.size(), 0);
        return std::nullopt;
    }
    if(result != MDBX_SUCCESS) throw std::runtime_error("destination lookup unavailable");
    if(value.iov_len > max_value_bytes || value.iov_len > remaining.bytes - key.size() ||
        value.iov_len > remaining.output)
        throw std::runtime_error("mapped destination value exceeds read allowance before copy");
    remaining.consume(1, key.size() + value.iov_len, value.iov_len);
    return std::string_view(value.iov_len ? static_cast<const char*>(value.iov_base) : "", value.iov_len);
}

inline std::string_view destination_numeric_key(const std::uint64_t& id) noexcept {
    return {reinterpret_cast<const char*>(&id), sizeof(id)};
}

inline bool destination_id_matches(std::optional<std::string_view> value, std::uint64_t expected) noexcept {
    if(!value || value->size() != sizeof(expected)) return false;
    std::uint64_t actual = 0;
    std::memcpy(&actual, value->data(), sizeof(actual));
    return actual == expected;
}

struct BoundedDestinationReadAccess final {
    [[nodiscard]] static std::optional<KnowledgeUnitEnvelope> unit(
        const MdbxKnowledgeUnitTypedStore&, KnowledgeUnitId, const mdbxc::Transaction&,
        DestinationReadBudget&);
    [[nodiscard]] static std::optional<SearchProjection> projection(
        const MdbxProjectionStore&, const ScopeId&, KnowledgeUnitId, ProjectionKind,
        std::uint64_t revision, const mdbxc::Transaction&, std::size_t max_value_bytes,
        DestinationReadBudget&);
    [[nodiscard]] static DerivedPublicationReadResult publication(
        const MdbxDerivedPublicationStore&, const ScopeId&, const std::string&,
        const mdbxc::Transaction&, DestinationReadBudget&);
};

} // namespace agent_memory::mdbx_detail
#endif
#endif
