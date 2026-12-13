#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_PROJECTION_READ_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_PROJECTION_READ_INTERNAL_HPP_INCLUDED

#include "MdbxProjectionStore.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace agent_memory::mdbx_detail {

struct ProjectionReadAccess final {
    [[nodiscard]] static bool matches_namespace(
        const MdbxProjectionStore& store, const MdbxStorageContext& context,
        std::string_view table_prefix) noexcept;

    // Fixed-key read only. The caller establishes the required revision and
    // publication coverage; this does not audit unvisited projection keys.
    // The byte budget applies before decoding or copying the mapped value.
    [[nodiscard]] static std::optional<SearchProjection> find_original(
        const MdbxProjectionStore& store,
        const ScopeId& scope,
        KnowledgeUnitId unit_id,
        std::uint64_t projection_revision,
        const mdbxc::Transaction& transaction,
        std::size_t max_payload_bytes,
        std::size_t* remaining_metadata_bytes = nullptr);
};

} // namespace agent_memory::mdbx_detail

#endif

#endif
