#include "EmbeddingRecipe.hpp"

#include <agent_memory/domain/Sha256.hpp>

#include <stdexcept>
#include <string_view>

namespace agent_memory {
namespace {

    void append_length(Sha256Accumulator& result, std::uint64_t size) {
        char bytes[8];
        for(unsigned i = 0; i != 8; ++i) {
            bytes[i] = static_cast<char>((size >> (56U - 8U * i)) & 255U);
        }
        result.update({bytes, sizeof(bytes)});
    }

    void field(Sha256Accumulator& result, std::string_view text) {
        append_length(result, text.size());
        result.update(text);
    }

} // namespace

    bool operator==(const EmbeddingSpaceId& a, const EmbeddingSpaceId& b) noexcept {
        return a.bytes == b.bytes;
    }

    bool operator==(const EmbeddingRecipeId& a, const EmbeddingRecipeId& b) noexcept {
        return a.bytes == b.bytes;
    }

    std::string EmbeddingRecipeId::value() const {
        constexpr char hex[] = "0123456789abcdef";
        std::string result = "am:embedding/v1/";
        for(auto byte : bytes) {
            result += hex[byte >> 4U];
            result += hex[byte & 15U];
        }
        return result;
    }

    EmbeddingSpaceId EmbeddingRecipe::space_id() const {
        if(model.model_id.empty() || !model.dimension || model_revision.empty() || transform.empty()
            || model.similarity_metric < SimilarityMetric::Cosine || model.similarity_metric > SimilarityMetric::Euclidean
            || model.pooling_mode < PoolingMode::ModelDefault || model.pooling_mode > PoolingMode::Custom
            || (model.pooling_mode == PoolingMode::Custom && configuration.empty())) {
            throw std::invalid_argument("Incomplete embedding space descriptor");
        }
        Sha256Accumulator result;
        result.update("am:space/v1");
        field(result, model.model_id);
        field(result, model_revision);
        append_length(result, model.dimension);
        field(result, to_string(model.similarity_metric));
        field(result, to_string(model.pooling_mode));
        field(result, model.normalized ? "normalized" : "raw");
        field(result, transform);
        field(result, configuration);
        return {result.finish()};
    }

    EmbeddingRecipeId EmbeddingRecipe::id() const {
        const auto space = space_id();
        if(query.preprocessing.empty() || document.preprocessing.empty()) {
            throw std::invalid_argument("Missing embedding input procedure");
        }
        Sha256Accumulator result;
        result.update("am:embedding/v1");
        result.update({reinterpret_cast<const char*>(space.bytes.data()), space.bytes.size()});
        append_length(result, model.max_tokens);
        field(result, query.instruction);
        field(result, query.preprocessing);
        field(result, document.instruction);
        field(result, document.preprocessing);
        return {result.finish()};
    }

    bool EmbeddingRecipe::matches(const EmbeddingModelInfo& other) const noexcept {
        return model.model_id == other.model_id && model.dimension == other.dimension
            && model.max_tokens == other.max_tokens && model.pooling_mode == other.pooling_mode
            && model.similarity_metric == other.similarity_metric && model.normalized == other.normalized;
    }

} // namespace agent_memory
