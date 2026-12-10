#include <agent_memory/infrastructure/mdbx/MdbxPersistentLexicalCandidateAdapter.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxPersistentLexicalIndex.hpp>
#include <agent_memory/lexical/StandardTokenizer.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include "profile.hpp"
#include "shared_rank.hpp"

#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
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
constexpr auto kWavePeriod = std::chrono::milliseconds(200);
constexpr std::size_t kWaves = 8;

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
    if(id == 1 && revision % 2 == 0) terms.push_back("rare");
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
    std::atomic<std::uint64_t> published{0};
    std::atomic<std::uint64_t> duplicate_entries{0};
    std::atomic<std::uint64_t> active_fills{0};
    std::atomic<std::uint64_t> peak_active_fills{0};
    std::atomic<std::uint64_t> live_entries{0};
    std::atomic<std::uint64_t> peak_live_entries{0};
};

class CountedLifetime final {
public:
    CountedLifetime(std::atomic<std::uint64_t>& live, std::atomic<std::uint64_t>& peak)
        : live_(live) {
        const auto count = live_.fetch_add(1, std::memory_order_relaxed) + 1U;
        auto observed = peak.load(std::memory_order_relaxed);
        while(observed < count && !peak.compare_exchange_weak(
            observed, count, std::memory_order_relaxed)) {}
    }

    ~CountedLifetime() { live_.fetch_sub(1, std::memory_order_relaxed); }
    CountedLifetime(const CountedLifetime&) = delete;
    CountedLifetime& operator=(const CountedLifetime&) = delete;

private:
    std::atomic<std::uint64_t>& live_;
};

class StaleSnapshot final : public std::runtime_error {
public:
    StaleSnapshot() : std::runtime_error("native snapshot changed") {}
};

class BusyGeneration final : public std::runtime_error {
public:
    BusyGeneration() : std::runtime_error("another snapshot owns the fill slot") {}
};

struct Observation final {
    const char* route = "unclassified";
    const char* outcome = "unclassified";
    std::uint64_t snapshot = 0;
    std::uint64_t sequence = 0;
    std::int64_t wall_ns = 0;
    std::int64_t wait_ns = 0;
    std::int64_t reconstruction_ns = 0;
};

struct Entry final {
    CountedLifetime lifetime;
    std::uint64_t snapshot_id;
    FlatLexicalIndex index;
    LexicalReadFrontier frontier;

    Entry(const std::uint64_t id, FlatLexicalIndex value,
          LexicalReadFrontier observed, Metrics& metrics)
        : lifetime(metrics.live_entries, metrics.peak_live_entries),
          snapshot_id(id), index(std::move(value)),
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
                  const bool single_flight, Metrics& metrics, const std::uint32_t delay_ms)
        : context_(std::move(context)), index_(index),
          single_flight_(single_flight), metrics_(metrics), delay_ms_(delay_ms) {}

    View read(Observation& observation, const std::function<void()>& after_claim = {},
              const std::function<void()>& after_capture = {}) {
        auto current = std::optional<mdbxc::Transaction>(
            transaction());
        const auto id = transaction_id(*current);
        observation.snapshot = id;
        std::shared_ptr<Flight> flight;
        bool leader = true;
        {
            std::lock_guard<std::mutex> guard{mutex_};
            if(entry_ && entry_->snapshot_id == id) {
                observation.route = "hit";
                return View{entry_, std::move(*current)};
            }
            if(single_flight_) {
                if(flight_) {
                    if(flight_->snapshot != id) {
                        observation.route = "busy";
                        throw BusyGeneration{};
                    }
                    flight = flight_;
                    leader = false;
                } else {
                    flight = std::make_shared<Flight>(id);
                    flight_ = flight;
                }
            }
        }
        current.reset();
        observation.route = leader ? "fill" : "join";

        if(!leader) {
            if(after_claim) after_claim();
            const auto start = Clock::now();
            std::shared_ptr<const Entry> value;
            try {
                value = flight->future.get();
            } catch(...) {
                observation.wait_ns = elapsed_ns(start);
                throw;
            }
            observation.wait_ns = elapsed_ns(start);
            auto validated = transaction();
            if(transaction_id(validated) != id) throw StaleSnapshot{};
            return View{std::move(value), std::move(validated)};
        }

        try {
            if(after_claim) after_claim();
            const auto capture = [&] {
                const CountedLifetime filling{metrics_.active_fills, metrics_.peak_active_fills};
                const auto start = Clock::now();
                auto result = index_.read_snapshot();
                observation.reconstruction_ns = elapsed_ns(start);
                result.read_transaction_owner.reset();
                if(after_capture) after_capture();
                if(delay_ms_ != 0) std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms_));
                return result;
            };
            auto snapshot = capture();
            auto validated = transaction();
            if(transaction_id(validated) != id) throw StaleSnapshot{};
            auto value = std::make_shared<const Entry>(
                id, std::move(snapshot.index), std::move(snapshot.frontier), metrics_);
            {
                std::lock_guard<std::mutex> guard{mutex_};
                if(entry_ && entry_->snapshot_id == id)
                    metrics_.duplicate_entries.fetch_add(1, std::memory_order_relaxed);
                if(!entry_ || entry_->snapshot_id <= id) {
                    entry_ = value;
                    metrics_.published.fetch_add(1, std::memory_order_relaxed);
                }
                if(flight) {
                    flight->promise.set_value(value);
                    if(flight_ == flight) flight_.reset();
                }
            }
            return View{std::move(value), std::move(validated)};
        } catch(...) {
            if(flight) {
                std::lock_guard<std::mutex> guard{mutex_};
                flight->promise.set_exception(std::current_exception());
                if(flight_ == flight) flight_.reset();
            }
            throw;
        }
    }

private:
    struct Flight final {
        explicit Flight(const std::uint64_t id)
            : snapshot(id), future(promise.get_future().share()) {}
        const std::uint64_t snapshot;
        std::promise<std::shared_ptr<const Entry>> promise;
        std::shared_future<std::shared_ptr<const Entry>> future;
    };

    mdbxc::Transaction transaction() const {
        return context_->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    }

    Context context_;
    MdbxPersistentLexicalIndex& index_;
    bool single_flight_;
    Metrics& metrics_;
    std::uint32_t delay_ms_;
    std::mutex mutex_;
    std::shared_ptr<const Entry> entry_;
    std::shared_ptr<Flight> flight_;
};

std::uint64_t peak_rss() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    require(GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) != 0,
        "peak RSS query failed");
    return counters.PeakWorkingSetSize;
#else
    struct rusage usage{};
    require(getrusage(RUSAGE_SELF, &usage) == 0, "peak RSS query failed");
#if defined(__APPLE__)
    return static_cast<std::uint64_t>(usage.ru_maxrss);
#else
    return static_cast<std::uint64_t>(usage.ru_maxrss) * 1024U;
#endif
#endif
}

class Barrier final {
public:
    explicit Barrier(const std::size_t participants) : count_(participants) {}

    void wait() {
        std::unique_lock<std::mutex> lock{mutex_};
        const auto turn = turn_;
        if(++arrived_ == count_) {
            arrived_ = 0;
            ++turn_;
            cv_.notify_all();
        } else {
            cv_.wait(lock, [&] { return turn_ != turn; });
        }
    }

private:
    std::mutex mutex_;
    std::condition_variable cv_;
    const std::size_t count_;
    std::size_t arrived_ = 0;
    std::uint64_t turn_ = 0;
};

void prepare(const fs::path& path, const std::size_t units) {
    auto context = MdbxStorageContext::open(path.string());
    MdbxPersistentLexicalIndex index{index_options(context)};
    for(std::size_t id = 1; id <= units; ++id) index.upsert(input(id));
}

void verify(const PersistentLexicalCandidateResponse& result, const std::size_t units) {
    const auto sequence = result.frontier.publication_sequence.value();
    require(sequence >= units + 1U, "invalid publication sequence");
    const auto first_revision = sequence - units;
    double total = 0;
    std::size_t df = 0;
    for(std::size_t id = 1; id <= units; ++id) {
        const auto tokens = input(id, id == 1 ? first_revision : 1).normalized_tokens;
        total += static_cast<double>(tokens.size());
        if(std::count(tokens.begin(), tokens.end(), kQueryText) > 0) ++df;
    }
    const auto hits = std::min<std::size_t>(10, df);
    require(result.completeness == PersistentLexicalCandidateCompleteness::Complete
        && result.frontier.consistency == LexicalReadConsistency::NonLinearizable
        && result.examined_postings == df && result.candidates.size() == hits,
        "wrong lexical candidate envelope");
    const double n = static_cast<double>(units);
    const double idf = std::log1p((n - static_cast<double>(df) + 0.5)
                                  / (static_cast<double>(df) + 0.5));
    // All matching IDs are 1 mod 16 and have length 12. Unit 1 may have
    // extra TF but never falls below its peers.
    for(std::size_t i = 0; i < hits; ++i) {
        const auto id = 16U * i + 1U;
        const auto row = input(id, id == 1 ? first_revision : 1);
        const auto tf = static_cast<double>(std::count(row.normalized_tokens.begin(),
            row.normalized_tokens.end(), kQueryText));
        const auto length_ratio = static_cast<double>(row.normalized_tokens.size()) / (total / n);
        const double expected = idf * tf * 2.5 / (tf + 1.5 * (0.25 + 0.75 * length_ratio));
        const auto& hit = result.candidates[i];
        require(hit.scope_id == kScope && hit.identity.knowledge_unit_id == row.unit_id
            && hit.identity.projection_kind == row.projection_kind
            && hit.identity.unit_revision == row.unit_revision && hit.resource_id == row.resource_id
            && hit.resource_generation == row.resource_generation
            && same_projection_version(hit.projection_version, row.projection_version)
            && std::isfinite(hit.identity.score) && std::abs(hit.identity.score - expected) <= 1e-5,
            "BM25 rank, score or provenance differs from independent oracle");
    }
}

Observation request(ResearchCache& cache, StandardTokenizer& tokenizer, const std::size_t units,
    const std::function<void()>& after_claim = {}, const std::function<void()>& after_capture = {}) {
    Observation obs;
    const auto scoring = rank_options(units);
    const auto requested = query();
    const auto from = Clock::now();
    try {
        const auto result = rank(&tokenizer, scoring, requested, true,
            [&] { return cache.read(obs, after_claim, after_capture); });
        obs.wall_ns = elapsed_ns(from);
        obs.sequence = result.frontier.publication_sequence.value();
        verify(result, units);
        obs.outcome = "ok";
    } catch(const StaleSnapshot&) {
        obs.wall_ns = elapsed_ns(from);
        obs.outcome = "stale";
    } catch(const BusyGeneration&) {
        obs.wall_ns = elapsed_ns(from);
        obs.outcome = "busy";
    }
    return obs;
}

struct Commit final {
    std::uint64_t revision;
    std::int64_t start_offset_ns;
    std::int64_t complete_offset_ns;
};

void trial(const fs::path& path, const std::size_t units, const bool single_flight,
           const std::size_t readers, const std::size_t writer_rate,
           const std::uint32_t delay_ms) {
    auto context = MdbxStorageContext::open(path.string());
    MdbxPersistentLexicalIndex index{index_options(context)};
    Metrics metrics;
    ResearchCache cache{context, index, single_flight, metrics, delay_ms};
    Barrier wave{readers};
    const auto start = Clock::now() + std::chrono::milliseconds(25);
    std::mutex writer_mutex;
    std::condition_variable writer_stop;
    bool stop = false;
    std::vector<Commit> writes;
    std::exception_ptr writer_error;
    std::thread writer;
    if(writer_rate != 0) {
        writer = std::thread([&] {
            try {
                auto current = input(1);
                const auto period = std::chrono::milliseconds(1000 / writer_rate);
                auto next_due = start + period;
                while(true) {
                    {
                        std::unique_lock<std::mutex> lock{writer_mutex};
                        if(writer_stop.wait_until(lock, next_due, [&] { return stop; })) break;
                    }
                    const auto from = Clock::now();
                    auto next = input(1, current.unit_revision + 1U);
                    index.upsert(next, expected_state(current));
                    const auto finished = Clock::now();
                    writes.push_back(Commit{next.unit_revision,
                        std::chrono::duration_cast<std::chrono::nanoseconds>(from - start).count(),
                        std::chrono::duration_cast<std::chrono::nanoseconds>(finished - start).count()});
                    current = std::move(next);
                    next_due += period;
                    if(next_due < finished) next_due = finished + period;
                }
            } catch(...) { writer_error = std::current_exception(); }
        });
    }

    std::vector<std::exception_ptr> errors(readers);
    std::vector<Observation> observations(readers * kWaves);
    std::vector<std::thread> threads;
    threads.reserve(readers);
    for(std::size_t reader = 0; reader < readers; ++reader) {
        threads.emplace_back([&, reader] {
            StandardTokenizer tokenizer;
            for(std::size_t repetition = 0; repetition < kWaves; ++repetition) {
                std::this_thread::sleep_until(start + repetition * kWavePeriod);
                wave.wait();
                try {
                    if(!errors[reader])
                        observations[repetition * readers + reader] = request(cache, tokenizer, units);
                } catch(...) { errors[reader] = std::current_exception(); }
            }
        });
    }
    for(auto& thread : threads) thread.join();
    const auto reader_wall = elapsed_ns(start);
    {
        std::lock_guard<std::mutex> lock{writer_mutex};
        stop = true;
    }
    writer_stop.notify_one();
    if(writer.joinable()) writer.join();
    if(writer_error) std::rethrow_exception(writer_error);
    for(const auto& error : errors) if(error) std::rethrow_exception(error);
    for(std::size_t row = 0; row < observations.size(); ++row) {
        const auto& obs = observations[row];
        std::cout << "request\t" << row / readers << '\t' << row % readers << '\t'
                  << obs.route << '\t' << obs.outcome << '\t' << obs.snapshot << '\t'
                  << obs.sequence << '\t' << obs.wall_ns << '\t' << obs.wait_ns << '\t'
                  << obs.reconstruction_ns << '\n';
    }
    for(const auto& commit : writes)
        std::cout << "write\t" << commit.revision << '\t' << commit.start_offset_ns
                  << '\t' << commit.complete_offset_ns << '\n';
    std::cout << "summary\t" << metrics.published << '\t' << metrics.duplicate_entries << '\t'
              << metrics.peak_active_fills << '\t' << metrics.peak_live_entries << '\t'
              << peak_rss() << '\t' << reader_wall << '\n';
    require(!single_flight || metrics.peak_active_fills <= 1,
        "single-flight performed overlapping reconstruction");
}

void coalescing_control(const Context& context, MdbxPersistentLexicalIndex& index,
    const bool single_flight, const std::size_t readers, const std::size_t units,
    const bool invalidate = false) {
    Metrics metrics;
    ResearchCache cache{context, index, single_flight, metrics, 0};
    Barrier claims{readers};
    std::vector<Observation> results(readers);
    std::vector<std::exception_ptr> errors(readers);
    std::vector<std::thread> group;
    for(std::size_t i = 0; i < readers; ++i)
        group.emplace_back([&, i] {
            try {
                StandardTokenizer tokenizer;
                results[i] = request(cache, tokenizer, units, [&] { claims.wait(); },
                    [&] {
                        if(invalidate) index.upsert(input(1, 2), expected_state(input(1)));
                    });
            } catch(...) { errors[i] = std::current_exception(); }
        });
    for(auto& thread : group) thread.join();
    for(const auto& error : errors) if(error) std::rethrow_exception(error);
    std::size_t fills = 0;
    std::size_t joins = 0;
    for(const auto& result : results) {
        fills += std::string_view(result.route) == "fill";
        joins += std::string_view(result.route) == "join";
        require(std::string_view(result.outcome) == (invalidate ? "stale" : "ok"),
            "unexpected constant-epoch/fill-invalidated outcome");
    }
    require(fills == (single_flight ? 1U : readers) && joins == readers - fills,
        "wrong fill coalescing count");
    require(metrics.published == (invalidate ? 0U : fills)
        && metrics.duplicate_entries == (invalidate ? 0U : fills - 1U),
        "wrong publish or duplicate count");
    require(!single_flight || metrics.peak_active_fills == 1,
        "single-flight did not bound concurrent fills");
    std::cout << "PASS\t" << (single_flight ? "S1" : "S0") << '\t'
              << readers << '\t' << (invalidate ? "leader-failure-propagation" : "cold-coalescing")
              << '\n';
}

void self_test(const fs::path& path) {
    constexpr std::size_t units = 64;
    prepare(path, units);
    auto context = MdbxStorageContext::open(path.string());
    MdbxPersistentLexicalIndex index{index_options(context)};
    for(const std::size_t readers : {1U, 4U, 8U, 16U}) {
        coalescing_control(context, index, false, readers, units);
        coalescing_control(context, index, true, readers, units);
    }
    coalescing_control(context, index, true, 8, units, true);
    Metrics metrics;
    ResearchCache cache{context, index, true, metrics, 0};
    StandardTokenizer tokenizer;
    const auto invalidated = request(cache, tokenizer, units, {}, [&] {
        index.upsert(input(1, 3), expected_state(input(1, 2)));
        // A new-generation request arrives while the old fill owns the slot.
        const auto other = request(cache, tokenizer, units);
        require(std::string_view(other.outcome) == "busy",
            "different epoch took over an occupied flight");
    });
    require(std::string_view(invalidated.outcome) == "stale" && metrics.published == 0,
        "invalidated leader published a result");
    const auto next = request(cache, tokenizer, units);
    const auto hit = request(cache, tokenizer, units);
    require(std::string_view(next.route) == "fill" && std::string_view(next.outcome) == "ok"
        && std::string_view(hit.route) == "hit" && std::string_view(hit.outcome) == "ok"
        && next.sequence == units + 3 && hit.sequence == next.sequence
        && metrics.published == 1 && metrics.duplicate_entries == 0,
        "busy/stale generation did not release its own slot cleanly");
    std::cout << "PASS\tS1\t1\tbusy-epoch-stale-and-recovery\n";

    // Distinguish invalid stored data from a changed-snapshot rejection.
    mdbxc::KeyValueTable<std::string, std::string> raw{
        context->connection(), "singleflight_lexical_posting_segments"};
    const auto key = std::string{"flat-v2\x1f" "73696e676c65666c69676874\x1f"}
        + std::to_string(static_cast<std::uint16_t>(ProjectionKind::Original));
    const auto before = raw.find(key);
    require(before.has_value(), "missing flat value for malformed-content control");
    raw.insert_or_assign(key, "not-a-flat-value");
    bool malformed = false;
    try { (void)request(cache, tokenizer, units); }
    catch(const std::runtime_error& error) {
        malformed = std::string_view(error.what()) == "persistent lexical payload has an invalid size";
    }
    require(malformed && metrics.published == 1, "cache masked or misclassified a decode failure");
    raw.insert_or_assign(key, *before);
    require(std::string_view(request(cache, tokenizer, units).outcome) == "ok"
        && metrics.published == 2, "decode failure did not release its own slot");
    std::cout << "PASS\tS1\t1\tdecode-error-not-stale\n";
}

std::size_t number(std::string_view text, const std::size_t maximum) {
    std::size_t value = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    require(result.ec == std::errc{} && result.ptr == end && value <= maximum,
        "invalid numeric argument");
    return value;
}

} // namespace

int main(const int argc, char** argv) try {
    require(argc >= 2, "usage: runner --source | --self-test NEW_DIR | prepare NEW_DIR N | trial DB N S0/S1 READERS RATE DELAY_MS");
    const std::string_view mode{argv[1]};
    if(mode == "--source" && argc == 2) {
        std::cout << PERSISTENT_BM25_SOURCE_COMMIT << '\t' << PERSISTENT_BM25_RUNNER_SHA256
                  << '\t' << PERSISTENT_BM25_SCORER_SHA256 << '\n';
        return 0;
    }
    if(mode == "--self-test" && argc == 3) {
        const auto path = fs::u8path(argv[2]);
        require(fs::create_directory(path), "fresh control directory required");
        self_test(path / "fixture.mdbx");
        return 0;
    }
    if(mode == "prepare" && argc == 4) {
        const auto path = fs::u8path(argv[2]);
        const auto units = number(argv[3], 512);
        require(units >= 16 && fs::create_directory(path), "invalid size or existing fixture directory");
        prepare(path / "fixture.mdbx", units);
        return 0;
    }
    if(mode == "trial" && argc == 8) {
        const auto db = fs::u8path(argv[2]);
        const auto units = number(argv[3], 512);
        const auto arm = std::string_view(argv[4]);
        const auto readers = number(argv[5], 16);
        const auto rate = number(argv[6], 10);
        const auto delay = number(argv[7], 150);
        require(fs::is_regular_file(db) && units >= 16 && (arm == "S0" || arm == "S1")
            && (readers == 1 || readers == 4 || readers == 8 || readers == 16)
            && (rate == 0 || rate == 1 || rate == 10) && (delay == 0 || delay == 150),
            "invalid trial arguments");
        trial(db, units, arm == "S1", readers, rate, static_cast<std::uint32_t>(delay));
        return 0;
    }
    throw std::runtime_error("invalid mode");
} catch(const std::exception& error) {
    std::cerr << "persistent BM25 single-flight: " << error.what() << '\n';
    return 1;
}
