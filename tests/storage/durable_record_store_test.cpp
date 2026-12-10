#include <agent_memory/storage/DurableRecordStore.hpp>

#include <array>
#include <future>
#include <iostream>
#include <new>
#include <stdexcept>
#include <utility>

namespace agent_memory::detail {
struct RecordStoreTestAccess final {
    static void fail_after_preparing(InMemoryDurableRecordStore& store, std::size_t count) {
        store.fail_after_preparing_records_for_test(count);
    }
};
} // namespace agent_memory::detail

namespace {

namespace am = agent_memory;
using Status = am::RecordMutationStatus;
using Read = am::RecordReadStatus;

const am::ScopeId kScope{"tenant-a"};
const am::RecordStreamId kWorkflow{kScope, "owner/workflow"};
const am::RecordStreamId kAttempts{kScope, "owner/provider-attempts"};
const am::RecordStreamId kAuthority{kScope, "owner/authority-evidence"};

void check(bool condition, const char* message) {
    if(!condition) throw std::runtime_error(message);
}

am::RecordEnvelope make_record(am::RecordStreamId stream, std::uint64_t sequence,
    am::RecordPayloadProfile profile, am::ByteBuffer bytes,
    std::optional<am::QualifiedRecordDigest> predecessor = std::nullopt) {
    auto digest = am::digest_record_payload(std::move(profile), {bytes.data(), bytes.size()});
    return {{std::move(stream), sequence}, std::move(digest), std::move(bytes), std::move(predecessor)};
}

am::RecordStreamHead current_head(const am::IDurableRecordStore& store, const am::RecordStreamId& stream) {
    const auto result = store.head(stream);
    check(result.status == Read::Found && result.head.has_value(), "head must be found");
    return *result.head;
}

am::RecordBatch start_batch(const am::IDurableRecordStore& store, std::string name) {
    const auto workflow = current_head(store, kWorkflow);
    const auto attempts = current_head(store, kAttempts);
    const auto authority = current_head(store, kAuthority);
    auto state = make_record(kWorkflow, workflow.next_sequence, {"owner/workflow-state", 1},
        {0x00, 0x7f, 0xff}, workflow.last_digest);
    auto attempt = make_record(kAttempts, attempts.next_sequence, {"owner/provider-attempt", 1},
        {0x00, 0x00, 0x80}, attempts.last_digest);
    return {{kScope, std::move(name)}, {workflow, attempts, authority}, {std::move(state), std::move(attempt)}};
}

void test_batch_membership_and_historical_reads() {
    am::InMemoryDurableRecordStore store({kScope});
    const auto empty_frontier = store.capture_frontier();
    const auto first = start_batch(store, "begin-operation");
    const auto initial_pin = store.capture_frontier();
    check(store.append_batch(first) == Status::Committed, "initial multi-stream batch");
    check(store.lookup_commit(first.id, {}, &empty_frontier).status == Read::NotFound,
        "pinned commit lookup hides later transaction");
    check(store.read_exact(first.appends[0].ref, {}, &empty_frontier).status == Read::NotFound,
        "pinned exact read hides later record");
    check(store.read_range(kWorkflow, 1, initial_pin).status == Read::NotFound,
        "empty snapshot remains empty");
    const auto first_pin = store.capture_frontier();

    auto interleaved = start_batch(store, "complete-operation");
    const auto later = make_record(kWorkflow, 3, {"owner/future-schema", 77}, {},
        interleaved.appends.front().content_digest);
    interleaved.appends.push_back(later);
    check(store.append_batch(interleaved) == Status::Committed, "interleaved per-stream sequences");
    const auto commit = store.lookup_commit(interleaved.id);
    check(commit.status == Read::Found && commit.commit.has_value(), "recover confirmed commit");
    check(commit.commit->expected_heads.size() == 3 &&
        commit.commit->expected_heads[2].stream == kAuthority &&
        commit.commit->expected_heads[2].next_sequence == 1, "original guard evidence kept");
    for(std::size_t index = 0; index < interleaved.appends.size(); ++index) {
        const auto original_ref = commit.commit->ordered_records.at(index);
        const auto exact = store.read_exact(original_ref);
        check(original_ref == interleaved.appends[index].ref && exact.status == Read::Found &&
            exact.record.has_value(), "original refs preserve caller append order");
        check(exact.record->envelope.canonical_payload == interleaved.appends[index].canonical_payload &&
            exact.record->envelope.content_digest == interleaved.appends[index].content_digest,
            "exact read preserves opaque schema/digest and binary bytes");
        check(exact.record->membership.batch == interleaved.id &&
            exact.record->membership.record_index == index && exact.record->membership.record_count == 3,
            "original membership includes other streams and unfiltered indices");
    }
    check(store.read_range(kWorkflow, 1, first_pin).records.size() == 1,
        "older frontier does not include subsequent commit");
    const auto pinned = store.capture_frontier();
    check(store.append_batch(start_batch(store, "after-pages")) == Status::Committed,
        "later appends cannot displace an existing range frontier");
    auto page = store.read_range(kWorkflow, 1, pinned, {2, 4096});
    check(page.status == Read::Partial && page.records.size() == 2 && page.next_sequence == 3,
        "range honors page item limit");
    page = store.read_range(kWorkflow, page.next_sequence.value(), pinned);
    check(page.status == Read::Found && !page.next_sequence && page.records.size() == 1 &&
        page.records.front().envelope.ref == later.ref, "next page bound to same retained frontier");
    check(current_head(store, kAuthority).next_sequence == 1, "guard-only stream never appended");

    am::InMemoryDurableRecordStore another({kScope});
    check(another.read_range(kWorkflow, 1, pinned).status == Read::InvalidFrontier &&
        store.read_range(kWorkflow, 1, {}).status == Read::InvalidFrontier,
        "foreign or empty pin refused");
    auto unowned = store.read_exact(first.appends[0].ref, {1, 0});
    check(unowned.status == Read::BudgetExhausted && !unowned.record, "zero byte budget is not unlimited");
    auto empty_page = store.read_range(kWorkflow, 1, pinned, {0, 4096});
    check(empty_page.status == Read::BudgetExhausted && empty_page.records.empty() &&
        empty_page.next_sequence == 1, "zero-item range leaves the seek position unchanged");
    const auto byte_limited = store.read_range(kWorkflow, 1, pinned, {3, 1});
    check(byte_limited.status == Read::BudgetExhausted && byte_limited.records.empty() &&
        byte_limited.next_sequence == 1, "oversized first record leaves the seek position unchanged");
    check(store.lookup_commit(interleaved.id, {1, 4096}).status == Read::BudgetExhausted,
        "lookup never returns a truncated batch receipt");
    check(store.lookup_commit(interleaved.id, {}, &first_pin).status == Read::NotFound,
        "commit membership is hidden before commit frontier");
}

void test_refusals_do_not_publish() {
    am::InMemoryDurableRecordStore store({kScope});
    const auto proposal = start_batch(store, "planned-transition");
    auto bad = proposal;
    bad.appends[1].canonical_payload[0] ^= 0x01;
    check(store.append_batch(bad) == Status::IntegrityMismatch, "malformed digest/bytes rejected");
    bad = proposal;
    bad.appends[1].predecessor = proposal.appends[0].content_digest;
    check(store.append_batch(bad) == Status::IntegrityMismatch, "unexpected predecessor rejected");
    bad = proposal;
    bad.appends[1].ref.sequence = 2;
    check(store.append_batch(bad) == Status::IntegrityMismatch, "missing stream position rejected");
    bad = proposal;
    bad.appends[1].content_digest.algorithm = static_cast<am::RecordDigestAlgorithm>(99);
    check(store.append_batch(bad) == Status::UnsupportedDigest,
        "unsupported verification algorithm is not malformed semantic payload");
    bad = proposal;
    bad.expected_heads.push_back(bad.expected_heads.front());
    check(store.append_batch(bad) == Status::InvalidRequest, "duplicate expected head rejected");
    bad = proposal;
    bad.expected_heads.erase(bad.expected_heads.begin() + 1);
    check(store.append_batch(bad) == Status::InvalidRequest, "every written stream requires a CAS operand");
    bad = proposal;
    bad.appends.clear();
    check(store.append_batch(bad) == Status::InvalidRequest, "empty append list rejected");
    bad = proposal;
    bad.appends[1].ref.stream.scope = am::ScopeId{"other-tenant"};
    check(store.append_batch(bad) == Status::InvalidRequest, "cross-scope append rejected");
    check(store.head(bad.appends[1].ref.stream).status == Read::InvalidRequest, "cross-scope read rejected");
    check(store.lookup_commit(proposal.id).status == Read::NotFound &&
        store.read_exact(proposal.appends[0].ref).status == Read::NotFound,
        "late validation failure published neither earlier record nor receipt");

    am::detail::RecordStoreTestAccess::fail_after_preparing(store, 1);
    bool injected = false;
    try { static_cast<void>(store.append_batch(proposal)); } catch(const std::bad_alloc&) { injected = true; }
    check(injected && store.lookup_commit(proposal.id).status == Read::NotFound &&
        store.read_exact(proposal.appends[0].ref).status == Read::NotFound &&
        current_head(store, kWorkflow).next_sequence == 1,
        "failure while preparing first stream leaves all live state unchanged");

    const auto authority = make_record(kAuthority, 1, {"owner/authority-evidence", 1}, {0x02});
    const am::RecordBatch grant{{kScope, "authority-update"}, {{kAuthority, 1, {}}}, {authority}};
    check(store.append_batch(grant) == Status::Committed, "advance guard-only stream separately");
    check(store.append_batch(proposal) == Status::Conflict &&
        store.lookup_commit(proposal.id).status == Read::NotFound &&
        current_head(store, kAttempts).next_sequence == 1,
        "stale guard-only expected head refuses every append");

    const auto stale_written = start_batch(store, "stale-written");
    const auto workflow_record = stale_written.appends.front();
    const am::RecordBatch advance{{kScope, "workflow-only"}, {stale_written.expected_heads.front()},
        {workflow_record}};
    check(store.append_batch(advance) == Status::Committed, "advance just one written stream");
    check(store.append_batch(stale_written) == Status::Conflict &&
        store.lookup_commit(stale_written.id).status == Read::NotFound &&
        current_head(store, kAttempts).next_sequence == 1, "one stale written head rejects the whole batch");

    const auto replacement = start_batch(store, proposal.id.name);
    check(store.append_batch(replacement) == Status::Committed, "refused IDs remain available");
    check(store.append_batch(replacement) == Status::Conflict, "identical duplicate is Conflict, not replay API");
    bad = replacement;
    bad.appends[1] = make_record(kAttempts, 1, {"owner/provider-attempt", 1}, {0x0f});
    check(store.append_batch(bad) == Status::Conflict && store.lookup_commit(bad.id).status == Read::Found,
        "same ID with different canonical bytes cannot mutate the existing commit");
    check(store.read_exact(bad.appends[1].ref).record->envelope.canonical_payload !=
        bad.appends[1].canonical_payload, "reconciliation compares original exact bytes");
}

void test_quotas_and_concurrent_writers() {
    am::RecordStoreOptions options{kScope};
    options.max_records = 1;
    am::InMemoryDurableRecordStore bounded(options);
    const auto too_many = start_batch(bounded, "atomic-quota");
    check(bounded.append_batch(too_many) == Status::ResourceLimit &&
        bounded.lookup_commit(too_many.id).status == Read::NotFound &&
        current_head(bounded, kAttempts).next_sequence == 1, "total record quota refuses whole batch");
    options.max_records = 10;
    options.max_batch_bytes = 16;
    am::InMemoryDurableRecordStore tiny_batch(options);
    check(tiny_batch.append_batch(start_batch(tiny_batch, "byte-quota")) == Status::ResourceLimit,
        "batch bytes bound includes metadata as well as payload");

    am::InMemoryDurableRecordStore store({kScope});
    const auto a = start_batch(store, "writer-a");
    const auto b = start_batch(store, "writer-b");
    auto first = std::async(std::launch::async, [&] { return store.append_batch(a); });
    auto second = std::async(std::launch::async, [&] { return store.append_batch(b); });
    const auto outcome_a = first.get();
    const auto outcome_b = second.get();
    check((outcome_a == Status::Committed && outcome_b == Status::Conflict) ||
        (outcome_b == Status::Committed && outcome_a == Status::Conflict), "one CAS winner");
    const auto& winning_id = outcome_a == Status::Committed ? a.id : b.id;
    const auto& losing_id = outcome_a == Status::Committed ? b.id : a.id;
    const auto workflow = store.read_exact({kWorkflow, 1});
    const auto attempt = store.read_exact({kAttempts, 1});
    check(workflow.record && attempt.record && workflow.record->membership.batch == winning_id &&
        attempt.record->membership.batch == winning_id && store.lookup_commit(losing_id).status == Read::NotFound,
        "concurrent publication cannot split membership across batches");
}

void test_digest_primitive() {
    const auto digest = am::digest_record_payload({"unrecognized-payload-profile", 9}, {});
    constexpr std::array<std::uint8_t, 32> kEmptySha256{{
        0xe3, 0xb0, 0xc4, 0x42, 0x98, 0xfc, 0x1c, 0x14, 0x9a, 0xfb, 0xf4, 0xc8, 0x99, 0x6f, 0xb9, 0x24,
        0x27, 0xae, 0x41, 0xe4, 0x64, 0x9b, 0x93, 0x4c, 0xa4, 0x95, 0x99, 0x1b, 0x78, 0x52, 0xb8, 0x55
    }};
    check(digest.bytes == kEmptySha256 && digest.profile.revision == 9, "empty binary SHA-256 golden vector");
    bool invalid = false;
    try {
        static_cast<void>(am::digest_record_payload({"payload", 1}, {nullptr, 1}));
    } catch(const std::invalid_argument&) {
        invalid = true;
    }
    check(invalid, "null nonempty borrowed view rejected");
}

} // namespace

int main() try {
    test_digest_primitive();
    test_batch_membership_and_historical_reads();
    test_refusals_do_not_publish();
    test_quotas_and_concurrent_writers();
    std::cout << "durable record memory reference controls: PASS\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
