/// \file unsupported_sync_reproducer.cpp
/// \brief Historical negative control only. Build against the pre-gate tree as documented.
/// A sync-ON Agent Memory build must now fail at the public context boundary.

#include <agent_memory/infrastructure/mdbx/MdbxConversationImportSink.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <cstdio>
#include <filesystem>
#include <stdexcept>

#if !MDBXC_SYNC_ENABLED
#error "This negative control requires a consistently sync-enabled historical build"
#endif

namespace {
class Capture final : public mdbxc::sync::FullChangeSyncCaptureSink {
  public:
    void record_change_op(MDBX_txn*, const mdbxc::sync::ChangeOp&) override { ++recorded; }
    void flush_in_txn(MDBX_txn*) override { ++flushed; }
    unsigned recorded = 0;
    unsigned flushed = 0;
};

void require(bool ok) {
    if(!ok) throw std::runtime_error("unexpected sync boundary result");
}
} // namespace

int main() {
    namespace am = agent_memory;
    Capture capture;
    mdbxc::Config config;
    config.pathname = "unsupported-sync-control.mdbx";
    require(!std::filesystem::exists(config.pathname));
    config.max_dbs = 96;
    config.size_now = config.size_lower = config.growth_step = 1024 * 1024;
    config.size_upper = 64 * 1024 * 1024;
    config.shrink_threshold = 0;
    const auto connection = mdbxc::Connection::create(config);
    const auto context = am::MdbxStorageContext::attach(connection);
    mdbxc::KeyValueTable<int, int> control(connection, "managed");
    am::ConversationDurableProfileOptions profile{
        "capture_probe", {8, 32, 4, 16777216, 32, 16777216},
        static_cast<std::uint64_t>(config.size_upper), static_cast<std::uint64_t>(config.growth_step)};
    profile.other_profile_peak_dbis = 1;
    auto sink = am::create_mdbx_conversation_import_sink(context, profile);
    connection->attach_sync_capture(&capture);
    control.insert(1, 7);
    require(control.at(1) == 7 && capture.recorded == 1 && capture.flushed == 1);
    std::printf("managed insert: recorded=%u flush=%u\n", capture.recorded, capture.flushed);
    capture.recorded = capture.flushed = 0;
    const am::ConversationStoreAccess access{am::ScopeId{"fixture"}, "host"};
    const am::ConversationRef ref{"capture_probe", am::ConversationId{std::uint64_t{1}}};
    const auto result = sink->create_conversation(access, ref);
    require(result.status == am::ConversationWriteStatus::Applied && result.commit_generation == 1);
    std::printf("conversation create: recorded=%u flush=%u\n", capture.recorded, capture.flushed);
    require(capture.recorded == 0 && capture.flushed == 1);
    connection->attach_sync_capture(nullptr);
    sink.reset();
    sink = am::open_mdbx_conversation_import_sink(context, profile);
    require(sink->create_conversation(access, ref).status == am::ConversationWriteStatus::NoChange);
    std::puts("reopen: committed conversation present");
}
