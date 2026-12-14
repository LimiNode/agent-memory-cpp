#include <agent_memory/infrastructure/mdbx/MdbxPersistentLexicalReadInternal.hpp>
#include <agent_memory/lexical/StandardTokenizer.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {
using namespace agent_memory;
using namespace agent_memory::mdbx_detail;
using Clock = std::chrono::steady_clock;

void check(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

std::string line(std::istream& source) {
    std::string text;
    check(static_cast<bool>(std::getline(source, text)) && text.size() < 1024 * 1024, "invalid line");
    return text;
}

struct Corpus {
    StandardTokenizer tokenizer;
    SelectedPersistentLexicalView view;
    TitleFieldSplit fields;
    std::set<KnowledgeUnitId> eligible;

    void add(const SearchProjection& p, std::ostream& out) {
        check(is_valid_search_projection(p) && p.kind == ProjectionKind::Original &&
            p.heading.empty() && p.tags.empty() && p.code.empty() && p.symbols.empty(),
            "expected the exact title/body role set");
        check(eligible.insert(p.unit_id).second, "duplicate projection");
        const ResourceId resource{"screen"};
        TitleFieldSplit::Unit row{resource, 1, p.version, 0, {}};
        std::map<TokenId, std::uint32_t> tf;
        std::uint32_t length = 0;
        for(const auto* role : {&p.title, &p.body}) {
            const auto part = tokenizer.tokenize(*role);
            for(const auto& token : part.tokens) {
                const auto id = view.token_ids.emplace(token.text,
                    TokenId{static_cast<std::uint32_t>(view.token_ids.size() + 1)}).first->second;
                ++length;
                ++tf[id];
                if(role == &p.title) {
                    ++row.length;
                    ++row.frequencies[id];
                }
                out << id.value() << ' ';
            }
            out << '\n';
        }
        // Punctuation-only bodies are present in ArguAna. Preserve
        // their corpus membership and zero contribution to every term.
        for(const auto& pair : tf) {
            auto& term = view.terms[pair.first];
            if(!term.statistics) term.statistics = FlatLexicalTokenStats{pair.first, 0, 0};
            ++term.statistics->document_frequency;
            term.statistics->collection_frequency += pair.second;
            term.postings.push_back({pair.first, p.unit_id, resource, 1, p.version, pair.second});
        }
        ++view.collection.unit_count;
        view.collection.total_token_count += length;
        view.units.emplace(p.unit_id, SelectedPersistentLexicalView::Unit{resource, 1, 1, p.version, length});
        fields.total_title_tokens += row.length;
        fields.units.emplace(p.unit_id, std::move(row));
    }
};

void run(const char* input, const char* output, const char* tokens, float k1, double l_delta) {
    std::ifstream in(input);
    std::ofstream out(output), words(tokens);
    check(in && out && words, "cannot open benchmark input or output");
    out << std::setprecision(9);
    const auto n = std::stoul(line(in));
    const auto q = std::stoul(line(in));
    check(n && n <= 20000 && q && q <= 4096, "collection size outside protocol");
    Corpus corpus;
    corpus.view.frontier.index_descriptor.ref.scope_id = ScopeId{"research"};
    corpus.view.frontier.index_descriptor.ref.statistics_epoch =
        LexicalStatisticsEpoch{std::array<std::uint8_t, 16>{1}};
    corpus.view.frontier.publication_sequence = LexicalPublicationSequence{1};
    corpus.fields.descriptor = corpus.view.frontier.index_descriptor.ref;
    corpus.fields.sequence = corpus.view.frontier.publication_sequence;
    for(std::uint32_t i = 1; i <= n; ++i) {
        SearchProjection p;
        p.scope_id = ScopeId{"research"};
        p.unit_id = KnowledgeUnitId{i};
        p.version = ProjectionVersionRef{1, 1, 1, "screen.title-body.v1"};
        p.title = line(in);
        p.body = line(in);
        if(p.title.empty() && p.body.empty()) {
            // Known empty Cranfield records have no valid SearchProjection.
            // Retain their ordinal and N, but create no posting or fake token.
            ++corpus.view.collection.unit_count;
            corpus.eligible.insert(p.unit_id);
            corpus.fields.units.emplace(p.unit_id,
                TitleFieldSplit::Unit{ResourceId{"screen"}, 1, p.version, 0, {}});
            words << '\n' << '\n';
        } else {
            corpus.add(p, words);
        }
    }

    const Bm25Options options{k1, 0.75F};
    const std::array<SelectedBm25Policy, 4> formulas{{
        {}, {SelectedBm25::Plus, 1}, {SelectedBm25::L, l_delta},
        {SelectedBm25::TitleBody, 0, &corpus.fields}
    }};
    const SelectedDaatScoringLimits limits{4096, n, 4096ULL * n, n, n};
    for(std::size_t i = 0; i < q; ++i) {
        const auto text = line(in);
        const auto terms = corpus.tokenizer.tokenize(text).tokens;
        check(!terms.empty() && terms.size() <= limits.max_query_terms, "unsupported query length");
        const auto skip = std::stoul(line(in));
        check(skip <= n, "invalid suppression list");
        std::vector<KnowledgeUnitId> hidden;
        for(std::size_t j = 0; j < skip; ++j) {
            const KnowledgeUnitId id{std::stoull(line(in))};
            check(corpus.eligible.erase(id) == 1, "invalid or repeated ID");
            hidden.push_back(id);
        }
        for(const auto& token : terms) {
            const auto found = corpus.view.find_token_id(token.text);
            words << (found ? found->value() : 0) << ' ';
        }
        words << '\n';
        std::string first;
        for(std::size_t k = 0; k < formulas.size(); ++k) {
            const auto idx = (k + i) % formulas.size();
            const auto policy = formulas[idx];
            std::array<PersistentLexicalCandidateResponse, 2> rows;
            std::array<double, 2> micros{};
            for(std::size_t j = 0; j < 2; ++j) {
                // Rotate policies every query; swap the walker order each
                // full rotation so that order is not fixed by policy parity.
                const auto daat = (idx + i / formulas.size() + j) % 2;
                if(j == 0) first += daat ? 'D' : 'T';
                const auto start = Clock::now();
                rows[daat] = daat
                    ? score_authorized_selected_daat(corpus.view, terms, options,
                          corpus.eligible, limits, policy).response
                    : score_authorized_selected_taat(corpus.view, terms, options,
                          corpus.eligible, limits, policy);
                micros[daat] = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
                check(rows[daat].completeness == PersistentLexicalCandidateCompleteness::Complete,
                      "incomplete traversal");
            }
            const auto& hits = rows[0].candidates;
            check(rows[0].examined_postings == rows[1].examined_postings &&
                  hits.size() == rows[1].candidates.size(), "work or count mismatch");
            out << i << ' ' << idx << ' ' << micros[0] << ' ' << micros[1] << ' '
                << hits.size() << ' ' << rows[0].examined_postings;
            for(std::size_t j = 0; j < hits.size(); ++j) {
                const auto& a = hits[j].identity;
                const auto& b = rows[1].candidates[j].identity;
                check(a.knowledge_unit_id == b.knowledge_unit_id && a.score == b.score &&
                      a.score > 0 && std::isfinite(a.score), "traversal mismatch");
                if(j < 100) out << ' ' << a.knowledge_unit_id.value() << ':' << a.score;
            }
            out << '\n';
        }
        corpus.eligible.insert(hidden.begin(), hidden.end());
        std::cerr << "order " << i << ' ' << first << '\n';
        if(i % 50 == 0) std::cerr << "completed " << i + 1 << '/' << q << '\n';
    }
    check(in.peek() == EOF && out.flush() && words.flush(), "stream extent or output error");
}
} // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 6, "expected: input output tokens k1 l_delta");
        run(argv[1], argv[2], argv[3], std::stof(argv[4]), std::stod(argv[5]));
        return 0;
    } catch(const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
