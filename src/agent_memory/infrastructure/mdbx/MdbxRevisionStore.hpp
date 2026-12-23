#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_REVISION_STORE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_REVISION_STORE_HPP_INCLUDED

/// \file MdbxRevisionStore.hpp
/// \brief Explicit opt-in; no implicit upgrade, replication or profile repair.

#include "MdbxStorageContext.hpp"
#include <agent_memory/storage/RevisionStore.hpp>

#if AGENT_MEMORY_HAS_MDBX
namespace agent_memory::revision {

enum class Open { Create, Existing, Restored };

class MdbxRevisionStore final {
public:
    /// \brief Open a dedicated revision profile on a long-lived shared context.
    /// \param prefix Host-owned namespace for one space; never a source key.
    /// \pre Serialize attachment and namespace initialization with respect to DDL.
    /// \param mode Restored durably quarantines the copy before the first read.
    /// \throws std::runtime_error Missing, incompatible or inconsistent profile.
    static std::unique_ptr<RevisionStore> open(
        std::shared_ptr<MdbxStorageContext> context, Space space, std::string prefix, Open mode);
};

} // namespace agent_memory::revision
#endif

#endif
