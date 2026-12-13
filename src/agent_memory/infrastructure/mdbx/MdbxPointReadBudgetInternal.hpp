#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_POINT_READ_BUDGET_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_POINT_READ_BUDGET_INTERNAL_HPP_INCLUDED

#include <cstddef>
#include <stdexcept>

namespace agent_memory::mdbx_detail {

// Charge a serialized lookup key before fetching it (even on a miss), then
// the mapped value before decoding. Null retains the per-value-only contract.
inline void debit_point_read_bytes(std::size_t* remaining, std::size_t bytes) {
    if(!remaining) return;
    if(bytes > *remaining)
        throw std::length_error("canonical reads exceed the aggregate metadata budget");
    *remaining -= bytes;
}

} // namespace agent_memory::mdbx_detail

#endif
