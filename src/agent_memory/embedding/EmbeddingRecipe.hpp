#pragma once
#ifndef AGENT_MEMORY_HEADER_EMBEDDING_EMBEDDING_RECIPE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_EMBEDDING_EMBEDDING_RECIPE_HPP_INCLUDED

/// \file EmbeddingRecipe.hpp
/// \brief Portable identities for dense coordinates and paired input recipes.

#include "embedding_types.hpp"

#include <array>
#include <cstdint>
#include <string>

namespace agent_memory {

    /// Coordinates and comparison contract. Not an encoding of stored vectors.
    struct EmbeddingSpaceId final {
        std::array<std::uint8_t, 32> bytes{};
    };

    /// One approved pairing of query and document input procedures.
    struct EmbeddingRecipeId final {
        std::array<std::uint8_t, 32> bytes{};
        /// Stable ASCII form for existing string-valued metadata.
        [[nodiscard]] std::string value() const;
    };

    [[nodiscard]] bool operator==(const EmbeddingSpaceId&, const EmbeddingSpaceId&) noexcept;
    [[nodiscard]] bool operator==(const EmbeddingRecipeId&, const EmbeddingRecipeId&) noexcept;

    struct EmbeddingInput final {
        /// Exact instruction or versioned template identifier. Empty means none.
        std::string instruction;
        /// Required, including explicit identity preprocessing.
        std::string preprocessing;
    };

    /// Describes provider behavior; does not inject prompts or transform text.
    /// Keep a copy with the index manifest. A digest alone cannot recover it.
    struct EmbeddingRecipe final {
        EmbeddingModelInfo model;
        std::string model_revision;
        /// Versioned coordinate transform. Specify identity when absent.
        std::string transform;
        /// Other coordinate-affecting settings including custom pooling.
        std::string configuration;
        EmbeddingInput query;
        EmbeddingInput document;

        /// Throws std::invalid_argument for incomplete descriptors.
        [[nodiscard]] EmbeddingSpaceId space_id() const;
        [[nodiscard]] EmbeddingRecipeId id() const;
        /// Only compares the metadata available on an IEmbedder. The host
        /// still owns the binding of revision, transforms and input procedures.
        [[nodiscard]] bool matches(const EmbeddingModelInfo&) const noexcept;
    };

} // namespace agent_memory

#endif
