#include <agent_memory/infrastructure/mdbx/MdbxPersistentLexicalCandidateAdapter.hpp>
#include <agent_memory/lexical/StandardTokenizer.hpp>

#include <array>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    using namespace agent_memory;
    if(argc != 2) return 2;
    const ScopeId scope{"scope:retired"};
    MdbxPersistentLexicalIndexOptions opt;
    opt.path = argv[1];
    std::array<std::uint8_t, 16> id{};
    id[0] = 1;
    opt.descriptor = {{scope, ProjectionKind::Original, LexicalStatisticsEpoch{id}},
                      "original", 1, "standard-v1", "lowercase-v1", {1}};
    {
        MdbxPersistentLexicalIndex index{opt};
        for(unsigned i : {1U, 2U}) {
            index.upsert({scope, KnowledgeUnitId{i}, ProjectionKind::Original,
                          ResourceId{"res" + std::to_string(i)}, 1, 1,
                          {1, 1, 1, "m0.original.primary_text.v1"}, {i == 1 ? "beta" : "alpha"}});
        }
        if(!index.erase(KnowledgeUnitId{1})) return 2;
    }
    MdbxPersistentLexicalIndex reopened{opt};
    StandardTokenizer tokenizer;
    unsigned errors = 0;
    for(const auto scoring : {PersistentLexicalScoring::TermFrequency, PersistentLexicalScoring::Bm25}) {
        PersistentLexicalCandidateOptions options;
        options.scoring = scoring;
        MdbxPersistentLexicalCandidateAdapter reader{reopened, tokenizer, options};
        for(const std::string text : {"beta", "alpha beta", "alpha"}) {
            RetrievalQuery query;
            query.text = text;
            query.limit = 10;
            const auto result = reader.generate_window(query);
            std::cout << "mode=" << static_cast<int>(scoring) << " query=" << text
                      << " status=" << static_cast<int>(result.completeness)
                      << " hits=" << result.candidates.size() << " " << result.diagnostic << '\n';
            if(result.completeness != PersistentLexicalCandidateCompleteness::Complete ||
               result.candidates.size() != (text == "beta" ? 0U : 1U)) ++errors;
        }
    }
    return errors ? 1 : 0;
}
