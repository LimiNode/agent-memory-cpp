#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_DURABLE_RECORD_STORE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_DURABLE_RECORD_STORE_HPP_INCLUDED

#include <agent_memory/infrastructure/mdbx/MdbxStorageContext.hpp>
#include <agent_memory/storage/DurableRecordStore.hpp>

#if AGENT_MEMORY_HAS_MDBX
#include <stdexcept>

namespace agent_memory::experimental {

/// Private-to-a-profile experimental R2 configuration. No production format is selected.
struct MdbxDurableRecordOptions final {
    std::shared_ptr<MdbxStorageContext> context;
    std::string table_prefix;
    RecordStoreIdentity identity;
    RecordStoreOptions limits;
    /// Simultaneous companion named-DBI peak, excluding this profile's three tables.
    std::uint64_t companion_peak_dbis = 0;
    /// Physical scan limits for append's strict checks of existing guard streams.
    std::size_t max_guard_rows = 16384;
    std::size_t max_guard_bytes = 128U * 1024U * 1024U;
};

enum class RecordProfileOpenMode { CreateOnly, ExistingOnly };
enum class RecordProfileRefusal { AlreadyExists, Missing, Incompatible, Corrupt, Capacity, Unavailable, Indeterminate };

namespace detail { struct MdbxRecordTestAccess; }

class RecordProfileError final : public std::runtime_error {
public:
    RecordProfileError(RecordProfileRefusal status, const char* message);
    [[nodiscard]] RecordProfileRefusal code() const noexcept { return m_status; }

private:
    RecordProfileRefusal m_status;
};

/// Bounded, strict, opt-in neutral MDBX journal. No runtime effects or semantic interpretation.
/// A lost commit acknowledgment must be resolved from the original batch receipt and exact bytes.
/// A profile creation can commit before attachment of the committed tables
/// fails. A failed constructor does not prove rollback; reconcile by opening
/// ExistingOnly. Recreate this store after disconnect/reconnect of its context.
class MdbxDurableRecordStore final : public IDurableRecordStore {
public:
    explicit MdbxDurableRecordStore(MdbxDurableRecordOptions, RecordProfileOpenMode);
    ~MdbxDurableRecordStore() override;

    [[nodiscard]] RecordHeadResult head(const RecordStreamId&, const RecordReadLimits& = {}) const override;
    [[nodiscard]] RecordMutationStatus append_batch(const RecordBatch&) override;
    [[nodiscard]] RecordCommitResult lookup_commit(const RecordBatchId&, const RecordReadLimits& = {},
        const RecordFrontier* = nullptr) const override;
    [[nodiscard]] ExactRecordResult read_exact(const RecordRef&, const RecordReadLimits& = {},
        const RecordFrontier* = nullptr) const override;
    [[nodiscard]] ExactRecordResult read_qualified(const QualifiedRecordRef&, const RecordReadLimits& = {},
        const RecordFrontier* = nullptr) const override;
    [[nodiscard]] RecordFrontierResult capture_frontier(const RecordReadLimits& = {}) const override;
    [[nodiscard]] RecordFrontierResult resolve_frontier(const RecordHistoricalFrontier&,
        const RecordReadLimits& = {}) const override;
    [[nodiscard]] RecordRangeResult read_range(const RecordStreamId&, std::uint64_t,
        const RecordFrontier&, const RecordReadLimits& = {}) const override;
    /// Audits one native read snapshot. The host owns exclusion/fencing for handoff.
    [[nodiscard]] RecordRecoveryResult recover_journal(const RecordRecoveryRequest&) const;

private:
    friend struct detail::MdbxRecordTestAccess;
    enum class WriteStage { BeforeWrites, AfterFirstRecord, BeforeCommit, AfterCommit };
    void set_write_checkpoint_for_test(void (*)(WriteStage), bool break_native_commit = false) noexcept;

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace agent_memory::experimental
#endif
#endif
