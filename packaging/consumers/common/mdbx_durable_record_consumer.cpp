#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <mdbx_containers/common.hpp>

#include <filesystem>
#include <iostream>

int main(int argc, char** argv) try {
    namespace am = agent_memory;
    namespace ex = am::experimental;
    if (argc != 2 || !std::filesystem::is_directory(argv[1])) return 1;

    const am::ScopeId scope{"installed-record-fixture"};
    const am::RecordStreamId stream{scope, "stream"};
    const am::RecordBatchId batch_id{scope, "batch"};
    const am::RecordRef ref{stream, 1};
    const am::ByteBuffer payload{0x00, 0x80, 0xff};
    const auto digest = am::digest_record_payload({"installed-opaque", 1}, {payload.data(), payload.size()});

    mdbxc::Config config;
    config.pathname = (std::filesystem::path{argv[1]} / "record-profile.mdbx").string();
    if (std::filesystem::exists(config.pathname)) return 1;
    config.page_size = 4096;
    config.max_dbs = 19;
    ex::MdbxDurableRecordOptions options;
    options.table_prefix = "am_installed";
    options.identity = {{"test", "local", "installed", "r2", std::nullopt, {std::uint64_t{1}}}, {1}};
    options.limits.scope = scope;
    {
        options.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
        ex::MdbxDurableRecordStore store(options, ex::RecordProfileOpenMode::CreateOnly);
        const am::RecordBatch batch{batch_id, {{stream, 1, std::nullopt}},
            {{ref, digest, payload, std::nullopt}}};
        if (store.append_batch(batch) != am::RecordMutationStatus::Committed) return 1;
    }
    options.context.reset();
    options.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    ex::MdbxDurableRecordStore reopened(options, ex::RecordProfileOpenMode::ExistingOnly);
    const auto frontier = reopened.resolve_frontier({options.identity, batch_id, 1});
    if (!frontier.frontier) return 1;
    const auto audit = reopened.recover_journal({options.identity, {stream}});
    if (audit.status != am::RecordRecoveryStatus::Complete || !audit.evidence || !audit.evidence->anchor ||
        !(*audit.evidence->anchor == am::RecordHistoricalFrontier{options.identity, batch_id, 1}) ||
        audit.evidence->committed_records != 1 || audit.evidence->committed_batches != 1) return 1;
    const auto read = reopened.read_qualified({options.identity, ref}, {}, &audit.evidence->frontier);
    return read.record && read.record->envelope.canonical_payload == payload ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
