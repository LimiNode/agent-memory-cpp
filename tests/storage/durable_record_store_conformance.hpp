#ifndef AGENT_MEMORY_HEADER_TESTS_STORAGE_DURABLE_RECORD_STORE_CONFORMANCE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TESTS_STORAGE_DURABLE_RECORD_STORE_CONFORMANCE_HPP_INCLUDED

#include <agent_memory/storage/DurableRecordStore.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

namespace agent_memory::test {

inline void check_record_store_conformance(IDurableRecordStore& store, const ScopeId& scope,
    const RecordStoreIdentity& identity) {
    using Read = RecordReadStatus;
    using Write = RecordMutationStatus;
    const auto require = [](bool condition, const char* message) {
        if (!condition) throw std::runtime_error(message);
    };
    const RecordStreamId stream{scope, "conformance/data"};
    const RecordStreamId guard{scope, "conformance/guard"};
    const auto make_record = [](const RecordStreamId& target, std::uint8_t sentinel) {
        ByteBuffer bytes{0, sentinel, 0xff};
        auto digest = digest_record_payload({"test/opaque-profile", 9}, {bytes.data(), bytes.size()});
        return RecordEnvelope{{target, 1}, std::move(digest), std::move(bytes), std::nullopt};
    };
    const RecordBatch proposal{{scope, "conformance/write"}, {{guard, 1, {}}, {stream, 1, {}}},
        {make_record(stream, 0x55)}};
    const RecordBatch guard_update{{scope, "conformance/advance"}, {{guard, 1, {}}},
        {make_record(guard, 0x44)}};
    const auto empty_cut = store.capture_frontier();
    require(empty_cut.status == Read::Found && empty_cut.frontier, "cannot capture empty store");
    auto invalid_append = proposal;
    const auto reserved = (std::numeric_limits<std::uint64_t>::max)();
    invalid_append.appends.front().ref.sequence = reserved;
    require(store.append_batch(invalid_append) == Write::ResourceLimit &&
        store.lookup_commit(proposal.id).status == Read::NotFound, "reserved append published evidence");
    require(store.append_batch(proposal) == Write::Committed &&
        store.append_batch(proposal) == Write::Conflict, "admission or duplicate result mismatch");
    const RecordHistoricalFrontier anchor{identity, proposal.id, 1};
    const auto& original = proposal.appends.front();
    require(store.append_batch(guard_update) == Write::Committed, "cannot advance guard-only stream");
    auto stale = proposal;
    auto current_head = store.head(stream);
    require(current_head.status == Read::Found && current_head.head &&
        current_head.head->next_sequence == 2 && current_head.head->last_digest == original.content_digest,
        "bad stream head");
    stale.id.name = "conformance/stale-guard";
    stale.expected_heads.back() = *current_head.head;
    stale.appends.front().ref.sequence = 2;
    stale.appends.front().predecessor = original.content_digest;
    require(store.append_batch(stale) == Write::Conflict && store.lookup_commit(stale.id).status == Read::NotFound,
        "stale original guard admitted");
    const auto receipt = store.lookup_commit(proposal.id);
    require(receipt.status == Read::Found && receipt.commit && receipt.commit->batch == proposal.id &&
        receipt.commit->publication_ordinal == anchor.publication_ordinal &&
        receipt.commit->ordered_records.size() == 1 && receipt.commit->ordered_records[0] == original.ref &&
        receipt.commit->expected_heads.size() == proposal.expected_heads.size(), "original receipt missing or shortened");
    for (std::size_t i = 0; i < proposal.expected_heads.size(); ++i) {
        const auto& actual = receipt.commit->expected_heads[i];
        const auto& expected = proposal.expected_heads[i];
        require(actual.stream == expected.stream && actual.next_sequence == expected.next_sequence &&
            actual.last_digest == expected.last_digest, "guard bytes, ordering or position changed");
    }
    require(store.lookup_commit(proposal.id, {}, &*empty_cut.frontier).status == Read::NotFound &&
        store.read_exact(original.ref, {}, &*empty_cut.frontier).status == Read::NotFound,
        "empty pin exposes later record or receipt");

    // The logical pin charge is one item and eight bytes. No result may carry
    // a token on refusal; physical verification budgets are backend-specific.
    for (const RecordReadLimits limits : {RecordReadLimits{0, 8}, RecordReadLimits{1, 0}, RecordReadLimits{1, 7}}) {
        const auto captured = store.capture_frontier(limits);
        const auto resolved = store.resolve_frontier(anchor, limits);
        require(captured.status == Read::BudgetExhausted && !captured.frontier &&
            resolved.status == Read::BudgetExhausted && !resolved.frontier, "frontier output budget not enforced");
    }
    auto invalid_limits = RecordReadLimits{};
    invalid_limits.max_items = (std::numeric_limits<std::size_t>::max)();
    require(store.capture_frontier(invalid_limits).status == Read::InvalidRequest &&
        store.resolve_frontier(anchor, invalid_limits).status == Read::InvalidRequest,
        "malformed limits were confused with budget exhaustion");
    require(store.capture_frontier({1, 8}).status == Read::Found, "frontier exact output budget refused");
    const auto historical = store.resolve_frontier(anchor, {1, 8});
    require(historical.status == Read::Found && historical.frontier &&
        store.read_exact(guard_update.appends.front().ref, {}, &*historical.frontier).status == Read::NotFound,
        "resolved anchor must identify an exact publication cut");
    auto wrong_anchor = anchor;
    wrong_anchor.publication_ordinal = 0;
    require(store.resolve_frontier(wrong_anchor, {0, 0}).status == Read::InvalidRequest,
        "malformed anchor was masked by an insufficient output budget");
    wrong_anchor.publication_ordinal = 2;
    require(store.resolve_frontier(wrong_anchor).status == Read::InvalidFrontier,
        "known batch with wrong ordinal was accepted");
    wrong_anchor.store.incarnation.front() ^= 0x80;
    const QualifiedRecordRef foreign{wrong_anchor.store, original.ref};
    require(store.read_qualified(foreign).status == Read::ForeignStore &&
        store.resolve_frontier(wrong_anchor, {0, 0}).status == Read::ForeignStore,
        "another incarnation aliased the local history or was masked by output refusal");
    const auto read = store.read_qualified({identity, original.ref}, {}, &*historical.frontier);
    require(read.status == Read::Found && read.record &&
        read.record->envelope.canonical_payload == original.canonical_payload &&
        read.record->envelope.content_digest == original.content_digest &&
        read.record->membership.batch == proposal.id && read.record->membership.record_index == 0 &&
        read.record->membership.record_count == 1, "qualified read lost original record evidence");
    require(store.read_exact(original.ref, {1, 0}).status == Read::BudgetExhausted &&
        store.lookup_commit(proposal.id, {1}).status == Read::BudgetExhausted, "partial logical proof escaped output limits");
    for (const auto invalid_sequence : {std::uint64_t{0}, reserved}) {
        require(store.read_exact({stream, invalid_sequence}).status == Read::InvalidRequest &&
            store.read_qualified({identity, {stream, invalid_sequence}}).status == Read::InvalidRequest &&
            store.read_range(stream, invalid_sequence, *historical.frontier).status == Read::InvalidRequest,
            "reserved record position reported as missing or successful");
    }
    require(store.read_exact({stream, reserved - 1}).status == Read::NotFound,
        "last valid record position mislabeled as invalid");
}

} // namespace agent_memory::test

#endif
