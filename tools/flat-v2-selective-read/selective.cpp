#include "MdbxPersistentLexicalReadInternal.hpp"

#include <agent_memory/lexical/LexicalSegmentEncoding.hpp>
#include <agent_memory/lexical/StandardTokenizer.hpp>
#include <mdbx_containers/KeyValueTable.hpp>
#include <mdbx_containers/common/Config.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>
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

using namespace agent_memory;
using namespace agent_memory::mdbx_detail;
using Clock = std::chrono::steady_clock;

struct Query {
    std::string_view label;
    const char* text;
    std::vector<std::string_view> terms;
};

const std::array<Query, 6> queries{{
    {"rare", "rare", {"rare"}},
    {"common", "common", {"common"}},
    {"mixed", "odd rare", {"odd", "rare"}},
    {"repeated", "common common odd", {"common", "common", "odd"}},
    {"absent", "absent", {"absent"}},
    {"ties", "twin", {"twin"}},
}};

const ScopeId scope{"bm25-study"};

void require(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

// Analytic oracle for the retained frozen corpus of the reconstruction
// study: 14*N total tokens, unit 1 replaced to revision 3, last reinserted.
std::size_t df(std::string_view term, std::size_t n) {
    if(term == "common" || term == "filler") return n;
    if(term == "odd") return n / 2;
    if(term == "rare") return n / 16;
    if(term == "twin") return n / 4;
    return 0;
}

std::size_t tf(std::string_view term, std::size_t unit) {
    if(term == "common") return 2;
    if(term == "odd") return unit % 2;
    if(term == "rare") return unit == 1 ? 4 : (unit % 16 == 1 ? 1 : 0);
    if(term == "twin") return unit % 4 == 2 ? 1 : 0;
    return 0;
}

auto oracle(const Query& query, std::size_t n) {
    std::vector<std::pair<std::size_t, double>> hits;
    for(std::size_t unit = 1; unit <= n; ++unit) {
        const auto length = 8U + (unit % 4U) * 4U;
        double score = 0;
        for(const auto term : query.terms) {
            const auto term_frequency = static_cast<double>(tf(term, unit));
            const auto document_frequency = static_cast<double>(df(term, n));
            if(term_frequency == 0) continue;
            const auto idf = std::log1p((static_cast<double>(n) - document_frequency + 0.5)
                                      / (document_frequency + 0.5));
            score += idf * term_frequency * 2.5 /
                (term_frequency + 1.5 * (0.25 + 0.75 * static_cast<double>(length) / 14.0));
        }
        if(score > 0) hits.emplace_back(unit, score);
    }
    std::sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    });
    return hits;
}

void verify(const PersistentLexicalCandidateResponse& result, const Query& query, std::size_t n) {
    const auto expected = oracle(query, n);
    std::size_t visits = 0;
    for(const auto term : query.terms) visits += df(term, n);
    require(result.completeness == PersistentLexicalCandidateCompleteness::Complete &&
                result.diagnostic.empty() && result.examined_postings == visits &&
                result.candidates.size() == expected.size() &&
                result.frontier.consistency == LexicalReadConsistency::NonLinearizable &&
                result.frontier.publication_sequence.value() == n + 5 &&
                result.frontier.active_snapshot.statistics_generation == n + 5,
            "result frontier, completeness or work disagrees with frozen oracle");
    for(std::size_t rank = 0; rank < expected.size(); ++rank) {
        const auto& hit = result.candidates[rank];
        const auto [unit, score] = expected[rank];
        const auto revision = unit == 1 ? 3U : 1U;
        require(hit.identity.knowledge_unit_id.value() == unit && hit.scope_id == scope &&
                    hit.resource_id == ResourceId{"resource-" + std::to_string(unit)} &&
                    hit.identity.projection_kind == ProjectionKind::Original &&
                    hit.resource_generation == revision && hit.identity.unit_revision == revision &&
                    hit.projection_version.unit_revision_at_build == revision &&
                    hit.projection_version.projection_revision == revision &&
                    hit.projection_version.derivation_generation == 1 &&
                    hit.projection_version.derivation_fingerprint == "original-v1" &&
                    std::abs(hit.identity.score - score) <= std::max(1e-6, std::abs(score) * 1e-5),
                "result order, score or revision differs from frozen oracle");
    }
}

std::uint64_t peak_working_set() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    require(GetProcessMemoryInfo(GetCurrentProcess(), &counters, counters.cb) != 0,
            "GetProcessMemoryInfo failed");
    return counters.PeakWorkingSetSize;
#else
    rusage counters{};
    require(getrusage(RUSAGE_SELF, &counters) == 0, "getrusage failed");
#ifdef __APPLE__
    return counters.ru_maxrss;
#else
    return static_cast<std::uint64_t>(counters.ru_maxrss) * 1024;
#endif
#endif
}

void run(std::string_view mode, const char* path, std::size_t n, std::size_t repeats) {
    require(std::filesystem::is_regular_file(path), "retained fixture copy is missing");
    mdbxc::Config storage;
    storage.pathname = path;
    storage.no_subdir = true;
    storage.relative_to_exe = false;
    storage.read_only = true;
    const auto context = MdbxStorageContext::attach(mdbxc::Connection::create(storage));
    MdbxPersistentLexicalIndexOptions config;
    config.context = context;
    config.table_prefix = "bm25_study";
    std::array<std::uint8_t, 16> epoch{};
    epoch.front() = 47;
    config.descriptor = {{scope, ProjectionKind::Original, LexicalStatisticsEpoch{epoch}},
        "original", 1, "standard-v1", "lowercase-v1", {kLexicalSegmentLayoutVersion}};
    MdbxPersistentLexicalIndex index{config};
    PersistentLexicalCandidateOptions bm25;
    bm25.scoring = PersistentLexicalScoring::Bm25;
    bm25.max_candidates = n;
    bm25.max_postings_per_term = n;
    StandardTokenizer tokenizer;

    const auto read_query = [&](bool selected, const Query& q, const mdbxc::Transaction& txn) {
        const RetrievalQuery query{q.text, std::nullopt, 10, {}};
        if(selected) return score_selected_persistent_lexical_window(index, txn, query, tokenizer, bm25);
        const auto full = PersistentLexicalReadAccess::capture(index, txn);
        return score_persistent_lexical_window(full, query, tokenizer, bm25);
    };

    if(mode == "verify") {
        mdbxc::KeyValueTable<std::string, std::string> raw{
            context->connection(), "bm25_study_lexical_posting_segments"};
        auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto key = std::string{"flat-v2\x1f" "626d32352d7374756479\x1f" "1"};
        const auto payload = raw.find(key, txn).value();
        const auto full = PersistentLexicalReadAccess::capture(index, txn);
        std::size_t full_postings = 0;
        for(const auto& term : full.index.token_dictionary_for_storage()) {
            const auto count = full.index.posting_count(term.second);
            require(count == df(term.first, n), "full term population differs from frozen oracle");
            full_postings += count;
        }
        require(full_postings == 2*n + n/2 + n/4 + n/16 && full.index.size() == n &&
                    full.index.collection_stats().total_token_count == 14*n,
                "full fixture population differs from frozen oracle");
        for(const auto& q : queries) {
            const RetrievalQuery query{q.text, std::nullopt, 10, {}};
            const auto b0 = score_persistent_lexical_window(full, query, tokenizer, bm25);
            SelectiveLexicalReadWork work;
            const auto b1 = score_selected_persistent_lexical_window(index, txn, query, tokenizer, bm25, &work);
            verify(b0, q, n);
            verify(b1, q, n);
            for(std::size_t rank = 0; rank < b0.candidates.size(); ++rank) {
                require(b0.candidates[rank].identity.score == b1.candidates[rank].identity.score,
                        "arms disagree on exact FP32 score");
            }
            std::size_t expected_postings = 0;
            for(std::size_t i = 0; i < q.terms.size(); ++i) {
                if(std::find(q.terms.begin(), q.terms.begin() + i, q.terms[i]) == q.terms.begin() + i) {
                    expected_postings += df(q.terms[i], n);
                }
            }
            require(work.payload_bytes == payload.size() && work.decoded_rows == n &&
                        work.decoded_tokens == 14*n && work.postings_constructed == expected_postings,
                    "selective work differs from fixture and term oracle");
            std::cout << "verify\t" << q.label << '\t' << n << '\t' << payload.size() << '\t'
                << work.decoded_rows << '\t' << work.decoded_tokens << '\t' << full_postings << '\t'
                << work.postings_constructed << '\t' << b1.examined_postings << '\t'
                << b1.candidates.size() << '\n';
        }
    } else if(mode == "time") {
        for(const auto& q : queries) {
            auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            (void)read_query(false, q, txn);
            (void)read_query(true, q, txn);
        }
        for(std::size_t sample = 0; sample < repeats; ++sample) {
            for(std::size_t i = 0; i < queries.size(); ++i) {
                const auto query_index = (i + sample) % queries.size();
                const auto& q = queries[query_index];
                auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
                for(std::size_t arm = 0; arm < 2; ++arm) {
                    const bool selected = (arm + sample + query_index) % 2 != 0;
                    const auto from = Clock::now();
                    const auto result = read_query(selected, q, txn);
                    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - from).count();
                    require(result.completeness == PersistentLexicalCandidateCompleteness::Complete,
                            "timing run unexpectedly incomplete");
                    std::cout << "time\t" << (selected ? "B1" : "B0") << '\t' << q.label << '\t'
                        << sample << '\t' << arm << '\t' << ns << '\t' << result.examined_postings
                        << '\t' << result.candidates.size() << '\n';
                }
            }
        }
    } else if(mode == "B0" || mode == "B1") {
        const auto before = peak_working_set();
        for(const auto& q : queries) {
            auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            (void)read_query(mode == "B1", q, txn);
        }
        std::cout << "process\t" << mode << '\t' << before << '\t' << peak_working_set() << '\n';
    } else {
        throw std::invalid_argument("expected verify/time/B0/B1");
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        if(argc == 2 && std::string_view{argv[1]} == "--source") {
            std::cout << SELECTIVE_SOURCE_COMMIT << '\t' << SELECTIVE_DRIVER_SHA << '\n';
            return 0;
        }
        require(argc == 5, "usage: selective-read verify/time/B0/B1 DB size repeats");
        const auto size = std::stoul(argv[3]);
        const auto repeats = std::stoul(argv[4]);
        require((size == 128 || size == 512 || size == 2048) && repeats > 0 && repeats <= 64,
                "unsupported corpus size or repetition count");
        run(argv[1], argv[2], size, repeats);
        return 0;
    } catch(const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
