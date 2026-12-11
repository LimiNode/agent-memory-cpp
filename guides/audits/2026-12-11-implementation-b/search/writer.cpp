#include <agent_memory/infrastructure/mdbx/MdbxPersistentLexicalIndex.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    using namespace agent_memory;
    if(argc != 2) return 2;
    const ScopeId scope{"scope:writer"};
    MdbxPersistentLexicalIndexOptions opt;
    opt.path = argv[1];
    std::array<std::uint8_t, 16> id{};
    id[0] = 1;
    opt.descriptor = {{scope, ProjectionKind::Original, LexicalStatisticsEpoch{id}},
                      "original", 1, "standard-v1", "lowercase-v1", {1}};
    MdbxPersistentLexicalIndex index{opt};
    const auto unit = [&](unsigned i, std::vector<std::string> terms) {
        return FlatLexicalUnitInput{scope, KnowledgeUnitId{i}, ProjectionKind::Original,
                    ResourceId{"res" + std::to_string(i)}, 1, 1,
                    {1, 1, 1, "m0.original.primary_text.v1"}, std::move(terms)};
    };
    std::vector<std::string> alphabet;
    for(int i = 0; i < 4096; ++i) alphabet.push_back(std::to_string(10000 + i));
    index.upsert(unit(1, alphabet));
    if(!index.erase(KnowledgeUnitId{1})) return 2;
    const std::array<FlatLexicalUnitInput, 2> rows{
        unit(2, std::vector<std::string>(2048, alphabet.front())),
        unit(3, std::vector<std::string>(2048, alphabet.back()))};
    for(const auto& row : rows) index.upsert(row);
    const auto seq = index.publication_sequence().value();
    std::array<std::vector<double>, 2> ms;
    for(int i = 0; i < 12; ++i) {
        for(int j = 0; j < 2; ++j) {
            const auto which = (i + j) % 2;
            const auto t = std::chrono::steady_clock::now();
            index.upsert(rows[which]);
            const auto end = std::chrono::steady_clock::now();
            if(i != 0) ms[which].push_back(std::chrono::duration<double, std::milli>(end - t).count());
        }
    }
    if(index.publication_sequence().value() != seq) return 3;
    for(auto& sample : ms) {
        std::sort(sample.begin(), sample.end());
        for(auto x : sample) std::cout << x << ' ';
        std::cout << "median_ms=" << sample.at(5) << '\n';
    }
}
