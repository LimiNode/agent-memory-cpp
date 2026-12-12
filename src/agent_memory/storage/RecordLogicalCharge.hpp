#pragma once
#ifndef AGENT_MEMORY_HEADER_STORAGE_RECORD_LOGICAL_CHARGE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_STORAGE_RECORD_LOGICAL_CHARGE_HPP_INCLUDED

/// \\file RecordLogicalCharge.hpp
/// \\brief Checked logical accounting shared by reference and durable record stores.

#include "DurableRecordStore.hpp"

#include <string_view>

namespace agent_memory::record_logical_charge {

inline constexpr std::size_t publication_ordinal_bytes = sizeof(std::uint64_t);

inline bool checked_add(std::size_t& total, std::size_t amount, std::size_t limit) noexcept {
    if (total > limit || amount > limit - total) return false;
    total += amount;
    return true;
}

// Callers validate identity/profile names (at most 256 bytes) and payloads
// (at most 512 MiB) before charging these individual components.
inline std::size_t id_charge(const ScopeId& scope, std::string_view name) noexcept {
    return 32 + scope.value().size() + name.size();
}

inline std::size_t stream_charge(const RecordStreamId& stream) noexcept {
    return id_charge(stream.scope, stream.name);
}

inline std::size_t batch_charge(const RecordBatchId& id) noexcept {
    return id_charge(id.scope, id.name);
}

inline std::size_t digest_charge(const QualifiedRecordDigest& digest) noexcept {
    return 48 + digest.profile.name.size();
}

inline std::size_t head_charge(const RecordStreamId& stream, const QualifiedRecordDigest* last) noexcept {
    return stream_charge(stream) + 16 + (last ? digest_charge(*last) : 0);
}

inline std::size_t head_charge(const ExpectedRecordHead& head) noexcept {
    return head_charge(head.stream, head.last_digest ? &*head.last_digest : nullptr);
}

inline std::size_t ref_charge(const RecordRef& ref) noexcept {
    return stream_charge(ref.stream) + 8;
}

inline std::size_t record_charge(const RecordEnvelope& record, const RecordBatchId& id,
                                 std::size_t verified_payload_bytes) noexcept {
    return stream_charge(record.ref.stream) + digest_charge(record.content_digest) +
        (record.predecessor ? digest_charge(*record.predecessor) : 0) +
        verified_payload_bytes + batch_charge(id) + 32;
}

inline std::size_t record_charge(const RecordEnvelope& record, const RecordBatchId& id) noexcept {
    return record_charge(record, id, record.canonical_payload.size());
}

inline std::size_t receipt_base_charge(const RecordBatchId& id) noexcept {
    return batch_charge(id) + publication_ordinal_bytes;
}

/// Accumulates the exact logical charge of one admitted batch.
struct Admission final {
    std::size_t receipt = 0;
    std::size_t envelopes = 0;
};

inline bool add_expected_head(Admission& charge, const ExpectedRecordHead& head,
                              std::size_t limit) noexcept {
    return checked_add(charge.receipt, head_charge(head), limit);
}

inline bool add_record(Admission& charge, const RecordEnvelope& record, const RecordBatchId& id,
                       std::size_t verified_payload_bytes, std::size_t limit) noexcept {
    return checked_add(charge.receipt, ref_charge(record.ref), limit) &&
        checked_add(charge.envelopes, record_charge(record, id, verified_payload_bytes), limit);
}

inline bool add_record(Admission& charge, const RecordEnvelope& record, const RecordBatchId& id,
                       std::size_t limit) noexcept {
    return add_record(charge, record, id, record.canonical_payload.size(), limit);
}

inline bool total_without_new_streams(const Admission& charge, const RecordBatchId& id,
                                      std::size_t limit, std::size_t& total) noexcept {
    total = charge.envelopes;
    return checked_add(total, charge.receipt, limit) && checked_add(total, id.name.size(), limit);
}

inline bool add_new_stream(std::size_t& total, const RecordStreamId& stream,
                           std::size_t limit) noexcept {
    return checked_add(total, stream_charge(stream), limit);
}

inline bool receipt_fits(const RecordCommit& receipt, std::size_t limit) noexcept {
    auto charge = receipt_base_charge(receipt.batch);
    for (const auto& guard : receipt.expected_heads) {
        if (!checked_add(charge, head_charge(guard), limit)) return false;
    }
    for (const auto& record : receipt.ordered_records) {
        if (!checked_add(charge, ref_charge(record), limit)) return false;
    }
    return charge <= limit;
}

} // namespace agent_memory::record_logical_charge

#endif
