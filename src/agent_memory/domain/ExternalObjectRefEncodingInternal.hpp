#pragma once
#ifndef AGENT_MEMORY_HEADER_DOMAIN_EXTERNAL_OBJECT_REF_ENCODING_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_DOMAIN_EXTERNAL_OBJECT_REF_ENCODING_INTERNAL_HPP_INCLUDED

#include <cstddef>

namespace agent_memory {

struct ExternalObjectRef;

namespace detail {

/// Validates the reference using the encoder's rules and returns its AMXR v1 size.
/// Throws std::invalid_argument on the same invalid references as serialization.
[[nodiscard]] std::size_t checked_external_object_ref_size(const ExternalObjectRef&);

} // namespace detail
} // namespace agent_memory

#endif // AGENT_MEMORY_HEADER_DOMAIN_EXTERNAL_OBJECT_REF_ENCODING_INTERNAL_HPP_INCLUDED
