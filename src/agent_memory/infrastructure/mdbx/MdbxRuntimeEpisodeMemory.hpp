#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_RUNTIME_EPISODE_MEMORY_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_RUNTIME_EPISODE_MEMORY_HPP_INCLUDED

#if AGENT_MEMORY_HAS_MDBX
#include <agent_memory/infrastructure/mdbx/MdbxStorageContext.hpp>
#include <agent_memory/storage/DurableRecordStore.hpp>
#include <agent_memory/storage/EpisodeMemory.hpp>

#include <cstddef>
#include <memory>
#include <string_view>

namespace agent_memory::mdbx_detail { struct DestinationReadBudget; }

namespace agent_memory::experimental {

/// Trusted host assertion of permission to inspect complete receipts and exact
/// records in this scope and store incarnation. Not an ACL or bearer credential.
struct RuntimeEpisodeAccess final {
    ScopeId scope;
    RecordStoreIdentity store;
    std::string policy_binding;
};

/// Select at most eight unique records in the original order of one batch.
/// The authorizing store and scope must match both the anchor and each ref.
/// The first recipe accepts at most 3072 bytes of canonical AMXR store identity.
struct RuntimeEpisodeSelection final {
    RecordHistoricalFrontier anchor;
    std::vector<QualifiedRecordRef> ordered_records;
};

struct RuntimeEpisodeSource final {
    QualifiedRecordRef ref;
    RecordBatchMembership membership;
    QualifiedRecordDigest digest;
    std::optional<QualifiedRecordDigest> predecessor;
};

struct RuntimeEpisodeHit final {
    KnowledgeUnitId unit;
    std::uint64_t revision;
    std::string body;
    RecordHistoricalFrontier anchor;
    RecordCommit original_receipt;
    std::vector<RuntimeEpisodeSource> sources;
};

struct RuntimeEpisodeRead final {
    EpisodeReadStatus status = EpisodeReadStatus::Unavailable;
    std::optional<RuntimeEpisodeHit> hit;
};

struct RuntimeEpisodeSearchResult final {
    EpisodeSearchStatus status = EpisodeSearchStatus::Unavailable;
    std::vector<RuntimeEpisodeHit> hits;
};

/// Whole-operation limits: destination point charges plus fixed reservations
/// before each record API call (no reports/refunds). Not a heap or I/O cap.
struct RuntimeEpisodeReadLimits final {
    std::size_t max_visited_records = 65536;
    std::size_t max_work_bytes = 384U * 1024U * 1024U;
    std::size_t max_output_bytes = 8U * 1024U * 1024U;
};

/// \brief Historical-only experimental Summary and exact-source inspection.
/// \details The fixed recipe accepts only runtime.episode-text revision 1,
/// nonempty printable ASCII, and a 1024-byte combined Summary. It does not
/// decode application checkpoints. The host verifies authority separately
/// and keeps source retention and destination lifecycle stable across a call.
/// An ordinary source append does not replace the exact evidence or give the
/// caller any authority to resume a workflow. See linked-derived-knowledge.md.
class MdbxRuntimeEpisodeMemory final {
public:
    MdbxRuntimeEpisodeMemory(std::shared_ptr<MdbxStorageContext>, std::string table_prefix);
    ~MdbxRuntimeEpisodeMemory();
    MdbxRuntimeEpisodeMemory(const MdbxRuntimeEpisodeMemory&) = delete;
    MdbxRuntimeEpisodeMemory& operator=(const MdbxRuntimeEpisodeMemory&) = delete;

    /// Validate every required source before the atomic destination write.
    /// Repeating the same selection and evidence is idempotent. A conflict
    /// or unverifiable source throws; no partial destination commit.
    [[nodiscard]] KnowledgeUnitId publish(const IDurableRecordStore&, const RuntimeEpisodeAccess&,
        const RuntimeEpisodeSelection&, const RuntimeEpisodeReadLimits& = {});
    [[nodiscard]] RuntimeEpisodeRead inspect(const IDurableRecordStore&, const RuntimeEpisodeAccess&,
        KnowledgeUnitId, const RuntimeEpisodeReadLimits& = {}) const;
    /// Verify the supplied bounded window (max 16), then match text tokens.
    /// Unavailable evidence refuses the entire window without partial hits.
    [[nodiscard]] RuntimeEpisodeSearchResult search(const IDurableRecordStore&, const RuntimeEpisodeAccess&,
        const std::vector<KnowledgeUnitId>&, std::string_view query, const RuntimeEpisodeReadLimits& = {}) const;
private:
    [[nodiscard]] RuntimeEpisodeRead inspect_bounded(const IDurableRecordStore&, const RuntimeEpisodeAccess&,
        KnowledgeUnitId, mdbx_detail::DestinationReadBudget&) const;
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace agent_memory::experimental
#endif
#endif
