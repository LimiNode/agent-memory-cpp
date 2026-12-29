#include <agent_memory/index/BinarySignatureEncoderRegistry.hpp>
#include <agent_memory/index/FlatBinarySignatureIndex.hpp>
#include <agent_memory/retrieval/IRetriever.hpp>

#include <algorithm>
#include <array>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
namespace am = agent_memory;

void require(bool condition, const char* message) {
    if(!condition) throw std::runtime_error(message);
}

// A small fixture model, not a relevance benchmark. Bind feature vocabulary
// and order separately from how thresholds are laid out in the packed word.
enum class Layout { ByTerm, ByThreshold };

class CountCode final : public am::IBinarySignatureEncoder {
public:
    explicit CountCode(Layout layout)
        : m_layout(layout), m_info{"fixture.term-count", "1", 3, 6, 0,
            layout == Layout::ByTerm ? "count>=1,2:term-first" : "count>=1,2:threshold-first"} {}

    const am::BinarySignatureEncoderInfo& info() const noexcept override { return m_info; }

    am::BinarySignature encode(const am::Embedding& vector) const override {
        require(vector.dimension() == m_info.input_dimension, "wrong feature width");
        am::BinarySignature code(m_info.bit_count);
        for(std::size_t term = 0; term != vector.dimension(); ++term) {
            for(std::size_t threshold = 0; threshold != 2; ++threshold) {
                const auto bit = m_layout == Layout::ByTerm ? 2 * term + threshold : 3 * threshold + term;
                code.set_bit(bit, vector.values[term] >= static_cast<float>(threshold + 1));
            }
        }
        return code;
    }

private:
    Layout m_layout;
    am::BinarySignatureEncoderInfo m_info;
};

struct Model final {
    std::array<std::string_view, 3> terms;

    am::EmbeddingModelInfo info() const {
        am::EmbeddingModelInfo model;
        model.model_id = "fixture.whitespace.v1";
        for(const auto term : terms) model.model_id += ":" + std::to_string(term.size()) + ":" + std::string(term);
        model.dimension = terms.size();
        return model;
    }

    am::Embedding features(std::string_view text) const {
        am::Embedding result{std::vector<float>(terms.size())};
        while(!text.empty()) {
            const auto end = text.find(' ');
            const auto term = text.substr(0, end);
            for(std::size_t i = 0; i != terms.size(); ++i)
                if(term == terms[i] && result.values[i] < 2) ++result.values[i];
            if(end == std::string_view::npos) break;
            text.remove_prefix(end + 1);
        }
        return result;
    }
};

using Corpus = std::array<am::DocumentChunk, 4>;

am::DocumentChunk chunk(std::string id, std::string text, std::string scope) {
    am::Metadata metadata;
    metadata.set("scope", std::move(scope));
    return {am::ChunkId{id}, am::DocumentId{"doc-" + id}, {0, text.size()}, std::move(text), std::move(metadata)};
}

class CountRetriever final : public am::IRetriever {
public:
    CountRetriever(const Corpus& corpus, Model model, std::shared_ptr<const am::IBinarySignatureEncoder> encoder)
        : m_corpus(corpus), m_model(model), m_encoder(std::move(encoder)),
          m_space(am::make_binary_signature_info(m_encoder->info(), m_model.info(), "original")),
          m_index(am::FlatBinarySignatureIndexOptions{m_space}) {
        for(const auto& row : corpus)
            m_index.upsert({row.id, code(row.text), m_space, row.metadata});
    }

    am::RetrievalResult retrieve(const am::RetrievalQuery& query) const override {
        if(!query.limit) return {};
        if(!query.has_text() || query.embedding)
            throw std::invalid_argument("test profile requires text without an unqualified vector");
        const auto hits = m_index.search({code(query.text), m_space, query.limit, query.metadata_filters});
        am::RetrievalResult result;
        for(const auto& hit : hits) {
            const auto row = std::find_if(m_corpus.begin(), m_corpus.end(),
                [&](const auto& source) { return source.id == hit.chunk_id; });
            require(row != m_corpus.end(), "missing source");
            result.chunks.push_back({*row, -static_cast<float>(hit.hamming_distance), hit.metadata});
        }
        return result;
    }

    bool rejects(const CountRetriever& foreign, std::string_view text) const {
        try {
            (void)m_index.search({foreign.code(text), foreign.m_space, 1, {}});
        } catch(const std::invalid_argument&) {
            return true;
        }
        return false;
    }

    am::BinarySignature code(std::string_view text) const {
        return m_encoder->encode(m_model.features(text));
    }

private:
    const Corpus& m_corpus;
    Model m_model;
    std::shared_ptr<const am::IBinarySignatureEncoder> m_encoder;
    am::BinarySignatureInfo m_space;
    am::FlatBinarySignatureIndex m_index;
};

void check(const am::IRetriever& retriever, const am::RetrievalQuery& query) {
    const auto result = retriever.retrieve(query);
    require(result.size() == 2 && result.chunks[0].chunk.id == am::ChunkId{"a"} &&
            result.chunks[1].chunk.id == am::ChunkId{"b"}, "wrong filtered membership or tie order");
    for(const auto& hit : result.chunks)
        require(hit.score == -1.0F && am::matches_metadata_filters(hit.metadata, query.metadata_filters),
                "bad Hamming distance or metadata");
}
} // namespace

int main() try {
    const Corpus corpus{chunk("c", "green", "public"), chunk("b", "red red blue", "public"),
                        chunk("a", "red", "public"), chunk("x", "red red", "other")};
    const Model rgb{{"red", "green", "blue"}}, grb{{"green", "red", "blue"}};
    am::BinarySignatureEncoderRegistry registry;
    const auto term = std::make_shared<CountCode>(Layout::ByTerm);
    const auto level = std::make_shared<CountCode>(Layout::ByThreshold);
    registry.register_encoder(term);
    registry.register_encoder(level);
    CountRetriever by_term(corpus, rgb, registry.require(term->info().config_fingerprint));
    CountRetriever by_level(corpus, rgb, registry.require(level->info().config_fingerprint));
    CountRetriever reencoded(corpus, grb, registry.require(term->info().config_fingerprint));

    const am::RetrievalQuery query{"red red", std::nullopt, 2, {{"scope", "public"}}};
    require(by_term.code(query.text).words().front() == 3 && by_level.code(query.text).words().front() == 9 &&
            reencoded.code(query.text).words().front() == 12, "model or layout was not actually changed");
    check(by_term, query);
    check(by_level, query);
    check(reencoded, query);
    require(by_term.rejects(by_level, query.text) && by_level.rejects(by_term, query.text) &&
            by_term.rejects(reencoded, query.text), "wrong same-width layout or model was accepted");
    auto limited = query;
    limited.limit = 0;
    require(by_term.retrieve(limited).empty(), "zero K produced results");
    limited.limit = 1;
    require(by_term.retrieve(limited).chunks.at(0).chunk.id == am::ChunkId{"a"}, "filter applied after truncation");
    limited.metadata_filters.clear();
    const auto exact = by_level.retrieve(limited);
    require(exact.size() == 1 && exact.chunks.front().chunk.text == "red red" &&
            exact.chunks.front().score == 0, "nearest source not recovered");
    limited.embedding = am::Embedding{{1, 0, 0}};
    try {
        (void)by_level.retrieve(limited);
    } catch(const std::invalid_argument&) {
        return 0;
    }
    throw std::runtime_error("unqualified embedding silently used");
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
