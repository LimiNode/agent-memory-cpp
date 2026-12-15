#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_ARTIFACT_METADATA_READ_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_ARTIFACT_METADATA_READ_INTERNAL_HPP_INCLUDED

#include "MdbxArtifactCatalog.hpp"
#include "MdbxResourceArtifactBindingStore.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include <mdbx_containers/common.hpp>

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace agent_memory::mdbx_detail {

inline constexpr std::size_t kMaxArtifactMetadataValueBytes = 64U * 1024U;
inline constexpr std::size_t kMaxArtifactMetadataReadBytes = 256U * 1024U;

struct ArtifactMetadataReadLimits final {
    std::size_t max_value_bytes = kMaxArtifactMetadataValueBytes;
    std::size_t max_total_bytes = kMaxArtifactMetadataReadBytes;
};

enum class ArtifactMetadataReadStatus {
    Found,
    Missing,
    Malformed,
    Incompatible,
    BudgetExceeded,
    Unavailable
};

struct ArtifactMetadataReadCharge final {
    // Key bytes including missing lookups, plus accepted mapped value bytes.
    std::size_t bytes = 0;
    std::size_t values = 0;
};

template<class Value>
struct ArtifactMetadataReadResult final {
    ArtifactMetadataReadStatus status = ArtifactMetadataReadStatus::Unavailable;
    std::optional<Value> record;
    ArtifactMetadataReadCharge charge;
};

// Both readers use the active same-environment read-only transaction without
// opening or pinning another. No borrowed view, CAS proof or access decision
// escapes. In particular a Found catalog result can have an unfinished receipt.
struct TypedArtifactJoinReadAccess final {
    [[nodiscard]] static bool matches_namespace(
        const MdbxResourceArtifactBindingStore& store, std::string_view physical_prefix,
        const mdbxc::Transaction& transaction);
    [[nodiscard]] static ArtifactMetadataReadResult<ResourceArtifactBinding> find(
        const MdbxResourceArtifactBindingStore& store,
        const ResourceRevisionRef& revision,
        const mdbxc::Transaction& transaction,
        ArtifactMetadataReadLimits limits = {});
};

struct ArtifactCatalogReadAccess final {
    [[nodiscard]] static bool matches_namespace(
        const MdbxArtifactCatalog& store, std::string_view physical_prefix,
        const mdbxc::Transaction& transaction);
    [[nodiscard]] static ArtifactMetadataReadResult<ArtifactCatalogRecord> find(
        const MdbxArtifactCatalog& store,
        const ArtifactBindingId& binding_id,
        const mdbxc::Transaction& transaction,
        ArtifactMetadataReadLimits limits = {});
};

// Shared, local mapped-value lookup for the two metadata readers above.
class ArtifactMetadataReadFailure final : public std::runtime_error {
public:
    ArtifactMetadataReadFailure(ArtifactMetadataReadStatus value, const char* message)
        : std::runtime_error(message), status(value) {}

    ArtifactMetadataReadStatus status;
};

class ArtifactMetadataReader final {
public:
    [[nodiscard]] static bool matches_read_snapshot(
        const MdbxStorageContext& context, const mdbxc::Transaction& transaction);
    ArtifactMetadataReader(const MdbxStorageContext& context,
                           const mdbxc::Transaction& transaction,
                           ArtifactMetadataReadLimits limits,
                           ArtifactMetadataReadCharge& charge,
                           std::size_t max_key_bytes);

    // The visitor must decode or compare synchronously, without a nested
    // table operation. Only owned results leave the callback.
    template<class Table, class Visitor>
    [[nodiscard]] bool visit(const Table& table, const std::string& key, Visitor&& visitor) {
        if(!m_transaction.is_active(m_activation))
            throw ArtifactMetadataReadFailure(ArtifactMetadataReadStatus::Unavailable,
                                              "expired artifact metadata snapshot");
        const auto room = m_limits.max_total_bytes - m_charge.bytes;
        if(key.size() > room)
            throw ArtifactMetadataReadFailure(ArtifactMetadataReadStatus::BudgetExceeded,
                                              "artifact metadata key budget exceeded");
        m_charge.bytes += key.size();
        if(key.size() > m_max_key_bytes)
            throw ArtifactMetadataReadFailure(ArtifactMetadataReadStatus::Malformed,
                                              "artifact metadata key too large for this environment");
        mdbxc::ReadBudget budget({key.size(), m_limits.max_value_bytes, 1, room, 1});
        const auto status = table.with_value_view(key, budget, [&](mdbxc::MappedBytes value) {
            m_charge.bytes += value.size;
            ++m_charge.values;
            visitor(std::string_view(value.size ? reinterpret_cast<const char*>(value.data) : "", value.size));
        }, m_transaction);
        if(status == mdbxc::ReadStatus::NotFound) return false;
        if(status == mdbxc::ReadStatus::Complete) return true;
        if(status == mdbxc::ReadStatus::LimitExceeded)
            throw ArtifactMetadataReadFailure(ArtifactMetadataReadStatus::BudgetExceeded,
                                              "artifact metadata value budget exceeded");
        throw ArtifactMetadataReadFailure(status == mdbxc::ReadStatus::IncompatibleTable
            ? ArtifactMetadataReadStatus::Incompatible : ArtifactMetadataReadStatus::Unavailable,
            "artifact metadata lookup refused");
    }

private:
    const mdbxc::Transaction& m_transaction;
    mdbxc::TransactionActivationId m_activation;
    std::size_t m_max_key_bytes;
    ArtifactMetadataReadLimits m_limits;
    ArtifactMetadataReadCharge& m_charge;
};

} // namespace agent_memory::mdbx_detail

#endif

#endif
