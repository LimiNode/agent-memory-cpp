#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_STORAGE_ENVIRONMENT_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_STORAGE_ENVIRONMENT_HPP_INCLUDED

/// \file MdbxStorageEnvironment.hpp
/// \brief Shared MDBX environment and one-transaction write recipe.

#include <cstddef>
#include <memory>
#include <string>

#if AGENT_MEMORY_HAS_MDBX

namespace agent_memory {

    class MdbxComponentStore;
    class MdbxReverseIndex;

    /// \brief Options for one application-owned MDBX storage environment.
    struct MdbxStorageEnvironmentOptions final {
        std::string path;
        std::size_t max_dbs = 32;
        bool relative_to_exe = false;
    };

    /// \brief Owns a shareable MDBX connection for coordinated storage adapters.
    class MdbxStorageEnvironment final {
    public:
        explicit MdbxStorageEnvironment(MdbxStorageEnvironmentOptions options);
        ~MdbxStorageEnvironment();

        MdbxStorageEnvironment(const MdbxStorageEnvironment&) = delete;
        MdbxStorageEnvironment& operator=(const MdbxStorageEnvironment&) = delete;

    private:
        class Impl;

        std::unique_ptr<Impl> m_impl;

        friend class MdbxComponentStore;
        friend class MdbxReverseIndex;
        friend class MdbxMultiTableWriter;
    };

    /// \brief Owns one writable transaction shared by multiple MDBX adapters.
    /// \details Changes become visible only after `commit()`. Destruction rolls
    /// back unfinished work through the upstream transaction guard.
    class MdbxMultiTableWriter final {
    public:
        explicit MdbxMultiTableWriter(MdbxStorageEnvironment& environment);
        ~MdbxMultiTableWriter();

        MdbxMultiTableWriter(const MdbxMultiTableWriter&) = delete;
        MdbxMultiTableWriter& operator=(const MdbxMultiTableWriter&) = delete;

        void commit();
        void rollback();

        [[nodiscard]] bool finished() const noexcept;

    private:
        class Impl;

        std::unique_ptr<Impl> m_impl;

        friend class MdbxComponentStore;
        friend class MdbxReverseIndex;
    };

} // namespace agent_memory

#endif // AGENT_MEMORY_HAS_MDBX

#endif
