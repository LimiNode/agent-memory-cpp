#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_REVISION_STORE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_REVISION_STORE_HPP_INCLUDED

/// \file MdbxRevisionStore.hpp
/// \brief Explicit opt-in; no implicit upgrade, replication or profile repair.

#include "MdbxStorageContext.hpp"
#include <agent_memory/domain/RevisionSymbols.hpp>
#include <agent_memory/storage/RevisionStore.hpp>

#if AGENT_MEMORY_HAS_MDBX
namespace agent_memory::revision {

enum class OpenMode : std::uint8_t { OpenOrCreate, OpenExisting, CreateNew };
enum class RecoveryMode : std::uint8_t { Normal, Restored };

struct OpenOptions final {
    OpenMode mode = OpenMode::OpenOrCreate;
    RecoveryMode recovery = RecoveryMode::Normal;
    /// Opt in at creation. Reopen with the same or a prefix-compatible
    /// extended manifest. New descriptors commit with the first row write.
    std::shared_ptr<const RevisionSymbols> symbols = {};
};

class MdbxRevisionStore final {
public:
    /// \brief Open a dedicated revision profile on a long-lived shared context.
    /// \param prefix Host-owned namespace for one space; never a source key.
    /// \pre Exclude foreign DDL and, on the legacy pin, cross-process initialization.
    /// \param options Restored requires OpenExisting and durably quarantines the copy.
    /// \throws std::runtime_error Missing, incompatible or inconsistent profile.
    static std::unique_ptr<RevisionStore> open(
        std::shared_ptr<MdbxStorageContext> context, Space space, std::string prefix, OpenOptions options = {});
};

} // namespace agent_memory::revision
#endif

#endif
