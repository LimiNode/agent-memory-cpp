#include <agent_memory/index/ExactCosineScoringInternal.hpp>
#include <agent_memory/index/ExactVectorIndex.hpp>

#include <algorithm>
#include <cfenv>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

    using agent_memory::Embedding;
    using agent_memory::index_detail::CosineCandidate;
    using agent_memory::index_detail::kCosineMaxCandidates;
    using agent_memory::index_detail::kCosineMaxDimensions;
    using agent_memory::index_detail::rank_explicit_cosine;

    struct Row final {
        std::uint64_t id;
        Embedding embedding;
    };

    void emit_input(const char* name, const std::string& id, const Embedding& embedding) {
        std::cout << "input\t" << name << '\t' << id << '\t' << std::hex << std::setfill('0');
        for(const auto value : embedding.values) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            std::cout << std::setw(8) << bits;
        }
        std::cout << std::dec << '\n';
    }

    void emit(const char* name, const Embedding& query, const std::vector<Row>& rows) {
        std::vector<CosineCandidate> candidates;
        candidates.reserve(rows.size());
        emit_input(name, "query", query);
        for(const auto& row : rows) {
            emit_input(name, std::to_string(row.id), row.embedding);
            candidates.push_back({row.id, row.embedding});
        }
        const auto all = rank_explicit_cosine(query, candidates, rows.size());
        for(const auto& hit : all) {
            std::cout << "score\t" << name << '\t' << hit.id << '\t' << std::hexfloat << hit.score << '\n';
        }
        const std::set<std::size_t> limits{1, 2, rows.size(), rows.size() + 1};
        for(const auto limit : limits) {
            const auto hits = rank_explicit_cosine(query, candidates, limit);
            std::reverse(candidates.begin(), candidates.end());
            const auto reversed = rank_explicit_cosine(query, candidates, limit);
            std::reverse(candidates.begin(), candidates.end());
            if(hits.size() != std::min(limit, rows.size()) || hits.size() != reversed.size()) {
                throw std::runtime_error("inconsistent result count");
            }
            std::cout << "rank\t" << name << '\t' << limit;
            for(std::size_t i = 0; i < hits.size(); ++i) {
                if(hits[i].id != reversed[i].id || hits[i].score != reversed[i].score
                   || hits[i].score != all[i].score) {
                    throw std::runtime_error("input order or limit changed a computed score or rank");
                }
                std::cout << '\t' << hits[i].id;
            }
            std::cout << '\n';
        }
    }

    void expect_refusal(const char* name, const Embedding& query,
        const std::vector<CosineCandidate>& candidates, std::size_t limit = 1) {
        try {
            static_cast<void>(rank_explicit_cosine(query, candidates, limit));
        } catch(const std::invalid_argument&) {
            std::cout << "reject\t" << name << '\n';
            return;
        }
        throw std::runtime_error(std::string("accepted invalid request: ") + name);
    }

    void check_refusals() {
        const Embedding one{{1}}, zero{{-0.0F}}, empty{}, two{{1, 1}};
        const Embedding nan{{std::numeric_limits<float>::quiet_NaN()}};
        const Embedding inf{{-std::numeric_limits<float>::infinity()}};
        const Embedding oversized{std::vector<float>(kCosineMaxDimensions + 1)};
        expect_refusal("nan_query", nan, {{1, zero}});
        expect_refusal("nan_row", zero, {{1, one}, {2, nan}});
        expect_refusal("inf_query", inf, {{1, zero}});
        expect_refusal("inf_row", zero, {{1, inf}});
        expect_refusal("dim0", empty, {{1, empty}});
        expect_refusal("oversized_dim", oversized, {{1, oversized}});
        expect_refusal("different_dimensions", one, {{1, one}, {2, two}});
        expect_refusal("missing_vector", one, {{1, empty}});
        expect_refusal("empty_candidates", one, {});
        expect_refusal("duplicate_id", one, {{1, one}, {1, zero}});
        expect_refusal("zero_limit", one, {{1, one}}, 0);

        std::vector<CosineCandidate> cap;
        for(std::size_t i = kCosineMaxCandidates; i > 0; --i) {
            cap.push_back({i, one});
        }
        const auto hits = rank_explicit_cosine(one, cap, 1);
        if(hits.size() != 1 || hits.front().id != 1 || hits.front().score != 1.0) {
            throw std::runtime_error("exact cap did not keep the smallest of 1024 tied IDs");
        }
        std::cout << "accept\tcap1024\n";
        cap.push_back({kCosineMaxCandidates + 1, one});
        expect_refusal("cap1025", one, cap);

        const auto previous = std::fegetround();
        if(std::fesetround(FE_DOWNWARD) != 0) {
            throw std::runtime_error("test cannot set alternate floating-point rounding");
        }
        bool rejected = false;
        try {
            static_cast<void>(rank_explicit_cosine(one, {{1, one}}, 1));
        } catch(const std::runtime_error& error) {
            rejected = std::string(error.what()).find("rounding") != std::string::npos;
        }
        if(std::fesetround(previous) != 0 || !rejected) {
            throw std::runtime_error("non-nearest rounding was not refused");
        }
        std::cout << "reject\twrong_rounding\n";
    }

    void check_ranking_policies() {
        const Embedding query{{1.0F, 0.0F}};
        const Embedding axis{{1.0F, 0.0F}}, almost_axis{{1.0F, 0x1p-12F}};
        agent_memory::ExactVectorIndex index({
            2, agent_memory::SimilarityMetric::Cosine, false});
        index.upsert({agent_memory::ChunkId{"a"}, almost_axis, {}});
        index.upsert({agent_memory::ChunkId{"b"}, axis, {}});
        const auto narrowed = index.search({query, 2, {}});
        const auto wide = rank_explicit_cosine(query, {{2, almost_axis}, {4, axis}}, 2);
        if(narrowed.size() != 2 || narrowed[0].chunk_id.value() != "a"
           || narrowed[1].chunk_id.value() != "b"
           || narrowed[0].score != 1.0F || narrowed[1].score != 1.0F
           || wide.size() != 2 || wide[0].id != 4 || wide[1].id != 2
           || !(wide[0].score > wide[1].score)) {
            throw std::runtime_error("shared primitives changed the float or binary64 ranking policy");
        }
        std::cout << "accept\tdistinct_ranking_policies\n";
    }

} // namespace

int main() {
    try {
        std::cout.imbue(std::locale::classic());
        const float huge = std::numeric_limits<float>::max();
        const float tiny = std::numeric_limits<float>::denorm_min();
        emit("magnitude", {{1, 0}}, {{6, {{2, 0}}}, {2, {{0, 1}}}, {3, {{-4, 0}}},
            {1, {{8, 6}}}, {5, {{-0.0F, 0}}}, {4, {{1, 0}}}});
        emit("near_tie", {{1, 0}}, {{10, {{1, 0}}}, {2, {{1, 0x1p-12F}}}, {4, {{1, 0}}}});
        emit("binary64_near_tie", {{1, 0}}, {{2, {{1, 0x1p-26F}}}, {4, {{1, 0}}}});
        emit("separated", {{1, 0}}, {{2, {{1, 0x1p-8F}}}, {4, {{1, 0}}}});
        emit("cancellation", {{huge, 1, huge}},
            {{4, {{huge, 1, -huge}}}, {2, {{huge, 0, -huge}}}, {1, {{huge, -1, -huge}}}});
        emit("subnormal", {{tiny}}, {{3, {{-tiny}}}, {2, {{tiny}}}, {1, {{-0.0F}}}});
        emit("zero_query", {{-0.0F, 0}}, {{3, {{huge, tiny}}}, {2, {{-tiny, tiny}}}, {1, {{-0.0F, 0}}}});
        emit("mixed_extreme", {{huge, tiny, -tiny}},
            {{3, {{0, tiny, -tiny}}}, {2, {{0, tiny, tiny}}}, {1, {{huge, tiny, -tiny}}}});
        emit("wide_ids", {{1}}, {{std::numeric_limits<std::uint64_t>::max(), {{1}}},
            {10, {{1}}}, {2, {{1}}}, {0, {{1}}}});

        Embedding wide{std::vector<float>(kCosineMaxDimensions)};
        std::vector<Row> rows{{2, wide}, {1, wide}};
        for(std::size_t i = 0; i < wide.values.size(); ++i) {
            wide.values[i] = static_cast<float>(static_cast<int>(i % 41) - 20) / 32.0F;
            rows[0].embedding.values[i] = static_cast<float>(static_cast<int>(i % 61) - 30) / 16.0F;
            rows[1].embedding.values[i] = i % 2 == 0 ? wide.values[i] * 4.0F : wide.values[i];
        }
        emit("dim4096", wide, rows);
        check_ranking_policies();
        check_refusals();
    } catch(const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
