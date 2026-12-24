#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_PROJECTION_STORE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_PROJECTION_STORE_HPP_INCLUDED

/// \file MdbxProjectionStore.hpp
/// \brief MDBX-backed revision-aware search projection store.

#include <agent_memory/storage/IProjectionStore.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#if AGENT_MEMORY_HAS_MDBX
#include "MdbxStorageContext.hpp"

namespace mdbxc {
class Transaction;
}

namespace agent_memory {

    namespace mdbx_detail { struct BoundedDestinationReadAccess; }
    namespace experimental::episode_detail { class EpisodeDestination; }

    struct MdbxProjectionStoreOptions final {
        std::string path;
        std::string table_prefix = "agent_memory";
        bool relative_to_exe = false;
        std::int64_t max_dbs = kDefaultMdbxMaxDbs;
        std::shared_ptr<MdbxStorageContext> context;
    };

    class MdbxProjectionStore final : public IProjectionStore {
    public:
        explicit MdbxProjectionStore(MdbxProjectionStoreOptions options);
        ~MdbxProjectionStore() override;

        MdbxProjectionStore(const MdbxProjectionStore&) = delete;
        MdbxProjectionStore& operator=(const MdbxProjectionStore&) = delete;

        void put(SearchProjection projection) override;

        [[nodiscard]] std::vector<SearchProjection> list(
            const ScopeId& scope_id,
            const KnowledgeUnitId& unit_id,
            std::optional<ProjectionKind> kind = std::nullopt
        ) const override;

        /// \brief Lists projections from a caller-owned read transaction.
        ///
        /// This narrow overload is the MDBX seam used by snapshot-aware
        /// admission. It does not begin, commit, or otherwise own the
        /// transaction; the caller must keep it active on its creating thread.
        [[nodiscard]] std::vector<SearchProjection> list_in_transaction(
            const ScopeId& scope_id,
            const KnowledgeUnitId& unit_id,
            const mdbxc::Transaction& transaction,
            std::optional<ProjectionKind> kind = std::nullopt
        ) const;

        /// Reads an exact projection revision without enumerating other revisions.
        /// Requires an active read-only snapshot from this store's environment.
        /// Checks the mapped record size before decoding into an owning projection.
        [[nodiscard]] std::optional<SearchProjection> find_revision_in_transaction(
            const ScopeId&, KnowledgeUnitId, ProjectionKind, std::uint64_t projection_revision,
            const mdbxc::Transaction&, std::size_t max_payload_bytes) const;

        [[nodiscard]] bool delete_revision(
            const ScopeId& scope_id,
            const KnowledgeUnitId& unit_id,
            ProjectionKind kind,
            std::uint64_t projection_revision
        ) override;

    private:
        friend struct mdbx_detail::BoundedDestinationReadAccess;
        friend class experimental::episode_detail::EpisodeDestination;
        void put_with_transaction(SearchProjection projection, mdbxc::Transaction*);
        class Impl;
        std::unique_ptr<Impl> m_impl;
    };

} // namespace agent_memory
#endif

#endif
