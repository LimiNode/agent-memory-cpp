#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_ORIGINAL_BINDING_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_ORIGINAL_BINDING_INTERNAL_HPP_INCLUDED

#include <agent_memory/domain/Resource.hpp>
#include <agent_memory/domain/SearchProjection.hpp>

#include <string>
#include <string_view>

namespace agent_memory::mdbx_detail {

// Reuse the authoritative codecs after managed, budgeted point reads.
// These functions never open a DBI or retain a mapped view.
[[nodiscard]] std::string original_key(const KnowledgeUnitEnvelope& unit);
[[nodiscard]] SearchProjection decode_projection_row(std::string_view key, std::string_view bytes);
[[nodiscard]] ResourceManifest decode_manifest_row(const ResourceId& id, std::string_view bytes);

} // namespace agent_memory::mdbx_detail
#endif
