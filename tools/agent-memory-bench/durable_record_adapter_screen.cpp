#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// Standalone, single-writer same-provider adapter comparison. Never target
// a user database: create a fresh directory or fail before opening MDBX.
namespace {
namespace am = agent_memory;
namespace ex = am::experimental;
using Clock = std::chrono::steady_clock;
using Samples = std::vector<std::int64_t>;
constexpr std::uint64_t kRecords = 96;
constexpr int kRepeats = 101;

void require(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

template<typename Work>
void measure(Samples& durations, Work&& work) {
    const auto start = Clock::now();
    work();
    durations.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
}

void report(const char* label, Samples& samples) {
    std::sort(samples.begin(), samples.end());
    std::cout << "{\"case\":\"" << label << "\",\"count\":" << samples.size()
              << ",\"median_us\":" << samples[(samples.size() - 1) / 2] / 1000.0
              << ",\"p95_us\":" << samples[(samples.size() * 95 + 99) / 100 - 1] / 1000.0 << "}\n";
}
} // namespace

int main(int argc, char** argv) try {
    require(argc == 2 && std::filesystem::create_directory(argv[1]), "expected a fresh output directory");
    const am::ScopeId scope{"adapter-screen"};
    const am::RecordStreamId stream{scope, "workflow"}, guard{scope, "guard"};
    mdbxc::Config config;
    config.pathname = (std::filesystem::absolute(argv[1]) / "journal.mdbx").string();
    config.relative_to_exe = false;
    config.no_subdir = true;
    config.max_dbs = 32;
    config.page_size = 4096;
    ex::MdbxDurableRecordOptions options;
    options.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    options.table_prefix = "fixture";
    options.identity = {{"test", "local", "screen", "runtime-profile", {}, {std::uint64_t{1}}}, {1}};
    options.limits.scope = scope;
    options.limits.max_commits = kRecords;
    options.limits.max_records = kRecords;
    ex::MdbxDurableRecordStore store(options, ex::RecordProfileOpenMode::CreateOnly);
    Samples append, exact, range, head;
    am::RecordStreamHead previous{stream, 1, {}};
    for(std::uint64_t sequence = 1; sequence <= kRecords; ++sequence) {
        am::ByteBuffer payload(256, static_cast<std::uint8_t>(sequence));
        auto digest = am::digest_record_payload({"fixture.blob", 1}, {payload.data(), payload.size()});
        am::RecordBatch batch{{scope, "batch-" + std::to_string(sequence)}, {previous, {guard, 1, {}}},
            {{{stream, sequence}, digest, std::move(payload), previous.last_digest}}};
        measure(append, [&] {
            require(store.append_batch(batch) == am::RecordMutationStatus::Committed, "append refused");
        });
        previous = {stream, sequence + 1, digest};
    }

    const auto pin = store.capture_frontier();
    require(pin.frontier.has_value(), "frontier unavailable");
    for(int repeat = 0; repeat != kRepeats; ++repeat) {
        measure(exact, [&] {
            auto result = store.read_exact({stream, kRecords});
            require(result.record && result.record->envelope.canonical_payload.size() == 256 &&
                    result.record->envelope.canonical_payload.back() == kRecords, "wrong final record");
        });
        measure(range, [&] {
            auto result = store.read_range(stream, 1, *pin.frontier, {32});
            require(result.status == am::RecordReadStatus::Partial && result.records.size() == 32 &&
                    result.next_sequence == 33, "wrong first page");
        });
        measure(head, [&] {
            auto result = store.head(stream);
            require(result.head && result.head->next_sequence == kRecords + 1, "wrong head");
        });
    }
    report("append", append);
    report("exact_last", exact);
    report("pinned_first_32", range);
    report("head", head);
    return 0;
} catch(const std::exception& error) {
    std::cerr << "record screen: " << error.what() << '\n';
    return 1;
}
