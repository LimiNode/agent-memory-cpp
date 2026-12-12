#include <agent_memory/index/ExactCosineScoringInternal.hpp>
#include <agent_memory/index/VectorSimilarityComputer.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace agent_memory;
using namespace agent_memory::index_detail;
void check(bool good, const char* message) {
    if(!good) throw std::runtime_error(message);
}
void test() {
    for(const std::size_t dim : {3, 8, 9}) {
        Embedding query, left, right;
        query.values.assign(dim, 1);
        left.values.resize(dim);
        right.values.resize(dim);
        right.values.front() = 0.5F;
        const auto magnitude = std::ldexp(1.0F, 25);
        left.values[0] = magnitude;
        left.values[1] = 1.0F;
        left.values[2] = -magnitude;
        for(const auto backend : {VectorSimilarityBackend::Scalar, VectorSimilarityBackend::Sse2,
                                  VectorSimilarityBackend::Avx2}) {
            if(!vector_similarity_backend_supported(backend)) continue;
            const VectorSimilarityComputer legacy(backend);
            const auto prior = legacy.dot_product(query, left);
            check(legacy.backend() == backend && legacy.dot_product(query, right) == 0.5F,
                  "legacy backend not selected or right score changed");
            std::cout << "dim=" << dim << " backend=" << vector_similarity_backend_name(backend)
                      << " legacy=" << prior << '\n';
        }
        for(const auto exponent : {25, 100}) {
            const float m = std::ldexp(1.0F, exponent);
            // Explicit sequential binary64 control, with the audited term order.
            volatile double sequential = static_cast<double>(m);
            sequential = sequential + 1.0;
            sequential = sequential - static_cast<double>(m);
            check(sequential == (exponent == 25 ? 1.0 : 0.0),
                  "uncompensated binary64 control changed");
            std::array<float, 3> permuted{-m, 1.0F, m};
            do {
                std::copy(permuted.begin(), permuted.end(), left.values.begin());
                const auto ranked = rank_stable_dot(query, {{9, left}, {1, right}, {2, left}}, 3);
                check(ranked.size() == 3 && ranked[0].id == 2 && ranked[1].id == 9 &&
                      ranked[2].id == 1 && ranked[0].score == 1.0 && ranked[2].score == 0.5,
                      "compensated raw dot lost a term or numeric tie order");
            } while(std::next_permutation(permuted.begin(), permuted.end()));
        }
        query.values.assign(dim, 0);
        const float extreme = (std::numeric_limits<float>::max)();
        query.values[0] = left.values[0] = extreme;
        const auto high = rank_stable_dot(query, {{8, left}}, 1);
        check(high[0].score == static_cast<double>(extreme) * extreme,
              "binary64 dot overflowed on an extreme finite FP32 pair");
    }
}
} // namespace

int main() try {
    test();
    return 0;
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
