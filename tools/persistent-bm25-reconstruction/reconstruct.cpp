#include "MdbxPersistentLexicalCandidateAdapter.hpp"
#include "MdbxSegmentedLexicalIndex.hpp"
#include "profile.hpp"
#include "profiled_flat.hpp"
#include "shared_rank.hpp"

#include <agent_memory/lexical/StandardTokenizer.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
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

namespace {

namespace fs = std::filesystem;
using namespace agent_memory;
using namespace agent_memory::persistent_bm25_research;

const ScopeId kScope{"bm25-study"};
constexpr auto kTablePrefix = "bm25_study";
constexpr auto kTable = "bm25_study_lexical_posting_segments";
constexpr std::size_t kTopK = 10;

struct Query {
    const char* label;
    const char* text;
    std::vector<std::string> terms;
};

const std::array<Query, 6> kQueries{{
    {"rare", "rare", {"rare"}},
    {"frequent", "common", {"common"}},
    {"multi", "odd rare", {"odd", "rare"}},
    {"repeated", "common common odd", {"common", "common", "odd"}},
    {"absent", "absent", {"absent"}},
    {"ties", "twin", {"twin"}},
}};

void require(const bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

LexicalIndexDescriptor descriptor(const std::uint32_t layout) {
    std::array<std::uint8_t, 16> epoch{};
    epoch.front() = 47;
    return LexicalIndexDescriptor{
        LexicalIndexDescriptorRef{kScope, ProjectionKind::Original, LexicalStatisticsEpoch{epoch}},
        "original", 1, "standard-v1", "lowercase-v1", {layout}};
}

using Context = std::shared_ptr<MdbxStorageContext>;

MdbxPersistentLexicalIndexOptions flat_options(const Context& context) {
    MdbxPersistentLexicalIndexOptions options;
    options.context = context;
    options.table_prefix = kTablePrefix;
    options.descriptor = descriptor(kLexicalSegmentLayoutVersion);
    return options;
}

MdbxSegmentedLexicalIndexOptions segmented_options(const Context& context) {
    MdbxSegmentedLexicalIndexOptions options;
    options.context = context;
    options.table_prefix = kTablePrefix;
    options.descriptor = descriptor(kLexicalIncrementalSegmentLayoutVersion);
    return options;
}

FlatLexicalUnitInput input(const std::uint64_t id, const std::uint64_t revision = 1U) {
    std::vector<std::string> terms{"common", "common"};
    if(id % 2 == 1) terms.push_back("odd");
    if(id % 16 == 1) terms.push_back("rare");
    if(id % 4 == 2) terms.push_back("twin");
    if(revision > 1) {
        terms.push_back("rare");
        terms.push_back("rare");
        terms.push_back("rare");
    }
    terms.resize(8U + static_cast<std::size_t>(id % 4) * 4U, "filler");
    return FlatLexicalUnitInput{kScope, KnowledgeUnitId{id}, ProjectionKind::Original,
        ResourceId{"resource-" + std::to_string(id)}, revision, revision,
        ProjectionVersionRef{revision, revision, 1, "original-v1"}, std::move(terms)};
}

FlatLexicalExpectedState expected_state(const FlatLexicalUnitInput& record) {
    return {record.unit_id, record.resource_generation, record.unit_revision,
        record.projection_version};
}

using Corpus = std::vector<FlatLexicalUnitInput>;

Corpus corpus(const std::size_t size) {
    Corpus result;
    result.reserve(size);
    for(std::size_t id = 1; id <= size; ++id) result.push_back(input(id));
    return result;
}

struct Hit {
    std::uint64_t id;
    double score;
};

// Independent brute-force arithmetic, TF, DF, N and lengths computed from
// original fixture tokens, never from either reconstructed index.
std::vector<Hit> oracle(const Corpus& records, const Query& query) {
    std::size_t total = 0;
    for(const auto& record : records) total += record.normalized_tokens.size();
    const double n = static_cast<double>(records.size());
    const double average_length = static_cast<double>(total) / n;
    std::vector<double> idf;
    for(const auto& term : query.terms) {
        const auto df = static_cast<double>(std::count_if(records.begin(), records.end(),
            [&](const auto& record) {
                return std::find(record.normalized_tokens.begin(),
                    record.normalized_tokens.end(), term) != record.normalized_tokens.end();
            }));
        idf.push_back(std::log(1.0 + (n - df + 0.5) / (df + 0.5)));
    }
    std::vector<Hit> hits;
    for(const auto& record : records) {
        const double length = static_cast<double>(record.normalized_tokens.size());
        double score = 0.0;
        for(std::size_t i = 0; i < query.terms.size(); ++i) {
            const auto tf = static_cast<double>(std::count(record.normalized_tokens.begin(),
                record.normalized_tokens.end(), query.terms[i]));
            if(tf > 0) score += idf[i] * tf * 2.5 / (tf + 1.5 * (0.25 + 0.75 * length / average_length));
        }
        if(score > 0) hits.push_back(Hit{record.unit_id.value(), score});
    }
    std::sort(hits.begin(), hits.end(), [](const auto& lhs, const auto& rhs) {
        return lhs.score == rhs.score ? lhs.id < rhs.id : lhs.score > rhs.score;
    });
    return hits;
}

RetrievalQuery request(const Query& query) {
    RetrievalQuery result;
    result.text = query.text;
    result.limit = kTopK;
    return result;
}

PersistentLexicalCandidateOptions ranking(const std::size_t size) {
    PersistentLexicalCandidateOptions options;
    options.max_candidates = size;
    options.max_postings_per_term = size;
    options.scoring = PersistentLexicalScoring::Bm25;
    return options;
}

void verify(const PersistentLexicalCandidateResponse& result, const std::vector<Hit>& expected,
    const Corpus& records, const bool full = false, const bool segmented = false) {
    require(result.completeness == PersistentLexicalCandidateCompleteness::Complete,
        "unexpected incomplete result");
    // PinnedSnapshot on the segmented adapter is lexical-local, not a
    // product admission or hydration claim.
    require(result.frontier.consistency == (segmented ? LexicalReadConsistency::PinnedSnapshot
                                                     : LexicalReadConsistency::NonLinearizable),
        "lexical frontier label differs from the underlying backend");
    const auto count = full ? expected.size() : std::min(kTopK, expected.size());
    require(result.candidates.size() == count, "BM25 result count differs from independent oracle");
    for(std::size_t i = 0; i < count; ++i) {
        const auto& candidate = result.candidates[i];
        require(candidate.identity.knowledge_unit_id.value() == expected[i].id,
            "BM25 rank or tie order differs from independent oracle");
        const auto& item = *std::find_if(records.begin(), records.end(), [&](const auto& r) {
            return r.unit_id == candidate.identity.knowledge_unit_id;
        });
        require(candidate.scope_id == kScope && candidate.resource_id == item.resource_id
            && candidate.resource_generation == item.resource_generation
            && candidate.identity.unit_revision == item.unit_revision
            && candidate.projection_version.projection_revision == item.projection_version.projection_revision
            && candidate.projection_version.derivation_generation == item.projection_version.derivation_generation
            && candidate.projection_version.derivation_fingerprint == item.projection_version.derivation_fingerprint,
            "BM25 persistent observation differs from fixture provenance");
        require(std::isfinite(candidate.identity.score)
            && std::abs(candidate.identity.score - expected[i].score)
                <= std::max(1e-6, 1e-5 * std::abs(expected[i].score)),
            "BM25 score differs from independent oracle");
    }
}

// One immutable reconstructed value per cache instance, owned by a fixed,
// non-replaced context/flat index; native IDs are not global keys. The entry
// holds no transaction or borrowed MDBX bytes.
class Cache final {
    struct Entry {
        std::uint64_t transaction_id;
        FlatLexicalIndex index;
        LexicalReadFrontier frontier;
    };

public:
    struct View {
        std::shared_ptr<const Entry> owner;
        mdbxc::Transaction pin;
        const FlatLexicalIndex& index;
        const LexicalReadFrontier& frontier;
    };

    Cache(Context context, const MdbxPersistentLexicalIndex& flat)
        : context_(std::move(context)), flat_(flat) {}

    void evict() {
        const std::lock_guard<std::mutex> lock{mutex_};
        entry_.reset();
    }

    template<typename AfterCapture>
    View read(bool& hit, AfterCapture after_capture) {
        std::uint64_t before;
        {
            auto txn = transaction();
            before = transaction_id(txn);
            const std::lock_guard<std::mutex> lock{mutex_};
            if(entry_ && entry_->transaction_id == before) {
                hit = true;
                return View{entry_, std::move(txn), entry_->index, entry_->frontier};
            }
        }

        // The current public flat adapter opens its own read transaction. Use
        // a conservative bracket on a miss instead of casting its opaque pin.
        // A concurrent committed change invalidates the fill; do not retry.
        hit = false;
        auto captured = flat_.read_snapshot();
        captured.read_transaction_owner.reset();
        after_capture();
        auto txn = transaction();
        require(transaction_id(txn) == before, "cache fill changed MDBX snapshot; aborted");
        auto entry = std::make_shared<const Entry>(
            Entry{before, std::move(captured.index), std::move(captured.frontier)});
        {
            const std::lock_guard<std::mutex> lock{mutex_};
            if(!entry_ || entry_->transaction_id <= before) entry_ = entry;
        }
        return View{entry, std::move(txn), entry->index, entry->frontier};
    }

    View read(bool& hit) {
        return read(hit, [] {});
    }

    std::uint64_t observed_id() const {
        const auto txn = transaction();
        return transaction_id(txn);
    }

private:
    mdbxc::Transaction transaction() const {
        return context_->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    }

    static std::uint64_t transaction_id(const mdbxc::Transaction& txn) {
        const auto id = mdbx_txn_id(txn.handle());
        require(id != 0, "inactive native read snapshot");
        return id;
    }

    Context context_;
    const MdbxPersistentLexicalIndex& flat_;
    std::mutex mutex_;
    std::shared_ptr<const Entry> entry_;
};

struct FlatEnvironment {
    Context context;
    MdbxPersistentLexicalIndex index;
    Cache cache;

    explicit FlatEnvironment(const fs::path& path)
        : context(MdbxStorageContext::open(path.string())), index(flat_options(context)),
          cache(context, index) {}
};

struct SegmentedEnvironment {
    Context context;
    MdbxSegmentedLexicalIndex index;

    explicit SegmentedEnvironment(const fs::path& path)
        : context(MdbxStorageContext::open(path.string())), index(segmented_options(context)) {}
};

void row(const char* arm, const char* phase, const char* query, const std::size_t repeat,
    const std::int64_t ns, const std::size_t postings = 0, const char* cache = "-",
    const Profile& profile = {}) {
    std::cout << arm << '\t' << phase << '\t' << query << '\t' << repeat << '\t' << ns
        << '\t' << postings << '\t' << cache << '\t' << profile.value_bytes;
    for(const auto value : profile.ns) std::cout << '\t' << value;
    std::cout << '\n';
}

void header() {
    std::cout << "arm\tphase\tquery\tsample\twall_ns\tpostings\tcache\tvalue_bytes"
        "\tfetch_copy_ns\tdecode_ns\tdecode_validation_ns\treconstruct_ns"
        "\tposting_prefix_ns\tbm25_ns\tselection_ns\n";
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

void page_observation(const char* arm, const Context& context) {
    auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    MDBX_envinfo info{};
    require(mdbx_env_info_ex(nullptr, txn.handle(), &info, sizeof(info)) == MDBX_SUCCESS,
        "failed to observe MDBX geometry");
    row(arm, "mdbx", "file_length_bytes", 0, static_cast<std::int64_t>(info.mi_dxb_fsize));
    row(arm, "mdbx", "allocated_bytes", 0, static_cast<std::int64_t>(info.mi_dxb_fallocated));
    row(arm, "mdbx", "page_bytes", 0, info.mi_dxb_pagesize);
    row(arm, "mdbx", "last_page_number", 0, static_cast<std::int64_t>(info.mi_last_pgno));
    row(arm, "mdbx", "copy_on_write_pages", 0, static_cast<std::int64_t>(info.mi_pgop_stat.cow));
}

template<typename Environment>
void prepare(const char* name, const fs::path& path, const Corpus& records) {
    Environment env{path};
    const auto from = Clock::now();
    for(const auto& record : records) env.index.upsert(record);
    row(name, "insert", "-", 0, elapsed_ns(from));
    auto replacement = input(1, 2);
    const auto replace = Clock::now();
    env.index.upsert(replacement, expected_state(records.front()));
    row(name, "replace", "-", 0, elapsed_ns(replace));
    const auto erase = Clock::now();
    require(env.index.erase(KnowledgeUnitId{records.back().unit_id}), "erase control failed");
    row(name, "erase", "-", 0, elapsed_ns(erase));
    env.index.upsert(input(1, 3), expected_state(replacement));
    env.index.upsert(input(records.back().unit_id.value()));
    page_observation(name, env.context);
}

// The measured frozen dataset is the lifecycle state written by prepare:
// first record revision 3, last record reinserted, all other records unchanged.
Corpus frozen(const std::size_t size) {
    auto records = corpus(size);
    records.front() = input(1, 3);
    return records;
}

PersistentLexicalCandidateResponse cached_rank(FlatEnvironment& env, StandardTokenizer& tokenizer,
    const PersistentLexicalCandidateOptions& options, const RetrievalQuery& query,
    bool& hit, const bool limit = true) {
    return rank(&tokenizer, options, query, limit, [&] { return env.cache.read(hit); });
}

void fresh(const fs::path& root, const Corpus& records, const std::string& arm,
    const std::size_t query_index) {
    StandardTokenizer tokenizer;
    const auto options = ranking(records.size());
    const auto& query = kQueries.at(query_index);
    const auto built_query = request(query);
    PersistentLexicalCandidateResponse actual;
    const auto open = Clock::now();
    if(arm == "B3-full") {
        SegmentedEnvironment env{root / "segmented.mdbx"};
        row(arm.c_str(), "open", query.label, 0, elapsed_ns(open));
        const auto read = Clock::now();
        actual = rank(&tokenizer, options, built_query, true,
            [&] { return env.index.read_snapshot(); });
        row(arm.c_str(), "fresh", query.label, 0, elapsed_ns(read), actual.examined_postings);
    } else {
        FlatEnvironment env{root / "flat.mdbx"};
        MdbxPersistentLexicalCandidateAdapter actual_baseline{env.index, tokenizer, options};
        row(arm.c_str(), "open", query.label, 0, elapsed_ns(open));
        const auto read = Clock::now();
        bool hit = false;
        actual = arm == "B0" ? actual_baseline.generate(built_query)
                             : cached_rank(env, tokenizer, options, built_query, hit);
        const auto ns = elapsed_ns(read);
        require(!hit, "unexpected fresh-process cache hit");
        row(arm.c_str(), "fresh", query.label, 0, ns, actual.examined_postings,
            arm == "B2" ? "miss" : "-");
    }
    verify(actual, oracle(records, query), records, false, arm == "B3-full");
}

void warm(const fs::path& root, const Corpus& records, const std::size_t repeats) {
    StandardTokenizer tokenizer;
    const auto options = ranking(records.size());
    FlatEnvironment flat{root / "flat.mdbx"};
    SegmentedEnvironment segmented{root / "segmented.mdbx"};
    MdbxPersistentLexicalCandidateAdapter actual_baseline{flat.index, tokenizer, options};
    ProfiledFlatIndex profiled{flat_options(flat.context)};
    bool unused_hit = false;
    static_cast<void>(cached_rank(flat, tokenizer, options, request(kQueries[0]), unused_hit));

    for(std::size_t q = 0; q < kQueries.size(); ++q) {
        const auto& query = kQueries[q];
        const auto expected = oracle(records, query);
        const auto built_query = request(query);
        const auto full = actual_baseline.generate_window(built_query);
        verify(full, expected, records, true);
        verify(cached_rank(flat, tokenizer, options, built_query, unused_hit, false),
            expected, records, true);
        verify(rank(&tokenizer, options, built_query, false,
            [&] { return segmented.index.read_snapshot(); }), expected, records, true, true);

        for(std::size_t i = 0; i < repeats; ++i) {
            // Rotate arm order; never use the instrumented build as B0.
            for(std::size_t arm = 0; arm < 3; ++arm) {
                const auto variant = (i + arm) % 3;
                const auto read = Clock::now();
                bool hit = false;
                const auto actual = variant == 0 ? actual_baseline.generate(built_query)
                    : variant == 1 ? cached_rank(flat, tokenizer, options, built_query, hit)
                    : rank(&tokenizer, options, built_query, true,
                        [&] { return segmented.index.read_snapshot(); });
                const auto ns = elapsed_ns(read);
                require(variant != 1 || hit, "stable warm cache unexpectedly missed");
                row(variant == 0 ? "B0" : variant == 1 ? "B2" : "B3-full",
                    "repeated", query.label, i, ns, actual.examined_postings,
                    variant == 1 ? "hit" : "-");
                verify(actual, expected, records, false, variant == 2);
            }
        }
        Profile profile;
        active_profile = &profile;
        const auto from = Clock::now();
        try {
            const auto result = rank<true>(&tokenizer, options, built_query, true,
                [&] { return profiled.read_snapshot(); });
            const auto ns = elapsed_ns(from);
            active_profile = nullptr;
            row("B0-profile", "diagnostic", query.label, 0, ns, result.examined_postings, "-", profile);
            verify(result, expected, records);
        } catch(...) {
            active_profile = nullptr;
            throw;
        }
    }

    // Warm process, interleaved query mix; do not conflate with one repeated
    // query or with independent real requests.
    for(std::size_t i = 0; i < repeats; ++i) {
        for(std::size_t j = 0; j < kQueries.size(); ++j) {
            const auto q = (j + i) % kQueries.size();
            const auto& query = kQueries[q];
            const auto built_query = request(query);
            const auto expected = oracle(records, query);
            for(std::size_t arm = 0; arm < 3; ++arm) {
                const auto variant = (i + j + arm) % 3;
                const auto read = Clock::now();
                bool hit = false;
                const auto actual = variant == 0 ? actual_baseline.generate(built_query)
                    : variant == 1 ? cached_rank(flat, tokenizer, options, built_query, hit)
                    : rank(&tokenizer, options, built_query, true,
                        [&] { return segmented.index.read_snapshot(); });
                const auto ns = elapsed_ns(read);
                require(variant != 1 || hit, "stable mixed cache unexpectedly missed");
                row(variant == 0 ? "B0" : variant == 1 ? "B2" : "B3-full",
                    "mixed", query.label, i, ns, actual.examined_postings,
                    variant == 1 ? "hit" : "-");
                verify(actual, expected, records, false, variant == 2);
            }
        }
    }
}

template<typename Work>
void rejects(Work work, const char* expected_diagnostic, const char* message) {
    try { work(); } catch(const std::runtime_error& error) {
        require(std::string_view(error.what()) == expected_diagnostic, "unexpected rejection diagnostic");
        return;
    }
    throw std::runtime_error(message);
}

void controls(const fs::path& root, Corpus records) {
    FlatEnvironment flat{root / "flat.mdbx"};
    SegmentedEnvironment segmented{root / "segmented.mdbx"};
    StandardTokenizer tokenizer;
    const auto options = ranking(records.size());
    const auto query = request(kQueries[0]);
    MdbxPersistentLexicalCandidateAdapter baseline{flat.index, tokenizer, options};

    const auto check_cache = [&](const char* phase, const bool expected_hit) {
        bool hit = false;
        const auto start = Clock::now();
        const auto actual = cached_rank(flat, tokenizer, options, query, hit);
        const auto ns = elapsed_ns(start);
        require(hit == expected_hit, "cache state differs from expected hit/miss");
        const auto expected = oracle(records, kQueries[0]);
        verify(actual, expected, records);
        verify(baseline.generate(query), expected, records);
        verify(rank(&tokenizer, options, query, true,
            [&] { return segmented.index.read_snapshot(); }), expected, records, false, true);
        row("B2", phase, "rare", 0, ns, actual.examined_postings, hit ? "hit" : "miss");
    };

    check_cache("miss", false);
    check_cache("hit", true);
    flat.cache.evict();
    check_cache("evict", false);
    flat.index.set_failure_injection_for_testing(
        MdbxPersistentLexicalIndexFaultPoint::AfterWriteBeforeCommit);
    rejects([&] { flat.index.upsert(input(2, 2), expected_state(records[1])); },
        "injected persistent lexical interruption after write", "expected injected rolled-back write");
    check_cache("rollback", true);

    auto unrelated = mdbxc::KeyValueTable<std::string, std::string>(flat.context->connection(), kTable);
    unrelated.insert_or_assign("unrelated", "new-other-key");
    check_cache("unrelated-invalidate", false);
    flat.cache.evict();
    rejects([&] {
        bool hit = false;
        (void)flat.cache.read(hit, [&] {
            unrelated.insert_or_assign("unrelated", "different-other-key");
        });
    }, "cache fill changed MDBX snapshot; aborted", "cache filled against a changed snapshot");
    check_cache("refill-after-changed-snapshot", false);

    const auto prior = expected_state(records[1]);
    records[1] = input(2, 2);
    flat.index.upsert(records[1], prior);
    segmented.index.upsert(records[1], prior);
    check_cache("replace-invalidate", false);
    require(flat.index.erase(records.front().unit_id), "flat erase failed");
    require(segmented.index.erase(records.front().unit_id), "seg erase failed");
    records.erase(records.begin());
    check_cache("erase-invalidate", false);

    FlatEnvironment second_env{root / "second.mdbx"};
    {
        bool hit = true;
        const auto empty = cached_rank(second_env, tokenizer, options, query, hit);
        require(!hit && empty.candidates.empty(), "foreign environment consumed another cache");
    }

    // The test changes malformed bytes using an ordinary committed MDBX
    // write. It does not purport to detect silent media corruption on hits.
    const auto key = std::string{"flat-v2\x1f" "626d32352d7374756479\x1f"}
        + std::to_string(static_cast<std::uint16_t>(ProjectionKind::Original));
    const auto payload = unrelated.find(key);
    require(payload.has_value(), "expected actual flat serialized value");
    unrelated.insert_or_assign(key, "not-a-flat-v2-value");
    rejects([&] { bool hit = false; (void)cached_rank(flat, tokenizer, options, query, hit); },
        "persistent lexical payload has an invalid size",
        "warm cache hid committed malformed write");
    rejects([&] { (void)baseline.generate(query); },
        "persistent lexical payload has an invalid size", "baseline accepted malformed payload");
    unrelated.insert_or_assign(key, *payload);
    check_cache("restore-after-malformed", false);

    // A proposed selective decoder cannot count serialized unit rows as
    // population: the validated replay ignores an exact duplicate and rejects
    // a conflicting duplicate, even if the duplicated unit is off-query.
    const auto expected = oracle(records, kQueries[0]);
    unrelated.insert_or_assign(key, duplicate_flat_row_for_research(*payload, false));
    verify(baseline.generate(query), expected, records);
    unrelated.insert_or_assign(key, duplicate_flat_row_for_research(*payload, true));
    rejects([&] { (void)baseline.generate(query); },
        "conflicting flat lexical content for the same revision", "B0 accepted conflicting duplicate");
    unrelated.insert_or_assign(key, *payload);
    check_cache("restore-after-duplicate-controls", false);
    row("B1-control", "exact-duplicate-idempotent", "rare", 0, 0);
    row("B1-control", "conflicting-duplicate-rejected", "rare", 0, 0);

    auto bounded = options;
    bounded.max_postings_per_term = 1;
    bounded.max_candidates = 1;
    MdbxPersistentLexicalCandidateAdapter limited_baseline{flat.index, tokenizer, bounded};
    const auto budget_query = request(kQueries[1]);
    const auto reference = limited_baseline.generate(budget_query);
    bool hit = false;
    const auto cached = cached_rank(flat, tokenizer, bounded, budget_query, hit);
    const auto seg = rank(&tokenizer, bounded, budget_query, true,
        [&] { return segmented.index.read_snapshot(); });
    require(hit && reference.completeness == PersistentLexicalCandidateCompleteness::Truncated
        && cached.completeness == reference.completeness && seg.completeness == reference.completeness
        && cached.examined_postings == reference.examined_postings
        && seg.examined_postings == reference.examined_postings
        && cached.candidates.size() == 1 && seg.candidates.size() == 1
        && cached.candidates.front().identity.knowledge_unit_id == reference.candidates.front().identity.knowledge_unit_id
        && seg.candidates.front().identity.knowledge_unit_id == reference.candidates.front().identity.knowledge_unit_id,
        "optimized arm changed candidate work budget/completeness");

    // Eviction does not invalidate a view already owned by another reader.
    std::array<std::exception_ptr, 4> errors{};
    std::array<std::thread, 4> readers;
    for(std::size_t r = 0; r < readers.size(); ++r) {
        readers[r] = std::thread([&, r] {
            try {
                StandardTokenizer local;
                for(std::size_t i = 0; i < 8; ++i) {
                    if(r == 0) flat.cache.evict();
                    bool found = false;
                    verify(cached_rank(flat, local, options, query, found), expected, records);
                }
            } catch(...) { errors[r] = std::current_exception(); }
        });
    }
    for(auto& reader : readers) reader.join();
    for(const auto& error : errors) if(error) std::rethrow_exception(error);
}

std::size_t number(const char* text, const std::size_t upper) {
    std::size_t value = 0;
    const auto end = text + std::char_traits<char>::length(text);
    const auto converted = std::from_chars(text, end, value);
    require(converted.ec == std::errc{} && converted.ptr == end && value <= upper, "invalid numeric argument");
    return value;
}

void external_control(const fs::path& root, Corpus records) {
    FlatEnvironment flat{root / "flat.mdbx"};
    StandardTokenizer tokenizer;
    bool hit = false;
    const auto options = ranking(records.size());
    const auto query = request(kQueries[0]);
    verify(cached_rank(flat, tokenizer, options, query, hit), oracle(records, kQueries[0]), records);
    const auto original = flat.cache.observed_id();
    { std::ofstream ready{root / "external-reader-ready"}; ready << "ready\n";
      require(static_cast<bool>(ready), "could not publish external-reader ready marker"); }
    std::string signal;
    require(static_cast<bool>(std::getline(std::cin, signal)) && signal == "committed",
        "external control writer did not acknowledge commit");
    require(flat.cache.observed_id() != original, "external commit did not change read snapshot ID");
    records[1] = input(2, 2);
    const auto from = Clock::now();
    const auto actual = cached_rank(flat, tokenizer, options, query, hit);
    const auto ns = elapsed_ns(from);
    require(!hit, "external commit failed to invalidate cache");
    verify(actual, oracle(records, kQueries[0]), records);
    row("B2", "external-invalidate", "rare", 0, ns, actual.examined_postings, "miss");
}

} // namespace

int main(const int argc, char** argv) {
    try {
        if(argc == 2 && std::string_view{argv[1]} == "--source") {
            std::cout << PERSISTENT_BM25_SOURCE_COMMIT << '\n';
            return 0;
        }
        require(argc >= 4, "usage: runner prepare|fresh|warm|controls|external-reader|external-writer DIR N [ARGS]");
        const std::string mode{argv[1]};
        const fs::path root{argv[2]};
        const auto size = number(argv[3], 8'192U);
        require(size >= 16U, "fixture requires at least 16 records");
        if(mode == "external-reader") {
            external_control(root, frozen(size));
            return 0;
        }
        header();
        if(mode == "prepare") {
            require(fs::create_directory(root), "refusing to overwrite an existing experiment directory");
            const auto records = corpus(size);
            prepare<FlatEnvironment>("B0", root / "flat.mdbx", records);
            prepare<SegmentedEnvironment>("B3-full", root / "segmented.mdbx", records);
        } else if(mode == "fresh" && argc == 6) {
            const std::string arm{argv[4]};
            require(arm == "B0" || arm == "B2" || arm == "B3-full", "unknown arm");
            fresh(root, frozen(size), arm, number(argv[5], kQueries.size() - 1));
        } else if(mode == "warm" && argc == 5) {
            warm(root, frozen(size), number(argv[4], 500));
        } else if(mode == "controls") {
            controls(root, frozen(size));
        } else if(mode == "external-writer") {
            FlatEnvironment env{root / "flat.mdbx"};
            env.index.upsert(input(2, 2), expected_state(input(2)));
        } else {
            throw std::runtime_error("invalid mode or arguments");
        }
        row(mode == "fresh" ? argv[4] : "aggregate", "process", "peak_rss_bytes", 0,
            static_cast<std::int64_t>(peak_rss_bytes()));
        return 0;
    } catch(const std::exception& error) {
        std::cerr << "persistent BM25 research: " << error.what() << '\n';
        return 1;
    }
}
