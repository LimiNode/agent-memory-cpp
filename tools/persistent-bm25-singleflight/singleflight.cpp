#include <agent_memory/infrastructure/mdbx/MdbxPersistentLexicalCandidateAdapter.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxPersistentLexicalIndex.hpp>
#include <agent_memory/lexical/StandardTokenizer.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include "profile.hpp"
#include "shared_rank.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <future>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <psapi.h>
#include <windows.h>
#endif

static_assert(__cplusplus == 201703L, "This runner requires C++17.");

namespace {

namespace fs = std::filesystem;
using namespace agent_memory;
using namespace agent_memory::persistent_bm25_research;
using Clock = std::chrono::steady_clock;

const ScopeId kScope{"singleflight"};
constexpr auto kTablePrefix = "singleflight";
constexpr auto kQueryText = "rare";
constexpr std::uint32_t kForcedDelayMs = 150;
constexpr std::array<std::size_t, 4> kReaders{{1, 4, 8, 16}};
constexpr std::array<std::size_t, 3> kWriterRates{{0, 1, 10}};

void require(const bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

LexicalIndexDescriptor descriptor() {
    std::array<std::uint8_t, 16> epoch{};
    epoch.front() = 61;
    return LexicalIndexDescriptor{
        LexicalIndexDescriptorRef{kScope, ProjectionKind::Original,
                                  LexicalStatisticsEpoch{epoch}},
        "original", 1, "standard-v1", "lowercase-v1", {1}};
}

using Context = std::shared_ptr<MdbxStorageContext>;

FlatLexicalUnitInput input(const std::uint64_t id, const std::uint64_t revision = 1) {
    std::vector<std::string> terms{"common", "common"};
    if(id % 2 == 1) terms.push_back("odd");
    if(id % 16 == 1) terms.push_back("rare");
    terms.resize(8U + static_cast<std::size_t>(id % 4) * 4U, "filler");
    return FlatLexicalUnitInput{
        kScope, KnowledgeUnitId{id}, ProjectionKind::Original,
        ResourceId{"resource-" + std::to_string(id)}, revision, revision,
        ProjectionVersionRef{revision, revision, 1, "singleflight-v1"},
        std::move(terms)
    };
}

FlatLexicalExpectedState expected_state(const FlatLexicalUnitInput& value) {
    return {value.unit_id, value.resource_generation, value.unit_revision,
            value.projection_version};
}

MdbxPersistentLexicalIndexOptions index_options(const Context& context) {
    MdbxPersistentLexicalIndexOptions result;
    result.context = context;
    result.table_prefix = kTablePrefix;
    result.descriptor = descriptor();
    return result;
}

PersistentLexicalCandidateOptions rank_options(const std::size_t units) {
    PersistentLexicalCandidateOptions result;
    result.max_candidates = units;
    result.max_postings_per_term = units;
    result.scoring = PersistentLexicalScoring::Bm25;
    return result;
}

RetrievalQuery query() {
    RetrievalQuery result;
    result.text = kQueryText;
    result.limit = 10;
    return result;
}

std::uint64_t transaction_id(const mdbxc::Transaction& transaction) {
    const auto id = mdbx_txn_id(transaction.handle());
    require(id != 0, "inactive read transaction");
    return id;
}

struct Metrics final {
    std::atomic<std::uint64_t> requests{0};
    std::atomic<std::uint64_t> hits{0};
    std::atomic<std::uint64_t> misses{0};
    std::atomic<std::uint64_t> fill_attempts{0};
    std::atomic<std::uint64_t> published{0};
    std::atomic<std::uint64_t> coalesced_waiters{0};
    std::atomic<std::uint64_t> stale_aborts{0};
    std::atomic<std::uint64_t> duplicate_entries{0};
    std::atomic<std::uint64_t> failures{0};
    std::atomic<std::uint64_t> successes{0};
    std::uint64_t peak_rss_bytes = 0;
};

struct Entry final {
    std::uint64_t snapshot_id;
    FlatLexicalIndex index;
    LexicalReadFrontier frontier;

    Entry(const std::uint64_t id, FlatLexicalIndex value,
          LexicalReadFrontier observed)
        : snapshot_id(id), index(std::move(value)),
          frontier(std::move(observed)) {}
};

struct View final {
    std::shared_ptr<const Entry> owner;
    mdbxc::Transaction pin;
    const FlatLexicalIndex& index;
    const LexicalReadFrontier& frontier;

    View(std::shared_ptr<const Entry> value, mdbxc::Transaction transaction)
        : owner(std::move(value)), pin(std::move(transaction)),
          index(owner->index), frontier(owner->frontier) {}
};

class ResearchCache final {
public:
    ResearchCache(Context context, MdbxPersistentLexicalIndex& index,
                  const bool single_flight, Metrics& metrics)
        : context_(std::move(context)), index_(index),
          single_flight_(single_flight), metrics_(metrics) {}

    View read(bool& hit, bool& coalesced) {
        metrics_.requests.fetch_add(1, std::memory_order_relaxed);
        hit = false;
        coalesced = false;
        auto current = std::optional<mdbxc::Transaction>(
            std::in_place,
            context_->connection()->transaction(mdbxc::TransactionMode::READ_ONLY));
        const auto id = transaction_id(*current);
        std::shared_future<std::shared_ptr<const Entry>> future;
        bool leader = !single_flight_;
        std::optional<std::promise<std::shared_ptr<const Entry>>> promise;
        {
            std::lock_guard<std::mutex> guard{mutex_};
            if(entry_ && entry_->snapshot_id == id) {
                hit = true;
                metrics_.hits.fetch_add(1, std::memory_order_relaxed);
                return View{entry_, std::move(*current)};
            }
            if(single_flight_ && flight_.valid() && flight_id_ == id) {
                coalesced = true;
                future = flight_;
                metrics_.coalesced_waiters.fetch_add(1, std::memory_order_relaxed);
            } else if(single_flight_) {
                promise.emplace();
                future = promise->get_future().share();
                flight_ = future;
                flight_id_ = id;
                leader = true;
                metrics_.fill_attempts.fetch_add(1, std::memory_order_relaxed);
            } else {
                metrics_.fill_attempts.fetch_add(1, std::memory_order_relaxed);
            }
        }
        current.reset();
        metrics_.misses.fetch_add(1, std::memory_order_relaxed);

        if(!leader) {
            try {
                auto value = future.get();
                auto validated = context_->connection()->transaction(
                    mdbxc::TransactionMode::READ_ONLY);
                require(transaction_id(validated) == id,
                    "single-flight waiter observed a changed snapshot");
                hit = true;
                metrics_.hits.fetch_add(1, std::memory_order_relaxed);
                return View{std::move(value), std::move(validated)};
            } catch(...) {
                metrics_.stale_aborts.fetch_add(1, std::memory_order_relaxed);
                throw;
            }
        }

        try {
            auto value = fill_value(id);
            if(promise) promise->set_value(value);
            {
                std::lock_guard<std::mutex> guard{mutex_};
                if(entry_) metrics_.duplicate_entries.fetch_add(1, std::memory_order_relaxed);
                entry_ = value;
                metrics_.published.fetch_add(1, std::memory_order_relaxed);
                if(single_flight_) flight_ = {};
            }
            auto validated = context_->connection()->transaction(
                mdbxc::TransactionMode::READ_ONLY);
            require(transaction_id(validated) == id,
                "single-flight leader observed a changed snapshot");
            return View{std::move(value), std::move(validated)};
        } catch(...) {
            if(promise) {
                try { promise->set_exception(std::current_exception()); } catch(...) {}
            }
            {
                std::lock_guard<std::mutex> guard{mutex_};
                if(single_flight_) flight_ = {};
            }
            metrics_.stale_aborts.fetch_add(1, std::memory_order_relaxed);
            throw;
        }
    }

private:
    std::shared_ptr<const Entry> fill_value(const std::uint64_t id) {
        auto snapshot = index_.read_snapshot();
        snapshot.read_transaction_owner.reset();
        std::this_thread::sleep_for(std::chrono::milliseconds(kForcedDelayMs));
        auto validated = context_->connection()->transaction(
            mdbxc::TransactionMode::READ_ONLY);
        require(transaction_id(validated) == id,
            "single-flight fill observed a committed snapshot change");
        return std::make_shared<const Entry>(
            id, std::move(snapshot.index), std::move(snapshot.frontier));
    }

    Context context_;
    MdbxPersistentLexicalIndex& index_;
    bool single_flight_;
    Metrics& metrics_;
    std::mutex mutex_;
    std::shared_ptr<const Entry> entry_;
    std::shared_future<std::shared_ptr<const Entry>> flight_;
    std::uint64_t flight_id_ = 0;
};

std::uint64_t peak_rss() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    require(GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) != 0,
        "peak RSS query failed");
    return counters.PeakWorkingSetSize;
#else
    return 0;
#endif
}

struct StartGate final {
    std::mutex mutex;
    std::condition_variable cv;
    bool start = false;
    void wait() {
        std::unique_lock<std::mutex> lock{mutex};
        cv.wait(lock, [&] { return start; });
    }
    void release() {
        {
            std::lock_guard<std::mutex> lock{mutex};
            start = true;
        }
        cv.notify_all();
    }
};

struct TrialResult final {
    const char* arm;
    std::size_t readers;
    std::size_t writer_rate;
    std::uint64_t requests;
    std::uint64_t hits;
    std::uint64_t misses;
    std::uint64_t fill_attempts;
    std::uint64_t published;
    std::uint64_t coalesced_waiters;
    std::uint64_t stale_aborts;
    std::uint64_t duplicate_entries;
    std::uint64_t failures;
    std::uint64_t successes;
    std::uint64_t peak_rss_bytes;
    std::uint64_t wall_ns;
};

void prepare(const fs::path& path, const std::size_t units) {
    auto context = MdbxStorageContext::open(path.string());
    MdbxPersistentLexicalIndex index{index_options(context)};
    for(std::size_t id = 1; id <= units; ++id)
        index.upsert(input(id));
}

TrialResult trial(const fs::path& path, const std::size_t units,
                  const bool single_flight, const std::size_t readers,
                  const std::size_t writer_rate) {
    auto context = MdbxStorageContext::open(path.string());
    MdbxPersistentLexicalIndex index{index_options(context)};
    Metrics metrics;
    ResearchCache cache{context, index, single_flight, metrics};
    const auto scoring = rank_options(units);
    const auto request = query();
    StartGate gate;
    std::atomic<bool> stop_writer{false};
    std::thread writer;
    if(writer_rate != 0) {
        writer = std::thread([&] {
            MdbxPersistentLexicalIndex writer_index{index_options(context)};
            auto current = input(1);
            const auto period = std::chrono::milliseconds(1000 / writer_rate);
            gate.wait();
            try {
                while(!stop_writer.load(std::memory_order_relaxed)) {
                    std::this_thread::sleep_for(period);
                    if(stop_writer.load(std::memory_order_relaxed)) break;
                    auto next = input(1, current.unit_revision + 1U);
                    writer_index.upsert(next, expected_state(current));
                    current = std::move(next);
                }
            } catch(...) {
                metrics.failures.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }

    std::vector<std::exception_ptr> errors(readers);
    std::vector<std::thread> threads;
    threads.reserve(readers);
    const auto from = Clock::now();
    for(std::size_t reader = 0; reader < readers; ++reader) {
        threads.emplace_back([&, reader] {
            try {
                StandardTokenizer tokenizer;
                gate.wait();
                bool hit = false;
                bool coalesced = false;
                const auto result = rank(
                    &tokenizer, scoring, request, true,
                    [&] { return cache.read(hit, coalesced); });
                require(result.completeness ==
                            PersistentLexicalCandidateCompleteness::Complete,
                        "single-flight result incomplete");
                require(!result.candidates.empty(),
                        "single-flight result empty");
                metrics.successes.fetch_add(1, std::memory_order_relaxed);
            } catch(...) {
                errors[reader] = std::current_exception();
                metrics.failures.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }
    gate.release();
    for(auto& thread : threads) thread.join();
    stop_writer.store(true, std::memory_order_relaxed);
    if(writer.joinable()) writer.join();
    if(writer_rate == 0) {
        for(const auto& error : errors) if(error) std::rethrow_exception(error);
    }
    metrics.peak_rss_bytes = peak_rss();
    return TrialResult{
        single_flight ? "S1-single-flight" : "S0-independent-fill",
        readers, writer_rate,
        metrics.requests.load(), metrics.hits.load(), metrics.misses.load(),
        metrics.fill_attempts.load(), metrics.published.load(),
        metrics.coalesced_waiters.load(), metrics.stale_aborts.load(),
        metrics.duplicate_entries.load(), metrics.failures.load(),
        metrics.successes.load(), metrics.peak_rss_bytes,
        static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                Clock::now() - from).count())
    };
}

void print_header() {
    std::cout << "arm	readers	writer_rate	requests	hits	misses"
        "	fill_attempts	published	coalesced_waiters	stale_aborts"
        "	duplicate_entries	failures	successes	peak_rss_bytes	wall_ns"
        << std::endl;
}

void print_result(const TrialResult& result) {
    std::cout << result.arm << '	' << result.readers << '	'
        << result.writer_rate << '	'
        << result.requests << '	' << result.hits << '	'
        << result.misses << '	' << result.fill_attempts << '	'
        << result.published << '	' << result.coalesced_waiters << '	'
        << result.stale_aborts << '	' << result.duplicate_entries << '	'
        << result.failures << '	' << result.successes << '	'
        << result.peak_rss_bytes << '	' << result.wall_ns << std::endl;
}

void self_test() {
    const auto root = fs::temp_directory_path() /
        "persistent-bm25-singleflight-controls";
    std::error_code error;
    fs::remove_all(root, error);
    require(fs::create_directory(root), "control fixture creation failed");
    prepare(root / "fixture.mdbx", 64);
    for(const auto readers : kReaders) {
        auto s0 = trial(root / "fixture.mdbx", 64, false, readers, 0);
        auto s1 = trial(root / "fixture.mdbx", 64, true, readers, 0);
        require(s0.fill_attempts == readers && s0.coalesced_waiters == 0,
                "S0 did not perform independent fills");
        require(s1.fill_attempts == 1 &&
                    s1.coalesced_waiters + 1 == readers,
                "S1 did not coalesce all concurrent fills");
        require(s0.successes == readers && s1.successes == readers,
                "single-flight no-writer control failed");
    }
    const auto stale = trial(root / "fixture.mdbx", 64, true, 8, 10);
    require(stale.stale_aborts > 0,
        "writer control did not force a stale fill");
    fs::remove_all(root, error);
    std::cout << "S0/S1 barrier, coalescing, forced delay, writer stale abort: PASS"
              << std::endl;
    }

} // namespace

int main(const int argc, char** argv) try {
    require(argc >= 2,
        "usage: runner --source|--self-test|prepare DIR UNITS|measure DIR UNITS");
    if(std::string_view{argv[1]} == "--source") {
        std::cout << PERSISTENT_BM25_SOURCE_COMMIT << std::endl;
        return 0;
    }
    if(std::string_view{argv[1]} == "--self-test") {
        self_test();
        return 0;
    }
    if(std::string_view{argv[1]} == "prepare") {
        require(argc == 4, "usage: runner prepare DIR UNITS");
        const auto root = fs::path{argv[2]};
        const auto units = static_cast<std::size_t>(std::stoull(argv[3]));
        require(fs::create_directory(root),
            "refusing to overwrite fixture directory");
        prepare(root / "fixture.mdbx", units);
        print_header();
        std::size_t trial_id = 0;
        for(const auto writer_rate : kWriterRates)
            for(const auto readers : kReaders)
                for(const auto single_flight : {false, true}) {
                    const auto trial_root = root / ("trial-" + std::to_string(trial_id++));
                    require(fs::create_directory(trial_root),
                        "single-flight trial directory creation failed");
                    prepare(trial_root / "fixture.mdbx", units);
                    auto result = trial(trial_root / "fixture.mdbx", units,
                                        single_flight, readers, writer_rate);
                    print_result(result);
                    std::error_code cleanup_error;
                    fs::remove_all(trial_root, cleanup_error);
                }
        return 0;
    }
    throw std::runtime_error("invalid mode");
} catch(const std::exception& error) {
    std::cerr << "persistent BM25 single-flight: " << error.what() << std::endl;
    return 1;
}
