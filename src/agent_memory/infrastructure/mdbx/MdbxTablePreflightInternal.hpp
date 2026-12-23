#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_TABLE_PREFLIGHT_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_TABLE_PREFLIGHT_INTERNAL_HPP_INCLUDED

#include <string>

namespace mdbxc { class Transaction; }

namespace agent_memory::mdbx_detail {

/// Shared read-only preflight on the pinned adapter. Reports absence when
/// requested; an incompatible DBI always throws. Keep one implementation until
/// the typed inspection support in the containers dependency is adopted.
void check_db_flags(const std::string& name, unsigned expected, const mdbxc::Transaction& txn,
                    bool* present = nullptr);

} // namespace agent_memory::mdbx_detail

#endif
