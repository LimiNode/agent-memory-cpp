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

// Independent Audit B CODE-202 oracle. These exact fixture costs intentionally
// do not come from the production accounting helper.
template <typename Run>
void check_record_charge_conformance(Run&& run) {
    using Read = RecordReadStatus;
    using Write = RecordMutationStatus;
    const auto require = [](bool condition, const char* message) {
        if (!condition) throw std::runtime_error(message);
    };
    const ScopeId scope{"s"};
    const RecordStreamId existing{scope, "t"}, added{scope, "n"}, guard_only{scope, "g"}, overflow{scope, "o"};
    const auto make_record = [](const RecordStreamId& stream, std::uint64_t sequence,
        const std::optional<QualifiedRecordDigest>& predecessor = std::nullopt) {
        ByteBuffer bytes{0};
        auto digest = digest_record_payload({"p", 1}, {bytes.data(), bytes.size()});
        return RecordEnvelope{{stream, sequence}, std::move(digest), std::move(bytes), predecessor};
    };
    const auto first_row = make_record(existing, 1);
    const RecordBatch first{{scope, "b"}, {{existing, 1, {}}}, {first_row}};
    // First batch: 150 envelope + 134 receipt (42 base + 50 head + 42 ref)
    // + 1 batch key + 34 new stream = 319 bytes.
    constexpr std::size_t first_bytes = 319;
    constexpr std::size_t first_receipt_bytes = 134;
    const auto second_row = make_record(existing, 2, first_row.content_digest);
    const RecordBatch second{{scope, "c"}, {{existing, 2, first_row.content_digest},
        {added, 1, {}}, {guard_only, 1, {}}}, {second_row, make_record(added, 1),
        make_record(existing, 3, second_row.content_digest)}};
    // Second batch: (199 + 150 + 199) envelopes + 367 receipt
    // (42 base + 99 existing head + 50 new head + 50 guard + 126 refs)
    // + 1 batch key + 34 for the one new written stream = 950 bytes.
    constexpr std::size_t second_bytes = 950;
    constexpr std::size_t second_receipt_bytes = 367;
    const RecordBatch extra{{scope, "d"}, {{overflow, 1, {}}}, {make_record(overflow, 1)}};

    const auto verify = [&](const IDurableRecordStore& store, const RecordBatch& batch,
        bool present, std::uint64_t ordinal, std::size_t receipt_bytes) {
        const auto commit = store.lookup_commit(batch.id);
        require(commit.status == (present ? Read::Found : Read::NotFound) &&
            (present ? commit.commit && commit.commit->publication_ordinal == ordinal : !commit.commit),
            "logical charge: unexpected receipt or publication ordinal");
        for (const auto& member : batch.appends) {
            const auto row = store.read_exact(member.ref);
            require(row.status == (present ? Read::Found : Read::NotFound) &&
                (present ? row.record && row.record->envelope.content_digest == member.content_digest : !row.record),
                "logical charge: unexpected row");
        }
        if (present) {
            RecordReadLimits output;
            output.max_output_bytes = receipt_bytes - 1;
            const auto refused = store.lookup_commit(batch.id, output);
            require(refused.status == Read::BudgetExhausted && !refused.commit,
                "logical charge: one-byte-short receipt output budget accepted");
            ++output.max_output_bytes;
            require(store.lookup_commit(batch.id, output).status == Read::Found,
                "logical charge: exact receipt output budget refused");
        }
    };
    const auto verify_head = [&](const IDurableRecordStore& store, const RecordStreamId& stream,
        std::uint64_t next, const std::optional<QualifiedRecordDigest>& digest = std::nullopt) {
        const auto head = store.head(stream);
        require(head.status == Read::Found && head.head && head.head->next_sequence == next &&
            head.head->last_digest == digest, "logical charge: unexpected head after admission");
    };
    for (const bool retained : {false, true}) {
        for (const auto limit : {std::size_t{310}, std::size_t{311}, std::size_t{318}, first_bytes}) {
            RecordStoreOptions bounded{scope};
            (retained ? bounded.max_retained_bytes : bounded.max_batch_bytes) = limit;
            run(bounded, [&](const auto& with_store) {
                const bool present = limit == first_bytes;
                with_store([&](IDurableRecordStore& store) {
                    require(store.append_batch(first) == (present ? Write::Committed : Write::ResourceLimit),
                        "logical charge: first batch admission boundary mismatch");
                });
                with_store([&](IDurableRecordStore& store) {
                    verify(store, first, present, 1, first_receipt_bytes);
                    verify_head(store, existing, present ? 2 : 1,
                        present ? std::optional<QualifiedRecordDigest>{first_row.content_digest} : std::nullopt);
                });
            });
        }
        for (const bool exact : {false, true}) {
            RecordStoreOptions bounded{scope};
            const auto delta = exact ? 0u : 1u;
            if (retained) bounded.max_retained_bytes = first_bytes + second_bytes - delta;
            else bounded.max_batch_bytes = second_bytes - delta;
            run(bounded, [&](const auto& with_store) {
                with_store([&](IDurableRecordStore& store) {
                    require(store.append_batch(first) == Write::Committed, "logical charge: initial batch refused");
                });
                with_store([&](IDurableRecordStore& store) {
                    require(store.append_batch(second) == (exact ? Write::Committed : Write::ResourceLimit),
                        "logical charge: second batch admission boundary mismatch");
                });
                with_store([&](IDurableRecordStore& store) {
                    require(store.append_batch(first) == Write::Conflict,
                        "logical charge: duplicate changed status or reused quota");
                    if (retained && exact) {
                        require(store.append_batch(extra) == Write::ResourceLimit,
                            "logical charge: exact retained cap did not survive admission");
                        verify(store, extra, false, 0, 0);
                        verify_head(store, overflow, 1);
                    }
                    verify(store, first, true, 1, first_receipt_bytes);
                    verify(store, second, exact, 2, second_receipt_bytes);
                    verify_head(store, existing, exact ? 4 : 2,
                        exact ? second.appends.back().content_digest : first_row.content_digest);
                    verify_head(store, added, exact ? 2 : 1,
                        exact ? std::optional<QualifiedRecordDigest>{second.appends[1].content_digest} : std::nullopt);
                    verify_head(store, guard_only, 1);
                });
            });
        }
    }
}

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

    const auto metered_cut = store.capture_frontier();
    const auto metered_member = store.read_qualified({identity, original.ref}, {}, &*metered_cut.frontier);
    const auto metered_receipt = store.lookup_commit(proposal.id, {}, &*metered_cut.frontier);
    require(metered_cut.usage && metered_member.usage && metered_receipt.usage,
        "capture/member/receipt did not report usage");
    RecordReadLimits combined{0, 0, 0, 0};
    for(const auto& use : {*metered_cut.usage, *metered_member.usage, *metered_receipt.usage}) {
        combined.max_items += use.output_items;
        combined.max_output_bytes += use.output_bytes;
        combined.max_work_items += use.work_items;
        combined.max_work_bytes += use.work_bytes;
    }
    const auto verify_with = [&](RecordReadLimits remaining) {
        const auto cut = store.capture_frontier(remaining);
        if(!consume_record_read_usage(remaining, cut.usage) || cut.status != Read::Found || !cut.frontier)
            return false;
        const auto member = store.read_qualified({identity, original.ref}, remaining, &*cut.frontier);
        if(!consume_record_read_usage(remaining, member.usage) || member.status != Read::Found || !member.record)
            return false;
        const auto commit = store.lookup_commit(proposal.id, remaining, &*cut.frontier);
        return consume_record_read_usage(remaining, commit.usage) && commit.status == Read::Found && commit.commit;
    };
    require(verify_with(combined), "exact aggregate allowance refused complete evidence");
    for(const auto dimension : {&RecordReadLimits::max_items, &RecordReadLimits::max_output_bytes,
             &RecordReadLimits::max_work_items, &RecordReadLimits::max_work_bytes}) {
        auto short_limit = combined;
        require(short_limit.*dimension != 0, "aggregate fixture has zero charge");
        --(short_limit.*dimension);
        require(!verify_with(short_limit), "minus-one aggregate allowance escaped the shared budget");
    }
    require(preflight_record_reconciliation(proposal, combined) == Read::Found,
        "preflight refused exact logical output");
    auto short_output = combined;
    --short_output.max_output_bytes;
    require(preflight_record_reconciliation(proposal, short_output) == Read::BudgetExhausted,
        "preflight admitted an impossible aggregate output allowance");
    auto unchanged = combined;
    require(!consume_record_read_usage(unchanged, std::nullopt) &&
        unchanged.max_output_bytes == combined.max_output_bytes, "unmetered evidence consumed allowance");
    auto excessive = *metered_member.usage;
    excessive.work_bytes = combined.max_work_bytes + 1;
    require(!consume_record_read_usage(unchanged, excessive) && unchanged.max_items == combined.max_items &&
        unchanged.max_work_bytes == combined.max_work_bytes, "invalid usage partially consumed allowance");
    const auto absent = store.lookup_commit({scope, "metered-absent"});
    require(absent.status == Read::NotFound && absent.usage && absent.usage->work_items != 0 &&
        absent.usage->output_items == 0, "absence was treated as free or returned phantom output");
}

} // namespace agent_memory::test

#endif
