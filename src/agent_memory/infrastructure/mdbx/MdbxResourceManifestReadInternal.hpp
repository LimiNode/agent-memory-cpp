#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_RESOURCE_MANIFEST_READ_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_RESOURCE_MANIFEST_READ_INTERNAL_HPP_INCLUDED

#include "MdbxResourceManifestStorage.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include <cstddef>
#include <string_view>

namespace agent_memory::mdbx_detail {

struct ResourceManifestReadAccess final {
    [[nodiscard]] static bool matches_namespace(
        const MdbxResourceManifestStorage& store, const MdbxStorageContext& context,
        std::string_view table_prefix) noexcept;

    // Both limits are literal. The record limit applies to the combined
    // published and pending-reclaim lists before cross-record validation.
    [[nodiscard]] static std::optional<ResourceManifest> find_bounded(
        const MdbxResourceManifestStorage& store,
        const ResourceId& resource,
        const mdbxc::Transaction& transaction,
        std::size_t max_payload_bytes,
        std::size_t max_records,
        std::size_t* remaining_metadata_bytes = nullptr);
};

} // namespace agent_memory::mdbx_detail

#endif

#endif
