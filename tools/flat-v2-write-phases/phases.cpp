#include "MdbxPersistentLexicalIndex.hpp"
#include "profile.hpp"
#include "profiled_flat.hpp"

#include <agent_memory/domain/Sha256.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <filesystem>
#include <future>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

namespace {

namespace fs = std::filesystem;
using namespace agent_memory;
using namespace agent_memory::flat_write_research;
using Context = std::shared_ptr<MdbxStorageContext>;

const ScopeId kScope{"phase"};
const auto kPrefix = "flat_write";
const auto kTable = "flat_write_lexical_posting_segments";
const auto kValue = std::string{"flat-v2\x1f" "7068617365\x1f"}
    + std::to_string(static_cast<std::uint16_t>(ProjectionKind::Original));
const std::string_view kFault = "injected persistent lexical interruption after write";

void require(const bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

MdbxPersistentLexicalIndexOptions options(const Context& context) {
    std::array<std::uint8_t, 16> epoch{};
    epoch.front() = 65;
    MdbxPersistentLexicalIndexOptions result;
    result.context = context;
    result.table_prefix = kPrefix;
    result.descriptor = {{kScope, ProjectionKind::Original, LexicalStatisticsEpoch{epoch}},
        "original", 1, "fixed-token-input-v1", "already-normalized-v1", {1}};
    return result;
}

FlatLexicalUnitInput input(const std::size_t id, const std::uint64_t revision, const bool growing) {
    std::vector<std::string> tokens{"anchor", "anchor", revision % 2 == 0 ? "beta" : "alpha"};
    for(std::size_t i = 0; i < 10; ++i)
        tokens.push_back(growing ? "term-" + std::to_string(id) + "-" + std::to_string(i)
                                 : "term-" + std::to_string(i));
    return {kScope, KnowledgeUnitId{id}, ProjectionKind::Original, ResourceId{"resource-" + std::to_string(id)},
            revision, revision, {revision, revision, 1, "original-v1"}, std::move(tokens)};
}

FlatLexicalExpectedState expected(const FlatLexicalUnitInput& row) {
    return {row.unit_id, row.resource_generation, row.unit_revision, row.projection_version};
}

using Table = mdbxc::KeyValueTable<std::string, std::string>;

std::string payload(const Table& table) {
    auto value = table.find(kValue);
    require(value.has_value(), "missing flat value");
    return std::move(*value);
}

std::string digest(const std::string& value) {
    std::ostringstream stream;
    stream << std::hex << std::setfill('0');
    for(const auto byte : sha256(value)) stream << std::setw(2) << static_cast<unsigned>(byte);
    return stream.str();
}

std::uint64_t peak_rss_bytes() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    require(GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) != 0,
        "could not observe Windows peak working set");
    return counters.PeakWorkingSetSize;
#else
    struct rusage usage{};
    require(getrusage(RUSAGE_SELF, &usage) == 0, "could not observe peak RSS");
#if defined(__APPLE__)
    return static_cast<std::uint64_t>(usage.ru_maxrss);
#else
    return static_cast<std::uint64_t>(usage.ru_maxrss) * 1024U;
#endif
#endif
}

struct Pages {
    std::uint64_t file = 0;
    std::uint64_t branch = 0;
    std::uint64_t leaf = 0;
    std::uint64_t overflow = 0;
    std::uint64_t page_bytes = 0;
    std::uint64_t cow = 0;
    std::uint64_t write_operations = 0;
};

Pages pages(const Context& context) {
    auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    MDBX_envinfo env{};
    MDBX_stat stat{};
    MDBX_dbi dbi{};
    require(mdbx_env_info_ex(nullptr, txn.handle(), &env, sizeof(env)) == MDBX_SUCCESS
        && mdbx_dbi_open(txn.handle(), kTable, MDBX_DB_ACCEDE, &dbi) == MDBX_SUCCESS
        && mdbx_dbi_stat(txn.handle(), dbi, &stat, sizeof(stat)) == MDBX_SUCCESS,
        "cannot read MDBX geometry");
    return {env.mi_dxb_fsize, stat.ms_branch_pages, stat.ms_leaf_pages, stat.ms_overflow_pages,
            stat.ms_psize, env.mi_pgop_stat.cow, env.mi_pgop_stat.wops};
}

void prepare(const fs::path& directory, const std::size_t units, const bool growing) {
    require(fs::create_directory(directory), "fixture directory already exists");
    const auto context = MdbxStorageContext::open((directory / "flat.mdbx").string());
    MdbxPersistentLexicalIndex index{options(context)};
    for(std::size_t id = 1; id <= units; ++id) index.upsert(input(id, 1, growing));
}

void check_reopen(const fs::path& database, const std::size_t units, const bool growing,
    const std::size_t repetitions) {
    const auto context = MdbxStorageContext::open(database.string());
    const Table table{context->connection(), kTable};
    MdbxPersistentLexicalIndex index{options(context)};
    const auto value_hash = digest(payload(table));
    const auto snapshot = index.read_snapshot();
    const auto sequence = units + 1U + 3U * repetitions;
    const auto collection = snapshot.index.collection_stats();
    require(snapshot.frontier.publication_sequence.value() == sequence
        && snapshot.frontier.active_snapshot.statistics_generation == sequence
        && collection.unit_count == units && collection.total_token_count == units * 13U,
        "wrong active collection/publication after reopen");
    require(!snapshot.index.find_unit_stats(KnowledgeUnitId{units + 1U}),
        "erased transient unit reappeared");
    std::map<std::string, std::pair<std::size_t, std::size_t>> oracle;
    for(std::size_t id = 1; id <= units; ++id) {
        const auto row = input(id, id == 1 ? 1 + repetitions : 1, growing);
        const auto stored = snapshot.index.find_unit_stats(row.unit_id);
        require(stored && stored->resource_id == row.resource_id
            && stored->resource_generation == row.resource_generation
            && stored->unit_revision == row.unit_revision
            && stored->projection_version.projection_revision == row.unit_revision
            && stored->token_count == row.normalized_tokens.size(), "wrong unit state after reopen");
        std::map<std::string, std::size_t> counts;
        for(const auto& token : row.normalized_tokens) ++counts[token];
        for(const auto& term : counts) {
            ++oracle[term.first].first;
            oracle[term.first].second += term.second;
        }
    }
    for(const auto& entry : oracle) {
        const auto token = snapshot.index.find_token_id(entry.first);
        require(token.has_value(), "missing dictionary ID after reopen");
        const auto stats = snapshot.index.find_token_stats(*token);
        require(stats && stats->document_frequency == entry.second.first
            && stats->collection_frequency == entry.second.second
            && snapshot.index.posting_count(*token) == entry.second.first,
            "wrong exact DF/CF/posting count after reopen");
    }
    if(growing) {
        const auto retired = snapshot.index.find_token_id("term-" + std::to_string(units + 1U) + "-0");
        require(retired && snapshot.index.posting_count(*retired) == 0
            && !snapshot.index.find_token_stats(*retired), "retired term failed reopen");
    }
    // The metadata and payload are separate observations in a quiescent test.
    std::cout << "reopen\t" << sequence << '\t' << value_hash << '\n';
}

struct ProfileScope {
    explicit ProfileScope(Sample* value) { active = value; }
    ~ProfileScope() { active = nullptr; }
};

void held_writer(const fs::path& database, const bool growing) {
    const auto context = MdbxStorageContext::open(database.string());
    ProfiledFlatWriter index{options(context)};
    const Table table{context->connection(), kTable};
    const auto original = payload(table);
    auto hold = std::optional<mdbxc::Transaction>(
        context->connection()->transaction(mdbxc::TransactionMode::WRITABLE));
    std::promise<void> entered;
    auto ready = entered.get_future();
    Sample sample;
    sample.on_writer_open = [&] { entered.set_value(); };
    std::exception_ptr error;
    std::thread blocked{[&] {
        try {
            const ProfileScope scope{&sample};
            index.upsert(input(1, 1, growing));
        } catch(...) { error = std::current_exception(); }
    }};
    const bool reached = ready.wait_for(std::chrono::seconds(3)) == std::future_status::ready;
    if(reached) std::this_thread::sleep_for(std::chrono::milliseconds(30));
    hold.reset();
    blocked.join();
    if(error) std::rethrow_exception(error);
    require(reached && sample.calls[WriterOpen] == 1 && sample.ns[WriterOpen] >= 20'000'000
        && sample.calls[Put] == 0 && sample.calls[Commit] == 0 && payload(table) == original,
        "writer-acquisition phase did not contain the injected lock wait");
    std::cout << "held_writer\t" << sample.ns[WriterOpen] << '\n';
}

template<typename Writer>
void write_trial(const fs::path& database, const std::size_t units, const bool growing,
    const std::size_t repetitions) {
    constexpr bool profiled = std::is_same_v<Writer, ProfiledFlatWriter>;
    const auto context = MdbxStorageContext::open(database.string());
    Writer index{options(context)};
    const Table table{context->connection(), kTable};
    const auto started_pages = pages(context);
    std::uint64_t sequence = units + 1U;
    std::optional<TokenId> reused;

    const auto observe = [&](std::size_t iteration, const char* operation, bool publish, auto work) {
        const auto before = payload(table);
        Sample sample;
        std::int64_t wall = 0;
        {
            const ProfileScope scope{profiled ? &sample : nullptr};
            const auto time = Clock::now();
            work();
            wall = elapsed_ns(time);
        }
        const auto after = payload(table);
        require(publish ? before != after : before == after, "wrong persisted mutation outcome");
        sequence += publish ? 1U : 0U;
        require(index.publication_sequence().value() == sequence, "wrong publication sequence");
        if(profiled)
            require(sample.bytes_in == before.size() && (!publish || sample.bytes_out == after.size()),
                "logical byte counters differ from durable values");
        std::cout << "operation\t" << iteration << '\t' << operation << '\t' << wall << '\t'
                  << before.size() << '\t' << (publish ? after.size() : 0U) << '\t'
                  << sample.bytes_out << '\t' << sample.units << '\t' << sample.dictionary
                  << '\t' << sequence << '\t' << digest(after);
        for(const auto elapsed : sample.ns) std::cout << '\t' << elapsed;
        for(const auto calls : sample.calls) std::cout << '\t' << calls;
        std::cout << '\n';
    };

    for(std::size_t i = 0; i < repetitions; ++i) {
        const auto current = input(1, i + 1U, growing);
        const auto revised = input(1, i + 2U, growing);
        const auto fresh = input(units + 1U, 1, growing);
        observe(i, "replace", true, [&] { index.upsert(revised, expected(current)); });
        observe(i, "identical_upsert", false, [&] { index.upsert(revised); });
        observe(i, "insert", true, [&] { index.upsert(fresh); });
        if(growing) {
            auto snapshot = index.read_snapshot();
            const auto token = snapshot.index.find_token_id(fresh.normalized_tokens.back());
            require(token && (!reused || *token == *reused), "historical dictionary ID changed");
            reused = token;
        }
        observe(i, "erase", true, [&] { require(index.erase(fresh.unit_id), "erase missed existing unit"); });
        observe(i, "missing_erase", false, [&] {
            require(!index.erase(fresh.unit_id), "missing erase reported successful mutation");
        });
        index.set_failure_injection_for_testing(
            MdbxPersistentLexicalIndexFaultPoint::AfterWriteBeforeCommit);
        observe(i, "post_put_rollback", false, [&] {
            try { index.upsert(input(1, i + 3U, growing), expected(revised)); }
            catch(const std::runtime_error& error) {
                require(error.what() == kFault, "fault control failed for another reason");
                return;
            }
            throw std::runtime_error("injected post-put interruption was accepted");
        });
        observe(i, "stale_expected", false, [&] {
            try { index.upsert(input(1, i + 3U, growing), expected(current)); }
            catch(const std::runtime_error& error) {
                require(error.what() == std::string_view{"flat lexical replacement lost its expected current state"},
                    "stale expected-state control failed for another reason");
                return;
            }
            throw std::runtime_error("stale expected state was accepted");
        });
    }
    const auto ended_pages = pages(context);
    std::cout << "pages\t" << started_pages.file << '\t' << ended_pages.file << '\t'
              << ended_pages.branch << '\t' << ended_pages.leaf << '\t' << ended_pages.overflow
              << '\t' << ended_pages.page_bytes << '\t' << ended_pages.cow - started_pages.cow
              << '\t' << ended_pages.write_operations - started_pages.write_operations
              << '\t' << peak_rss_bytes() << '\n';
}

std::size_t number(std::string_view text, std::size_t min, std::size_t max) {
    std::size_t n = 0;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, n);
    require(parsed.ec == std::errc{} && parsed.ptr == end && n >= min && n <= max,
        "numerical argument out of bound");
    return n;
}

bool vocabulary(std::string_view name) {
    require(name == "fixed" || name == "growing", "unknown vocabulary");
    return name == "growing";
}

} // namespace

int main(int argc, char** argv) try {
    static_assert(__cplusplus == 201703L, "This runner requires C++17.");
    require(argc >= 2, "commands: --source, prepare DIR N VOCAB, trial DB N VOCAB REP ARM, reopen DB N VOCAB REP, held-writer DB N VOCAB");
    const std::string_view mode{argv[1]};
    if(mode == "--source" && argc == 2) {
        std::cout << SOURCE_COMMIT << '\t' << GENERATED_SHA << '\t' << GENERATED_HEADER_SHA
                  << '\t' << RUNNER_SHA << '\t' << PROFILE_SHA << '\n';
        return 0;
    }
    require(argc >= 5, "invalid mode arguments");
    const auto path = fs::u8path(argv[2]);
    const auto units = number(argv[3], 16, 512);
    const auto growing = vocabulary(argv[4]);
    if(mode == "prepare" && argc == 5) {
        prepare(path, units, growing);
        return 0;
    }
    if(mode == "held-writer" && argc == 5) {
        require(fs::is_regular_file(path), "held writer control requires fixture");
        held_writer(path, growing);
        return 0;
    }
    require(fs::is_regular_file(path) && argc >= 6, "expected existing fixture and repetitions");
    const auto repetitions = number(argv[5], 1, 50);
    if(mode == "reopen" && argc == 6) {
        check_reopen(path, units, growing, repetitions);
        return 0;
    }
    if(mode == "trial" && argc == 7) {
        const std::string_view arm{argv[6]};
        if(arm == "baseline") write_trial<MdbxPersistentLexicalIndex>(path, units, growing, repetitions);
        else if(arm == "profile") write_trial<ProfiledFlatWriter>(path, units, growing, repetitions);
        else throw std::runtime_error("unknown measurement arm");
        return 0;
    }
    throw std::runtime_error("invalid mode");
} catch(const std::exception& error) {
    std::cerr << "flat-v2 writer phases: " << error.what() << '\n';
    return 1;
}
