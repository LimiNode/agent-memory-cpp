#include <agent_memory/lexical/FlatLexicalIndex.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <map>
#include <optional>
#include <queue>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
namespace am = agent_memory;
using Unit = am::KnowledgeUnitId;
using Terms = std::vector<std::string>;
using Corpus = std::vector<std::pair<Unit, Terms>>;
using Eligibility = std::set<Unit>;

struct Hit final { Unit unit; float score; };

bool better(const Hit& a, const Hit& b) {
    return a.score == b.score ? a.unit < b.unit : a.score > b.score;
}

void expect(bool success, const char* message) {
    if(!success) throw std::runtime_error(message);
}

struct DaatRun final {
    std::vector<Hit> hits;
    std::size_t visited = 0;
    std::size_t scored = 0;
    std::size_t retained_peak = 0;
    bool complete = false;
};

struct Cursor final {
    const std::vector<am::FlatLexicalPosting>* postings;
    std::size_t at = 0;
    const am::FlatLexicalPosting* head() const {
        return at < postings->size() ? &(*postings)[at] : nullptr;
    }
};

bool agrees_with_unit(const am::FlatLexicalPosting& posting, const am::FlatLexicalUnitStats& stats) {
    const auto& a = posting.projection_version;
    const auto& b = stats.projection_version;
    return posting.resource_id == stats.resource_id && posting.resource_generation == stats.resource_generation &&
           a.unit_revision_at_build == stats.unit_revision && a.unit_revision_at_build == b.unit_revision_at_build &&
           a.projection_revision == b.projection_revision && a.derivation_generation == b.derivation_generation &&
           a.derivation_fingerprint == b.derivation_fingerprint;
}

// Test-only scorer for full posting lists from one validated live flat view.
// No storage/canonical claims are made about these already materialized rows.
DaatRun daat(const am::FlatLexicalIndex& index, const Terms& query, const Eligibility& eligible,
             const am::Bm25Options& options, std::size_t k, std::size_t max_visits, std::size_t max_scored) {
    expect(query.size() <= 16 && k > 0 && k <= 32, "DAAT fixture shape exceeds cap");
    std::map<am::TokenId, std::vector<am::FlatLexicalPosting>> postings;
    std::vector<Cursor> cursors;
    for(const auto& term : query) {
        const auto token = index.find_token_id(term);
        if(!token) continue;
        auto [at, inserted] = postings.try_emplace(*token);
        if(inserted) {
            const auto stats = index.find_token_stats(*token);
            const auto count = index.posting_count(*token);
            expect(stats ? stats->document_frequency == count : count == 0, "DAAT inconsistent posting DF");
            at->second = index.postings(*token);
        }
        if(!at->second.empty()) cursors.push_back({&at->second});
    }

    DaatRun result;
    std::priority_queue<Hit, std::vector<Hit>, decltype(&better)> top(&better);
    const auto collection = index.collection_stats();
    for(;;) {
        std::optional<Unit> smallest;
        for(const auto& cursor : cursors)
            if(const auto* head = cursor.head(); head && (!smallest || head->unit_id < *smallest))
                smallest = head->unit_id;
        if(!smallest) break;

        std::size_t matching = 0;
        for(const auto& cursor : cursors)
            if(const auto* head = cursor.head(); head && head->unit_id == *smallest) ++matching;
        if(matching > max_visits - result.visited) return result;
        result.visited += matching;
        const bool allowed = eligible.count(*smallest) != 0;
        if(allowed && result.scored == max_scored) return result;
        const auto unit = allowed ? index.find_unit_stats(*smallest) : std::nullopt;
        expect(!allowed || unit.has_value(), "DAAT unit statistics missing");
        float score = 0;
        for(auto& cursor : cursors) {
            const auto* head = cursor.head();
            if(!head || head->unit_id != *smallest) continue;
            ++cursor.at;
            // Same order as the adapter: one FP32 addition per original
            // occurrence. An ineligible row contributes no arithmetic.
            if(allowed) {
                expect(agrees_with_unit(*head, *unit), "DAAT posting and unit revision disagree");
                score += am::bm25_term_score(head->term_frequency, cursor.postings->size(), unit->token_count,
                    collection.unit_count, collection.total_token_count, options);
                expect(std::isfinite(score), "DAAT nonfinite accumulated score");
            }
        }
        if(!allowed) continue;
        ++result.scored;
        if(score <= 0) continue;
        const Hit hit{*smallest, score};
        if(top.size() < k) top.push(hit);
        else if(better(hit, top.top())) {
            top.pop();
            top.push(hit);
        }
        result.retained_peak = std::max(result.retained_peak, top.size());
    }
    result.hits.resize(top.size());
    for(auto at = result.hits.rbegin(); at != result.hits.rend(); ++at) {
        *at = top.top();
        top.pop();
    }
    result.complete = true;
    return result;
}

// Independent term-at-a-time map oracle over raw fixture tokens. The existing
// BM25 formula is shared by design; no postings or index counters feed this arm.
std::vector<Hit> exhaustive(const Corpus& corpus, const Terms& query, const Eligibility& eligible,
                            const am::Bm25Options& options) {
    std::size_t length = 0;
    for(const auto& doc : corpus) length += doc.second.size();
    std::map<Unit, float> sums;
    for(const auto& term : query) {
        const auto df = std::count_if(corpus.begin(), corpus.end(), [&](const auto& doc) {
            return std::find(doc.second.begin(), doc.second.end(), term) != doc.second.end();
        });
        if(!df) continue;
        for(const auto& [id, tokens] : corpus) {
            if(!eligible.count(id)) continue;
            const auto tf = std::count(tokens.begin(), tokens.end(), term);
            if(tf) sums[id] += am::bm25_term_score(tf, df, tokens.size(), corpus.size(), length, options);
        }
    }
    std::vector<Hit> hits;
    for(const auto& [unit, score] : sums)
        if(score > 0) hits.push_back({unit, score});
    std::sort(hits.begin(), hits.end(), better);
    return hits;
}

void check() {
    const Terms tie{"alpha", "alpha", "beta", "gamma"};
    const Corpus corpus{{Unit{401}, tie}, {Unit{7}, tie}, {Unit{0x100000001ULL}, tie},
        {Unit{120}, Terms(8, "rare")}, {Unit{2}, {"alpha", "alpha", "beta", "gamma", "pad"}},
        {Unit{256}, {"beta", "alpha"}}, {Unit{601}, {"noise"}},
        {Unit{111}, {"alpha", "gamma"}}, {Unit{513}, {"alpha", "alpha", "alpha"}}};
    const am::ScopeId scope{"scope:flat-daat-control"};
    const am::LexicalIndexDescriptor descriptor{{scope, am::ProjectionKind::Original,
        am::LexicalStatisticsEpoch{{42}}}, "agent_memory.search_projection.original", 1,
        "standard-tokenizer-v1", "lowercase-ascii-v1", {1}};
    am::FlatLexicalIndex index(descriptor);
    const auto insert = [&](Unit id, const Terms& tokens) {
        index.upsert({scope, id, am::ProjectionKind::Original, am::ResourceId{"resource:flat-daat"},
            3, 1, {1, 1, 1, "original-v1"}, tokens});
    };
    insert(Unit{98}, {"retired"});
    expect(index.erase(Unit{98}), "retired-term fixture was not inserted");
    Eligibility eligible;
    for(const auto& [id, tokens] : corpus) {
        insert(id, tokens); // Deliberately not in numeric ID order.
        if(id != Unit{120}) eligible.insert(id);
    }
    const Terms query{"gamma", "alpha", "beta", "alpha", "beta", "rare", "alpha", "gamma",
        "alpha", "retired", "unknown", "rare", "rare"};
    constexpr std::size_t visits = 2 * 5 + 4 * 7 + 2 * 5 + 3;
    constexpr std::size_t scored = 7;
    const am::Bm25Options options{};
    const auto expected = exhaustive(corpus, query, eligible, options);
    expect(expected.size() == scored && expected[0].unit == Unit{7} && expected[1].unit == Unit{401} &&
           expected[2].unit == Unit{0x100000001ULL} && expected[0].score == expected[2].score,
           "oracle did not exercise numeric ties at the cutoff");
    auto unconstrained = eligible;
    unconstrained.insert(Unit{120});
    expect(exhaustive(corpus, query, unconstrained, options).front().unit == Unit{120},
           "denied unit must lead when permitted");
    auto reordered = query;
    std::sort(reordered.begin(), reordered.end());
    expect(exhaustive(corpus, reordered, eligible, options).front().score != expected.front().score,
           "reordered FP32 mutation did not change the oracle score");
    for(const auto k : {1U, 2U, 3U, 7U, 8U}) {
        const auto result = daat(index, query, eligible, options, k, visits, scored);
        expect(result.complete && result.visited == visits && result.scored == scored &&
               result.hits.size() == std::min<std::size_t>(k, expected.size()) && result.retained_peak <= k,
               "DAAT result counts or top-K storage bound differs");
        for(std::size_t i = 0; i < result.hits.size(); ++i)
            expect(result.hits[i].unit == expected[i].unit && result.hits[i].score == expected[i].score,
                   "DAAT unit, FP32 score, or cutoff order differs");
    }
    for(const auto& result : {daat(index, query, eligible, options, 1, visits - 1, scored),
                              daat(index, query, eligible, options, 1, visits, scored - 1)})
        expect(!result.complete && result.hits.empty() && result.retained_peak == 1,
               "exhausted budget leaked a previously retained candidate");
    const auto denied = daat(index, query, {}, options, 1, visits, 0);
    expect(denied.complete && denied.hits.empty() && denied.visited == visits && denied.scored == 0,
           "denied postings consumed the scoring budget or escaped into results");
    const auto retired = daat(index, {"retired", "unknown"}, eligible, options, 1, 0, 0);
    expect(retired.complete && retired.visited == 0 && retired.hits.empty(), "known absence consumed a visit");

    const Eligibility near_tie{Unit{2}, Unit{7}};
    const am::Bm25Options near_options{options.k1, 0x1p-14F};
    const auto near = exhaustive(corpus, query, near_tie, near_options);
    expect(near.size() == 2 && near.front().unit == Unit{7} && near[0].score > near[1].score &&
           near[0].score - near[1].score < 1e-4F, "near-tie fixture lost its close reversed-ID order");
    const auto winner = daat(index, query, near_tie, near_options, 1, visits, 2);
    expect(winner.complete && winner.hits.size() == 1 && winner.hits.front().unit == near.front().unit &&
           winner.hits.front().score == near.front().score, "DAAT rounded a near tie into an ID tie");
}

} // namespace

int main() try {
    check();
    std::cout << "flat DAAT: 51 visits, 7 scored units, identical FP32 top-K\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
