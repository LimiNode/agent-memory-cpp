#include <agent_memory/index/ExactVectorIndex.hpp>
#include <agent_memory/lexical/Lexical.hpp>

#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <utility>
#include <vector>

int main() {
    using namespace agent_memory;
    std::cout << std::setprecision(12);
    unsigned failures = 0;
    for(const auto n : {100'000U, 8'388'607U, 8'388'608U, 10'000'000U}) {
        const float got = bm25_term_score(1, n, 1, n, n, Bm25Options{});
        const auto expected = std::log1p(0.5L / (n + 0.5L));
        std::cout << "bm25 N=df=" << n << " score=" << got << " expected=" << expected << '\n';
        if(!(got > 0.0F)) ++failures;
    }
    for(const auto use_simd : {false, true}) {
        for(const auto dim : {3U, 8U, 9U}) {
            for(const auto permuted : {false, true}) {
                ExactVectorIndex idx({dim, SimilarityMetric::DotProduct, use_simd});
                std::vector<float> a{0x1p25F, 1.0F, -0x1p25F}, b{0.5F, 0.0F, 0.0F};
                if(permuted) std::swap(a[1], a[2]);
                a.resize(dim);
                b.resize(dim);
                idx.upsert({ChunkId{"x"}, Embedding{a}, {}});
                idx.upsert({ChunkId{"y"}, Embedding{b}, {}});
                const auto hits = idx.search({Embedding{std::vector<float>(dim, 1.0F)}, 2, {}});
                if(hits.size() != 2) return 2;
                std::cout << "simd_request=" << use_simd << " dim=" << dim
                          << " permuted=" << permuted
                          << " top=" << hits[0].chunk_id.value() << ' ' << hits[0].score
                          << " next=" << hits[1].chunk_id.value() << ' ' << hits[1].score << '\n';
                if(hits[0].chunk_id.value() != "x" || hits[0].score != 1.0F ||
                   hits[1].chunk_id.value() != "y" || hits[1].score != 0.5F) ++failures;
            }
        }
    }
    std::cout << "deviations=" << failures << '\n';
    return failures ? 1 : 0;
}
