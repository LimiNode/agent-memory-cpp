#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_RESOURCE_MANIFEST_READ_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_RESOURCE_MANIFEST_READ_INTERNAL_HPP_INCLUDED

#include "MdbxResourceManifestStorage.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include <cstddef>

namespace agent_memory::mdbx_detail {

struct ResourceManifestReadAccess final {
    // Both limits are literal. The record limit applies to the combined
    // published and pending-reclaim lists before cross-record validation.
    [[nodiscard]] static std::optional<ResourceManifest> find_bounded(
        const MdbxResourceManifestStorage& store,
        const ResourceId& resource,
        const mdbxc::Transaction& transaction,
        std::size_t max_payload_bytes,
        std::size_t max_records);
};

} // namespace agent_memory::mdbx_detail

#endif

#endif
