#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_ARTIFACT_METADATA_READ_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_ARTIFACT_METADATA_READ_INTERNAL_HPP_INCLUDED

#include "MdbxArtifactCatalog.hpp"
#include "MdbxResourceArtifactBindingStore.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include <cstddef>
#include <optional>
#include <stdexcept>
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
                           ArtifactMetadataReadCharge& charge);

    [[nodiscard]] std::optional<std::string_view> find(
        const std::string& table_name, std::string_view key);

private:
    const mdbxc::Transaction& m_transaction;
    ArtifactMetadataReadLimits m_limits;
    ArtifactMetadataReadCharge& m_charge;
};

} // namespace agent_memory::mdbx_detail

#endif

#endif
