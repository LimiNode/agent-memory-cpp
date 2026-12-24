#pragma once
#ifndef AGENT_MEMORY_HEADER_RETRIEVAL_TEXT_QUERY_PIPELINE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_RETRIEVAL_TEXT_QUERY_PIPELINE_HPP_INCLUDED

/// \file TextQueryPipeline.hpp
/// \brief One bounded, synchronous preparation pass for text retrieval.

#include "Retrieval.hpp"

#include <agent_memory/embedding/IEmbedder.hpp>
#include <agent_memory/lexical/IQueryAnalyzer.hpp>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>

namespace agent_memory {

    enum class PlanningStatus {
        Ok, Invalid, Unsupported, Exhausted, Cancelled, Deadline,
        AnalysisFailed, ModelFailed, Incompatible, Refused
    };

    /// Trusted host reuse, never a document vector or an authorization cache.
    struct QueryVector final {
        std::string input;
        std::string recipe;
        EmbeddingPurpose purpose = EmbeddingPurpose::Query;
        Embedding embedding;
    };

    struct QueryRun final {
        /// Sum of raw input, analyzer output strings and model input bytes.
        std::size_t max_bytes = 65536;
        /// Analyzer and embedder calls share one allowance.
        std::size_t max_calls = 2;
        std::size_t max_terms = 64;
        std::shared_ptr<const QueryVector> reuse;
        std::shared_ptr<const std::atomic<bool>> cancel;
        std::optional<std::chrono::steady_clock::time_point> deadline;
        /// Optional host gate immediately before each analyze/embed call.
        /// False stops planning without a fallback. No query text is passed.
        std::function<bool()> permit_provider;

        /// Cooperative checks at stage boundaries; does not interrupt a provider.
        [[nodiscard]] PlanningStatus check() const noexcept;
    };

    struct QueryTrace final {
        PlanningStatus status = PlanningStatus::Invalid;
        std::size_t calls = 0;
        std::size_t bytes = 0;
        std::size_t terms = 0;
        bool reused = false;
        bool lexical_fallback = false;
    };

    /// A single-pass lexical plan and, optionally, one compatible dense query.
    /// The consumer must enforce the metadata and term constraints or refuse.
    struct TextPlan final {
        QueryTrace trace;
        RetrievalQuery query;
        std::string model_input;
        std::vector<std::string> include_terms;
        std::vector<std::string> exclude_terms;
    };

    /// No implicit model, I/O, history access or shared result cache. Providers
    /// execute on the caller's thread and must support the requested concurrency.
    struct TextQueryPipeline final {
        std::shared_ptr<const IQueryAnalyzer> analyzer;
        std::string analysis_id;
        std::shared_ptr<IEmbedder> embedder;
        /// Complete portable query/document recipe identity. The host checks
        /// the binding to the provider, including metadata not exposed by info().
        std::string recipe;
        EmbeddingModelInfo expected;
        /// Only a missing provider or runtime failure permits this opt-in.
        bool allow_lexical_fallback = false;

        /// Prepare outside storage operations. Input is supplied by the
        /// caller, never silently read from earlier search results.
        [[nodiscard]] TextPlan plan(const std::string& text, bool dense,
                                    const QueryRun& run = {},
                                    bool allow_metadata = false) const;
    };

} // namespace agent_memory

#endif
