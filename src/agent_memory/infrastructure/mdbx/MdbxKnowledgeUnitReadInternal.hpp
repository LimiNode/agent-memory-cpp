#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_KNOWLEDGE_UNIT_READ_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_KNOWLEDGE_UNIT_READ_INTERNAL_HPP_INCLUDED

#include "MdbxKnowledgeUnitStore.hpp"

#if AGENT_MEMORY_HAS_MDBX
namespace agent_memory::mdbx_detail {

struct KnowledgeUnitReadAccess final {
    [[nodiscard]] static bool matches_namespace(
        const MdbxKnowledgeUnitStore& store, const MdbxStorageContext& context,
        std::string_view table_prefix) noexcept;

    // Checks the mapped payload size before decoding into owning fields.
    [[nodiscard]] static std::optional<KnowledgeUnitEnvelope> find_bounded(
        const MdbxKnowledgeUnitStore& store, KnowledgeUnitId id,
        const mdbxc::Transaction& transaction, std::size_t max_payload_bytes,
        std::size_t* remaining_metadata_bytes = nullptr);
};

} // namespace agent_memory::mdbx_detail
#endif
#endif
