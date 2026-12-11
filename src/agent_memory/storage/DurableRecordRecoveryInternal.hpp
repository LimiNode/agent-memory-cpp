#pragma once
#ifndef AGENT_MEMORY_HEADER_STORAGE_DURABLE_RECORD_RECOVERY_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_STORAGE_DURABLE_RECORD_RECOVERY_INTERNAL_HPP_INCLUDED

#include <agent_memory/storage/DurableRecordStore.hpp>

#include <map>
#include <string_view>

namespace agent_memory::detail {

struct RecordRecoveryFailure final { RecordRecoveryStatus status; };

/// Reduction of all backend-enumerated receipts in publication order. The
/// backend proves physical coverage separately and never passes filtered rows.
class RecordRecoveryAudit final {
public:
    RecordRecoveryAudit(const RecordRecoveryRequest&, const ScopeId&);

    void begin_commit(const RecordCommit&);
    void accept_member(const StoredRecord&);
    void finish_commit();
    void check_head(const RecordStreamHead&) const;
    void check_coverage(std::uint64_t frontier, std::size_t physical_records,
                        std::size_t physical_nonempty_heads) const;
    [[nodiscard]] VerifiedRecordRecovery finish(RecordFrontier) &&;

private:
    [[nodiscard]] std::size_t stream_position(const RecordStreamId&) const;

    const RecordRecoveryRequest& m_request;
    std::map<std::string_view, std::size_t> m_stream_positions;
    std::vector<RecordStreamHead> m_heads;
    std::vector<std::uint64_t> m_last_guard_ordinal;
    const RecordCommit* m_current = nullptr;
    const RecordCommit* m_last = nullptr;
    std::size_t m_member_index = 0;
    std::size_t m_nonempty_heads = 0;
    std::size_t m_records = 0;
    std::size_t m_batches = 0;
};

[[nodiscard]] RecordRecoveryStatus recover_status(RecordReadStatus) noexcept;

} // namespace agent_memory::detail

#endif
