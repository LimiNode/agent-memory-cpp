#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <mdbx_containers/common.hpp>

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace am = agent_memory;
namespace ex = am::experimental;
using Read = am::RecordReadStatus;
using Write = am::RecordMutationStatus;

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

const am::ScopeId scope{"r2-recovery-fixture"};
const am::RecordStreamId workflow{scope, "workflow"};
const am::RecordStreamId attempt{scope, "attempt"};
const am::RecordStreamId authority{scope, "authority"};
const am::RecordStreamId unexpected{scope, "other-owner-stream"};

ex::MdbxDurableRecordOptions options(const std::filesystem::path& path) {
    mdbxc::Config config;
    config.pathname = path.string();
    config.max_dbs = 32;
    config.relative_to_exe = false;
    config.no_subdir = true;
    config.page_size = 4096;
    ex::MdbxDurableRecordOptions result;
    result.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    result.table_prefix = "recovery";
    result.identity = am::RecordStoreIdentity{
        {"recovery", "local", "qualification", "record-store", std::nullopt,
            am::ExternalObjectKey{"fixture"}},
        {7}};
    result.limits.scope = scope;
    result.limits.max_streams = 4;
    result.limits.max_records = 32;
    result.limits.max_commits = 8;
    result.limits.max_record_bytes = 128;
    result.limits.max_batch_records = 4;
    result.limits.max_expected_heads = 4;
    result.limits.max_batch_bytes = 4096;
    result.limits.max_retained_bytes = 64U * 1024U;
    result.limits.identity = result.identity;
    result.max_guard_rows = 4096;
    result.max_guard_bytes = 2U * 1024U * 1024U;
    return result;
}

am::RecordEnvelope record(const am::RecordStreamId& stream, std::uint64_t sequence,
                          std::uint8_t marker, std::optional<am::QualifiedRecordDigest> predecessor = {}) {
    am::ByteBuffer payload{marker, 0x00, 0xff, static_cast<std::uint8_t>(sequence)};
    const auto digest = am::digest_record_payload({"recovery-fixture", 1}, {payload.data(), payload.size()});
    return {{stream, sequence}, digest, std::move(payload), std::move(predecessor)};
}

std::size_t verify_retained_proposals(const am::IDurableRecordStore& store,
                                      const std::vector<am::RecordBatch>& proposals) {
    const auto current = store.capture_frontier();
    require(current.status == Read::Found && current.frontier, "capture reconciliation frontier");
    std::size_t visited_records = 0;
    std::uint64_t previous_ordinal = 0;
    for (const auto& proposal : proposals) {
        const auto receipt = store.lookup_commit(proposal.id, {}, &*current.frontier);
        require(receipt.status == Read::Found && receipt.commit, "receipt missing at recovery frontier");
        require(receipt.commit->publication_ordinal == previous_ordinal + 1U,
            "unexpected ordinal in retained proposals");
        previous_ordinal = receipt.commit->publication_ordinal;
        require(receipt.commit->ordered_records.size() == proposal.appends.size() &&
                receipt.commit->expected_heads.size() == proposal.expected_heads.size(),
                "receipt coverage count mismatch");
        for (std::size_t index = 0; index < proposal.expected_heads.size(); ++index) {
            const auto& original = proposal.expected_heads[index];
            const auto& observed = receipt.commit->expected_heads[index];
            require(observed.stream == original.stream && observed.next_sequence == original.next_sequence &&
                observed.last_digest == original.last_digest, "recovery guard operand mismatch");
        }
        for (std::size_t index = 0; index < proposal.appends.size(); ++index) {
            const auto& original = proposal.appends[index];
            require(receipt.commit->ordered_records[index] == original.ref, "recovery member order mismatch");
            const auto exact = store.read_exact(original.ref, {}, &*current.frontier);
            require(exact.status == Read::Found && exact.record, "recovery member missing");
            require(exact.record->membership.batch == proposal.id &&
                    exact.record->membership.record_index == index &&
                    exact.record->membership.record_count == proposal.appends.size() &&
                    exact.record->envelope.content_digest == original.content_digest &&
                    exact.record->envelope.predecessor == original.predecessor &&
                    exact.record->envelope.canonical_payload == original.canonical_payload,
                    "recovery member evidence mismatch");
            ++visited_records;
        }
    }
    return visited_records;
}

void verify_historical_cut(const am::IDurableRecordStore& store,
                           const am::RecordStoreIdentity& identity,
                           const std::vector<am::RecordBatch>& proposals) {
    const am::RecordHistoricalFrontier historical{identity, proposals.front().id, 1};
    const auto resolved = store.resolve_frontier(historical);
    require(resolved.status == Read::Found && resolved.frontier, "historical recovery anchor");
    require(store.read_exact(proposals.back().appends.front().ref, {}, &*resolved.frontier).status == Read::NotFound,
            "historical recovery anchor admitted a later record");
    auto foreign = identity;
    foreign.incarnation[0] = 8;
    require(store.resolve_frontier({foreign, proposals.front().id, 1}).status == Read::ForeignStore,
            "foreign recovery anchor was accepted");
    auto limits = am::RecordReadLimits{};
    limits.max_work_items = 0;
    require(store.resolve_frontier(historical, limits).status == Read::BudgetExhausted,
            "historical anchor lookup ignored the work ceiling");
}

} // namespace

int main(int argc, char** argv) try {
    require(argc == 2, "expected an isolated fixture directory");
    const auto path = std::filesystem::path{argv[1]} / "recovery.mdbx";

    const am::RecordStreamHead w0{workflow, 1, std::nullopt};
    const am::RecordStreamHead a0{attempt, 1, std::nullopt};
    const am::RecordStreamHead g0{authority, 1, std::nullopt};
    const auto w1 = record(workflow, 1, 0x10);
    const auto a1 = record(attempt, 1, 0x11);
    const auto w2 = record(workflow, 2, 0x20, w1.content_digest);
    const auto a2 = record(attempt, 2, 0x21, a1.content_digest);
    const std::vector<am::RecordBatch> proposals{
        {{scope, "first"}, {w0, a0, g0}, {w1, a1}},
        {{scope, "second"}, {{workflow, 2, w1.content_digest}, {attempt, 2, a1.content_digest}, g0}, {a2, w2}}};
    const am::RecordBatch other{{scope, "unexpected"}, {{unexpected, 1, std::nullopt}},
        {record(unexpected, 1, 0x30)}};

    {
        const auto config = options(path);
        am::InMemoryDurableRecordStore reference(config.limits);
        ex::MdbxDurableRecordStore durable(config, ex::RecordProfileOpenMode::CreateOnly);
        for (auto* store : std::vector<am::IDurableRecordStore*>{&reference, &durable}) {
            for (const auto& proposal : proposals)
                require(store->append_batch(proposal) == Write::Committed, "fixture batch not committed");
            require(verify_retained_proposals(*store, proposals) == 4, "known members not verified");
            verify_historical_cut(*store, config.identity, proposals);

            require(store->append_batch(other) == Write::Committed, "unexpected-stream control did not append");
            require(verify_retained_proposals(*store, proposals) == 4,
                "unrelated stream changed the original proposal evidence");
            require(store->lookup_commit(other.id).status == Read::Found,
                "unexpected commit should exist outside retained proposals");
        }
    }
    {
        const auto config = options(path);
        const ex::MdbxDurableRecordStore reopened(config, ex::RecordProfileOpenMode::ExistingOnly);
        require(verify_retained_proposals(reopened, proposals) == 4, "reopen changed proposal evidence");
        verify_historical_cut(reopened, config.identity, proposals);
        require(reopened.lookup_commit(other.id).status == Read::Found, "reopen hid unrelated commit");
    }

    std::cout << "retained_proposals_verified=2 receipts,4 records; whole_journal_recovery=unproven\n";
    std::cout << "unexpected_stream_control=known-proposal checks pass but omit another valid commit\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << "r2 recovery evidence fixture: " << error.what() << '\n';
    return 1;
}
