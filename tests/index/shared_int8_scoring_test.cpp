#include <agent_memory/index/SharedInt8ScoringInternal.hpp>

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace agent_memory;
using namespace agent_memory::index_detail;
void check(bool valid, const char* message) {
    if(!valid) throw std::runtime_error(message);
}
void test() {
    const ByteBuffer diagonal{1, 1, 0}, same_direction{127, 127, 0},
        negative{128, 128, 0}, vertical{0, 0, 3}, invalid{0, 0, 0};
    const auto row = [](std::uint64_t id, const ByteBuffer& code) {
        return SharedInt8Row{KnowledgeUnitId{id}, ByteView{code.data(), code.size()}};
    };
    Embedding query;
    query.values = {1, 1, 0};
    std::vector<SharedInt8Row> rows{row(7, diagonal), row(2, diagonal), row(3, vertical), row(8, negative)};
    const auto scores = rank_shared_int8(query, rows, 4, 12);
    check(scores && scores->size() == 4 &&
          (*scores)[0].unit == KnowledgeUnitId{2} && (*scores)[1].unit == KnowledgeUnitId{7} &&
          (*scores)[2].score == 0.0 && !std::signbit((*scores)[2].score) &&
          std::abs((*scores)[3].score + 1.0) < 1e-14 &&
          std::abs((*scores)[0].score - 1.0) < 1e-14,
          "shared INT8 reconstructed cosine or numeric tie order differs");
    const auto top = rank_shared_int8(query, rows, 1, 12);
    check(top && top->size() == 1 && (*top)[0].unit == KnowledgeUnitId{2},
          "winner heap lost the smaller ID at the cutoff");
    const auto scaled = rank_shared_int8(query, {row(4, same_direction)}, 1, 3);
    check(scaled && std::abs(scaled->front().score - 1.0) < 1e-14,
          "positive per-document scale affected reconstructed direction");
    check(!rank_shared_int8(query, rows, 4, 11) &&
          !rank_shared_int8(query, {rows[0], rows[0]}, 1, 6) &&
          !rank_shared_int8(query, {rows[0], row(9, invalid)}, 1, 6) &&
          !rank_shared_int8(query, {{KnowledgeUnitId{9}, {nullptr, 3}}}, 1, 3),
          "malformed or over-budget candidate returned a partial window");
    query.values = {(std::numeric_limits<float>::max)(), 0.0F, 0.0F};
    const auto extreme = rank_shared_int8(query, {row(1, diagonal)}, 1, 3);
    check(extreme && std::abs(extreme->front().score - 1 / std::sqrt(2.0)) < 1e-14,
          "finite extreme query did not retain the independent cosine");
    query.values[0] = (std::numeric_limits<float>::infinity)();
    check(!rank_shared_int8(query, rows, 4, 12), "nonfinite query was accepted");
}
} // namespace

int main() try {
    test();
    return 0;
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
