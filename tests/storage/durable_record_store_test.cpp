#include <agent_memory/storage/DurableRecordStore.hpp>

#include "durable_record_store_conformance.hpp"

#include <array>
#include <chrono>
#include <condition_variable>
#include <future>
#include <iostream>
#include <limits>
#include <mutex>
#include <new>
#include <random>
#include <stdexcept>
#include <thread>
#include <utility>

namespace agent_memory::detail {
struct RecordStoreTestAccess final {
    static void fail_after_preparing(InMemoryDurableRecordStore& store, std::size_t count) {
        store.fail_after_preparing_records_for_test(count);
    }
    static void set_append_phase_hook(
        InMemoryDurableRecordStore& store,
        RecordStoreAppendPhaseHookForTest hook) noexcept {
        store.set_append_phase_hook_for_test(hook);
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

enum class AppendProbeMode { Writers, Reader };

struct AppendProbe final {
    std::mutex mutex;
    std::condition_variable changed;
    AppendProbeMode mode = AppendProbeMode::Writers;
    std::size_t before_lock = 0;
    bool writer_entered = false;
    bool release_writer = false;
    bool publication_locked = false;
    bool saw_pending_writer = false;
    bool timed_out = false;
};

AppendProbe* g_append_probe = nullptr;

void append_phase_probe(am::detail::RecordStoreAppendPhaseForTest phase) {
    auto* probe = g_append_probe;
    if(!probe) return;
    std::unique_lock<std::mutex> lock(probe->mutex);
    if(phase == am::detail::RecordStoreAppendPhaseForTest::BeforeLock) {
        const auto arrival = ++probe->before_lock;
        probe->changed.notify_all();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        if(probe->mode == AppendProbeMode::Writers) {
            // Both calls must start; release the second only once the first
            // holds the mutex at the publication boundary.
            if(!probe->changed.wait_until(lock, deadline, [&] {
                return probe->timed_out ||
                    (arrival == 1 ? probe->before_lock == 2 : probe->publication_locked);
            }))
                probe->timed_out = true;
        } else {
            probe->writer_entered = true;
            probe->changed.notify_all();
            if(!probe->changed.wait_until(lock, deadline, [&] { return probe->release_writer; }))
                probe->timed_out = true;
        }
    } else if(phase == am::detail::RecordStoreAppendPhaseForTest::WaitingForLock &&
              probe->mode == AppendProbeMode::Writers) {
        // The second call can attempt the mutex while the first call is
        // parked under it. A spurious try_lock failure outside that window
        // is not a contention witness.
        probe->saw_pending_writer = probe->publication_locked;
        probe->changed.notify_all();
    } else if(phase == am::detail::RecordStoreAppendPhaseForTest::BeforePublication &&
              probe->mode == AppendProbeMode::Writers) {
        // Hold the first writer in its critical section until the second
        // writer has demonstrably failed to acquire the mutex.
        probe->publication_locked = true;
        probe->changed.notify_all();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        if(!probe->changed.wait_until(lock, deadline, [&] {
            return probe->timed_out || probe->saw_pending_writer;
        }))
            probe->timed_out = true;
        probe->changed.notify_all();
    }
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

am::RecordFrontier capture(const am::IDurableRecordStore& store) {
    const auto result = store.capture_frontier();
    check(result.status == Read::Found && result.frontier.has_value(), "frontier must be found");
    return *result.frontier;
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
    const auto empty_frontier = capture(store);
    const auto first = start_batch(store, "begin-operation");
    const auto initial_pin = capture(store);
    check(store.append_batch(first) == Status::Committed, "initial multi-stream batch");
    check(store.lookup_commit(first.id, {}, &empty_frontier).status == Read::NotFound,
        "pinned commit lookup hides later transaction");
    check(store.read_exact(first.appends[0].ref, {}, &empty_frontier).status == Read::NotFound,
        "pinned exact read hides later record");
    check(store.read_range(kWorkflow, 1, initial_pin).status == Read::NotFound,
        "empty snapshot remains empty");
    const auto first_pin = capture(store);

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
    const auto pinned = capture(store);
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

    for(std::size_t point = 0; point <= proposal.appends.size() + 1; ++point) {
        am::detail::RecordStoreTestAccess::fail_after_preparing(store, point);
        bool injected = false;
        try { static_cast<void>(store.append_batch(proposal)); } catch(const std::bad_alloc&) { injected = true; }
        check(injected && store.lookup_commit(proposal.id).status == Read::NotFound &&
            store.read_exact(proposal.appends[0].ref).status == Read::NotFound &&
            store.read_exact(proposal.appends[1].ref).status == Read::NotFound &&
            current_head(store, kWorkflow).next_sequence == 1 &&
            current_head(store, kAttempts).next_sequence == 1,
            "failure before or after preparing staged records/receipt leaves all live state unchanged");
    }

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
    AppendProbe writer_probe;
    g_append_probe = &writer_probe;
    am::detail::RecordStoreTestAccess::set_append_phase_hook(store, append_phase_probe);
    auto first = std::async(std::launch::async, [&] { return store.append_batch(a); });
    auto second = std::async(std::launch::async, [&] { return store.append_batch(b); });
    const auto outcome_a = first.get();
    const auto outcome_b = second.get();
    am::detail::RecordStoreTestAccess::set_append_phase_hook(store, nullptr);
    g_append_probe = nullptr;
    check(!writer_probe.timed_out && writer_probe.before_lock == 2 &&
        writer_probe.saw_pending_writer, "writers did not overlap at the append phase gate");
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

am::RecordStoreIdentity store_identity(const char* name, std::uint8_t incarnation) {
    am::RecordStoreIdentity result{
        {"agent-memory", "local-test", "example-journals", "record-store", {}, {std::string{name}}}, {}};
    result.incarnation.front() = incarnation;
    return result;
}

void test_qualified_refs_and_frontier_results() {
    am::RecordStoreOptions options{kScope};
    const auto identity = store_identity("journal-a", 1);
    options.identity = identity;
    am::RecordFrontier retained_pin;
    am::ExactRecordResult retained_result;
    std::optional<am::RecordHistoricalFrontier> retained_anchor;
    const am::QualifiedRecordRef ref{identity, {kWorkflow, 1}};
    {
        am::InMemoryDurableRecordStore origin(options);
        const auto first = start_batch(origin, "first");
        check(origin.append_batch(first) == Status::Committed, "qualified root append");
        const auto receipt = origin.lookup_commit(first.id);
        check(receipt.commit && receipt.commit->publication_ordinal == 1, "original commit coordinate");
        retained_anchor = am::RecordHistoricalFrontier{identity, receipt.commit->batch,
            receipt.commit->publication_ordinal};
        retained_pin = capture(origin);
        auto second = start_batch(origin, "second");
        check(origin.append_batch(second) == Status::Committed, "later append");
        const auto resolved = origin.resolve_frontier(*retained_anchor);
        check(resolved.status == Read::Found && resolved.frontier &&
            origin.read_range(kWorkflow, 1, *resolved.frontier).records.size() == 1,
            "durable coordinate does not silently select latest");
        retained_result = origin.read_qualified(ref, {}, &*resolved.frontier);
        auto wrong = *retained_anchor;
        wrong.publication_ordinal = 2;
        check(origin.resolve_frontier(wrong).status == Read::InvalidFrontier,
            "matching batch but wrong ordinal refuses anchor");
        wrong.batch.name = "no-such-batch";
        check(origin.resolve_frontier(wrong).status == Read::NotFound,
            "verified complete instance can confirm missing anchor");
        wrong.publication_ordinal = 0;
        check(origin.resolve_frontier(wrong).status == Read::InvalidRequest,
            "zero ordinal cannot name a committed anchor");
        check(origin.capture_frontier({1, 0}).status == Read::BudgetExhausted &&
            origin.head(kWorkflow, {1, 4096, 0, 4096}).status == Read::BudgetExhausted &&
            origin.resolve_frontier(*retained_anchor, {1, 4096, 1, 1}).status == Read::BudgetExhausted,
            "capture, head and resolve expose budget refusal without evidence");
    }

    check(retained_result.record && retained_result.record->envelope.canonical_payload ==
        am::ByteBuffer({0x00, 0x7f, 0xff}), "owning result outlives store");
    for(const auto& other_identity : {store_identity("journal-a", 2), store_identity("journal-b", 1)}) {
        options.identity = other_identity;
        am::InMemoryDurableRecordStore replacement(options);
        check(replacement.append_batch(start_batch(replacement, "first")) == Status::Committed &&
            replacement.read_exact(ref.local).status == Read::Found,
            "different histories may have identical local positions and batch IDs");
        check(replacement.read_qualified(ref).status == Read::ForeignStore &&
            replacement.resolve_frontier(*retained_anchor).status == Read::ForeignStore &&
            replacement.read_range(kWorkflow, 1, retained_pin).status == Read::InvalidFrontier,
            "foreign store/reused logical name cannot substitute local history or open-instance pins");
    }
    am::InMemoryDurableRecordStore local_only({kScope});
    check(local_only.read_qualified(ref).status == Read::IncompatibleProfile &&
        local_only.resolve_frontier(*retained_anchor).status == Read::IncompatibleProfile,
        "unbound store does not resolve external evidence");
    options.identity = store_identity("invalid-incarnation", 0);
    bool invalid = false;
    try { am::InMemoryDurableRecordStore invalid_store(options); }
    catch(const std::invalid_argument&) { invalid = true; }
    check(invalid, "zero incarnation is not a store identity");
}

void test_each_quota_and_d1_profile_boundaries() {
    // Independent accounting for one scope/stream/batch/profile byte and one payload byte:
    // record = 150; receipt with commit coordinate = 134; batch key = 1; stream key = 34.
    constexpr std::size_t kSingleBatchCharge = 319;
    const am::ScopeId scope{"s"};
    const am::RecordStreamId stream{scope, "x"};
    const am::RecordBatch batch{{scope, "b"}, {{stream, 1, {}}},
        {make_record(stream, 1, {"p", 1}, {0x00})}};
    using Quota = std::size_t am::RecordStoreOptions::*;
    const std::array<std::pair<Quota, std::size_t>, 8> checks{{
        {&am::RecordStoreOptions::max_streams, 1},
        {&am::RecordStoreOptions::max_records, 1},
        {&am::RecordStoreOptions::max_commits, 1},
        {&am::RecordStoreOptions::max_record_bytes, 1},
        {&am::RecordStoreOptions::max_batch_records, 1},
        {&am::RecordStoreOptions::max_expected_heads, 1},
        {&am::RecordStoreOptions::max_batch_bytes, kSingleBatchCharge},
        {&am::RecordStoreOptions::max_retained_bytes, kSingleBatchCharge}
    }};
    for(const auto& [quota, boundary] : checks) {
        am::RecordStoreOptions accepted_options{scope};
        accepted_options.*quota = boundary;
        am::InMemoryDurableRecordStore accepted(accepted_options);
        check(accepted.append_batch(batch) == Status::Committed, "exact quota boundary must commit");
        accepted_options.*quota = boundary - 1;
        am::InMemoryDurableRecordStore refused(accepted_options);
        check(refused.append_batch(batch) == Status::ResourceLimit &&
            refused.lookup_commit(batch.id).status == Read::NotFound &&
            refused.read_exact(batch.appends.front().ref).status == Read::NotFound &&
            current_head(refused, stream).next_sequence == 1, "one quota alone refuses the entire batch");
    }

    am::test::check_record_charge_conformance([](const am::RecordStoreOptions& bounded, const auto& checks) {
        am::InMemoryDurableRecordStore store(bounded);
        checks([&](const auto& phase) { phase(store); });
    });

    am::InMemoryDurableRecordStore store({scope});
    auto invalid = batch;
    invalid.appends.front().ref.sequence = 0;
    check(store.append_batch(invalid) == Status::InvalidRequest, "sequence zero is malformed");
    invalid.appends.front().ref.sequence = (std::numeric_limits<std::uint64_t>::max)();
    check(store.append_batch(invalid) == Status::ResourceLimit, "reserved MAX is a profile refusal, not CAS conflict");
    const std::string binary_name = std::string(255, '\0') + static_cast<char>(0xff);
    const am::RecordStreamId binary_stream{scope, binary_name};
    auto out_of_profile = batch;
    out_of_profile.id.name = binary_name + 'x';
    check(store.append_batch(out_of_profile) == Status::InvalidRequest, "no truncation of long D1 batch IDs");
    check(store.head({scope, binary_name + 'x'}).status == Read::InvalidRequest,
        "no truncation of long D1 stream IDs");
    const am::RecordBatch boundary{{scope, binary_name}, {{binary_stream, 1, {}}},
        {make_record(binary_stream, 1, {binary_name, 1}, {0x90})}};
    check(store.append_batch(boundary) == Status::Committed &&
        store.lookup_commit(boundary.id).commit &&
        store.read_exact(boundary.appends.front().ref).record, "opaque 256-byte IDs and profile survive exactly");
}

void test_randomized_independent_state_model() {
    struct OracleRow final {
        am::RecordEnvelope envelope;
        am::RecordBatchMembership membership;
    };
    const std::array<am::RecordStreamId, 3> ids{{kWorkflow, kAttempts, kAuthority}};
    std::array<std::vector<OracleRow>, 3> histories;
    std::vector<am::RecordBatchId> committed;
    am::InMemoryDurableRecordStore store({kScope});
    std::mt19937 prng(0x5e64U);
    for(unsigned iteration = 0; iteration < 280; ++iteration) {
        const auto previous_pin = capture(store);
        const std::array<std::size_t, 3> previous_sizes{
            histories[0].size(), histories[1].size(), histories[2].size()};
        am::RecordBatch input{{kScope, "oracle-" + std::to_string(iteration)}, {}, {}};
        for(std::size_t stream = 0; stream < ids.size(); ++stream) {
            const auto& prior = histories[stream];
            input.expected_heads.push_back({ids[stream], prior.size() + 1,
                prior.empty() ? std::nullopt :
                    std::optional<am::QualifiedRecordDigest>(prior.back().envelope.content_digest)});
        }
        auto model_heads = input.expected_heads;
        std::vector<std::size_t> write_order;
        const auto count = 1U + prng() % 6U;
        for(unsigned j = 0; j < count; ++j) {
            const auto pick = static_cast<std::size_t>(prng() % ids.size());
            auto& tail = model_heads[pick];
            auto record = make_record(tail.stream, tail.next_sequence++, {"oracle-profile", 1U + prng() % 3U},
                {static_cast<std::uint8_t>(prng()), static_cast<std::uint8_t>(j)}, tail.last_digest);
            tail.last_digest = record.content_digest;
            input.appends.push_back(std::move(record));
            write_order.push_back(pick);
        }
        Status expected = Status::Committed;
        if(iteration % 11 == 0 && !committed.empty()) {
            input.id = committed.front();
            expected = Status::Conflict;
        } else if(iteration % 7 == 0) {
            ++input.expected_heads.back().next_sequence;
            expected = Status::Conflict;
        } else if(iteration % 5 == 0) {
            input.appends.back().canonical_payload[0] ^= 0x01;
            expected = Status::IntegrityMismatch;
        }
        check(store.append_batch(input) == expected, "model and implementation disagree on batch outcome");
        if(expected == Status::Committed) {
            committed.push_back(input.id);
            const auto receipt = store.lookup_commit(input.id);
            check(receipt.commit && receipt.commit->publication_ordinal == committed.size() &&
                receipt.commit->expected_heads.size() == input.expected_heads.size() &&
                receipt.commit->ordered_records.size() == write_order.size(),
                "model commit ordinal and guard count");
            for(std::size_t i = 0; i < input.expected_heads.size(); ++i) {
                const auto& actual = receipt.commit->expected_heads[i];
                const auto& original = input.expected_heads[i];
                check(actual.stream == original.stream && actual.next_sequence == original.next_sequence &&
                    actual.last_digest == original.last_digest, "model original guards");
            }
            for(std::size_t i = 0; i < write_order.size(); ++i) {
                check(receipt.commit->ordered_records[i] == input.appends[i].ref, "model original member order");
                histories[write_order[i]].push_back({input.appends[i], {input.id, i, write_order.size()}});
            }
        }
        for(std::size_t i = 0; i < histories.size(); ++i) {
            check(current_head(store, ids[i]).next_sequence == histories[i].size() + 1, "model latest head");
            const auto pin = capture(store);
            const auto old_cut = store.read_range(ids[i], previous_sizes[i] + 1, previous_pin);
            check(old_cut.status == Read::NotFound, "model historical cut excludes later writes");
            if(histories[i].empty()) continue;
            const auto& wanted = histories[i][prng() % histories[i].size()];
            const auto actual = store.read_exact(wanted.envelope.ref, {}, &pin);
            check(actual.record && actual.record->membership.batch == wanted.membership.batch &&
                actual.record->membership.record_index == wanted.membership.record_index &&
                actual.record->membership.record_count == wanted.membership.record_count &&
                actual.record->envelope.canonical_payload == wanted.envelope.canonical_payload &&
                actual.record->envelope.content_digest == wanted.envelope.content_digest,
                "model exact member and opaque bytes");
        }
    }
}

void test_concurrent_reader_sees_one_publication_cut() {
    am::InMemoryDurableRecordStore store({kScope});
    const auto batch = start_batch(store, "reader-writer");
    AppendProbe reader_probe;
    reader_probe.mode = AppendProbeMode::Reader;
    g_append_probe = &reader_probe;
    am::detail::RecordStoreTestAccess::set_append_phase_hook(store, append_phase_probe);
    auto writer = std::async(std::launch::async, [&] {
        return store.append_batch(batch);
    });
    {
        std::unique_lock<std::mutex> lock(reader_probe.mutex);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        check(reader_probe.changed.wait_until(lock, deadline, [&] { return reader_probe.writer_entered; }),
            "writer did not reach the pre-lock gate");
    }
    // The writer is deliberately parked before acquiring the store mutex.  A
    // pre-commit pin must remain empty while the pending writer is blocked.
    const auto before = capture(store);
    check(store.read_exact(batch.appends.front().ref, {}, &before).status == Read::NotFound,
        "pre-commit pin observed a pending writer");
    {
        std::lock_guard<std::mutex> lock(reader_probe.mutex);
        reader_probe.release_writer = true;
    }
    reader_probe.changed.notify_all();
    check(writer.get() == Status::Committed, "concurrent writer commits");
    am::detail::RecordStoreTestAccess::set_append_phase_hook(store, nullptr);
    g_append_probe = nullptr;
    check(!reader_probe.timed_out, "reader/writer phase latch timed out");
    const auto after = capture(store);
    check(store.read_exact(batch.appends.front().ref, {}, &before).status == Read::NotFound &&
        store.read_exact(batch.appends.back().ref, {}, &before).status == Read::NotFound &&
        store.lookup_commit(batch.id, {}, &before).status == Read::NotFound &&
        store.read_exact(batch.appends.front().ref, {}, &after).status == Read::Found &&
        store.read_exact(batch.appends.back().ref, {}, &after).status == Read::Found &&
        store.lookup_commit(batch.id, {}, &after).status == Read::Found,
        "old and new pins did not expose distinct complete publication cuts");
}

void test_digest_primitive() {
    const auto digest = am::digest_record_payload({"unrecognized-payload-profile", 9}, {});
    constexpr std::array<std::uint8_t, 32> kEmptySha256{{
        0xe3, 0xb0, 0xc4, 0x42, 0x98, 0xfc, 0x1c, 0x14, 0x9a, 0xfb, 0xf4, 0xc8, 0x99, 0x6f, 0xb9, 0x24,
        0x27, 0xae, 0x41, 0xe4, 0x64, 0x9b, 0x93, 0x4c, 0xa4, 0x95, 0x99, 0x1b, 0x78, 0x52, 0xb8, 0x55
    }};
    check(digest.bytes == kEmptySha256 && digest.profile.revision == 9, "empty binary SHA-256 golden vector");
    constexpr std::array<std::uint8_t, 6> kBinary{{0x00, 0x7f, 0x80, 0xff, 0x00, 0x01}};
    // Independent SHA-256 of hex 007f80ff0001.
    constexpr std::array<std::uint8_t, 32> kBinarySha256{{
        0xfa, 0xae, 0x7e, 0x7e, 0x6a, 0x98, 0x7d, 0xc1, 0xb3, 0x44, 0xc8, 0xe8, 0x44, 0x52, 0x1f, 0xcf,
        0xcc, 0xff, 0x79, 0xc1, 0x2e, 0x48, 0x51, 0x3b, 0xfa, 0xb4, 0x66, 0x0f, 0x93, 0x56, 0x59, 0x68
    }};
    check(am::digest_record_payload({"opaque-sample", 1}, {kBinary.data(), kBinary.size()}).bytes ==
            kBinarySha256, "opaque binary SHA-256 golden vector");
    bool invalid = false;
    try {
        static_cast<void>(am::digest_record_payload({"payload", 1}, {nullptr, 1}));
    } catch(const std::invalid_argument&) {
        invalid = true;
    }
    check(invalid, "null nonempty borrowed view rejected");
}

void test_complete_recovery_reference() {
    using Recovery = am::RecordRecoveryStatus;
    const am::RecordStoreIdentity identity{
        {"reference", "local", "tests", "recovery", std::nullopt, am::ExternalObjectKey{"journal"}}, {2}};
    am::RecordStoreOptions options{kScope};
    options.identity = identity;
    am::InMemoryDurableRecordStore store(options);
    const am::RecordRecoveryRequest request{identity, {kAttempts, kAuthority, kWorkflow}};
    const auto empty = store.recover_journal(request);
    check(empty.status == Recovery::Complete && empty.evidence && !empty.evidence->anchor &&
        empty.evidence->committed_records == 0 && empty.evidence->committed_batches == 0,
        "empty audit was not a verified empty journal");
    const auto proposal = start_batch(store, "opaque-batch");
    check(store.append_batch(proposal) == Status::Committed, "recovery seed");
    const auto result = store.recover_journal(request);
    check(result.status == Recovery::Complete && result.evidence && result.evidence->anchor &&
        result.evidence->anchor->batch == proposal.id && result.evidence->committed_records == 2 &&
        result.evidence->committed_batches == 1 && result.evidence->stream_heads[1].stream == kAuthority &&
        result.evidence->stream_heads[1].next_sequence == 1, "audit lost known original member or guard");
    auto refused = request;
    refused.max_work_items = 1;
    const auto limited = store.recover_journal(refused);
    check(limited.status == Recovery::BudgetExhausted && !limited.evidence, "truncated audit claimed evidence");
    am::InMemoryDurableRecordStore unbound({kScope});
    check(unbound.recover_journal(request).status == Recovery::IncompatibleProfile,
        "unbound R1 produced qualified recovery evidence");
}

} // namespace

int main() try {
    am::RecordStoreOptions options{kScope};
    options.identity = store_identity("conformance", 1);
    am::InMemoryDurableRecordStore conformance(options);
    am::test::check_record_store_conformance(conformance, kScope, *options.identity);
    test_digest_primitive();
    test_complete_recovery_reference();
    test_batch_membership_and_historical_reads();
    test_refusals_do_not_publish();
    test_quotas_and_concurrent_writers();
    test_qualified_refs_and_frontier_results();
    test_each_quota_and_d1_profile_boundaries();
    test_randomized_independent_state_model();
    test_concurrent_reader_sees_one_publication_cut();
    std::cout << "durable record memory reference controls: PASS\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
