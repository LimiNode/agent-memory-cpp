#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_BOUNDED_DESTINATION_READ_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_BOUNDED_DESTINATION_READ_INTERNAL_HPP_INCLUDED

#include "MdbxDerivedPublicationStore.hpp"
#include "MdbxKnowledgeUnitTypedStore.hpp"
#include "MdbxProjectionStore.hpp"

#if AGENT_MEMORY_HAS_MDBX
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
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
inline void require_destination_snapshot(const mdbxc::Transaction& transaction,
    const MdbxStorageContext& context) {
    if(!context.connection()->owns_active_transaction(transaction))
        throw std::invalid_argument("destination read requires the local MDBX environment");
    if(transaction.mode() != mdbxc::TransactionMode::READ_ONLY)
        throw std::invalid_argument("destination read requires an active read-only snapshot");
}

inline std::size_t destination_key_size(const std::string& key) noexcept { return key.size(); }
inline std::size_t destination_key_size(std::uint64_t key) noexcept { return sizeof(key); }

// Admit the physical row before entering the domain decoder. Only decoded,
// owned output may outlive the callback. A miss still consumes one probe/key.
template<class Table, class Key, class Visitor>
bool bounded_destination_value(const mdbxc::Transaction& transaction, const Table& table,
    const Key& key, std::size_t max_value_bytes, DestinationReadBudget& remaining, Visitor&& visit) {
    const auto key_bytes = destination_key_size(key);
    if(!remaining.records || key_bytes > remaining.bytes)
        throw std::runtime_error("destination key exceeds remaining read allowance");
    mdbxc::ReadBudget budget({key_bytes, std::min(max_value_bytes, remaining.output), 1, remaining.bytes, 1});
    const auto status = table.with_value_view(key, budget, [&](mdbxc::MappedBytes value) {
        remaining.consume(1, budget.usage().bytes, value.size);
        visit(std::string_view(value.size ? reinterpret_cast<const char*>(value.data) : "", value.size));
    }, transaction);
    if(status == mdbxc::ReadStatus::NotFound) {
        remaining.consume(1, key_bytes, 0);
        return false;
    }
    if(status != mdbxc::ReadStatus::Complete)
        throw std::runtime_error("destination lookup unavailable or exceeds read allowance");
    return true;
}

inline bool destination_id_matches(std::string_view value, std::uint64_t expected) noexcept {
    if(value.size() != sizeof(expected)) return false;
    std::uint64_t actual = 0;
    std::memcpy(&actual, value.data(), sizeof(actual));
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
