#pragma once
#ifndef AGENT_MEMORY_HEADER_RETRIEVAL_REVISION_RETRIEVER_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_RETRIEVAL_REVISION_RETRIEVER_HPP_INCLUDED

/// \file RevisionRetriever.hpp
/// \brief Text input adapter for the existing R1 search and delivery path.

#include "TextQueryPipeline.hpp"
#include <agent_memory/storage/RevisionStore.hpp>

#include <functional>

namespace agent_memory::revision {

/// The store outlives this adapter. Each call obtains a fresh Read after
/// planning. With explicit planner_inputs, it also obtains a fresh Read
/// before each analyzer/model call. All checks share one visit allowance.
/// The host still owns authorization of raw input, providers and any
/// undeclared dependencies; no in-flight callback can be recalled.
/// All here means automatic (lexical, or hybrid with a dense provider).
class RevisionRetriever final {
public:
    RevisionRetriever(const RevisionStore& store, std::function<Read()> read,
                      TextQueryPipeline pipeline = {}, Query options = {});

    [[nodiscard]] Page search(const std::string& text, const QueryRun& run = {},
                              const Cursor& cursor = {}, QueryTrace* trace = nullptr) const;

    /// Supply fresh authority to store.deliver or store.context at use time.
    [[nodiscard]] Prepared prepare(const std::string& text, const QueryRun& run = {},
                                   const Cursor& cursor = {}, QueryTrace* trace = nullptr) const;

private:
    template<class Output>
    Output execute(const std::string&, const QueryRun&, const Cursor&, QueryTrace*) const;

    const RevisionStore* m_store;
    std::function<Read()> m_read;
    TextQueryPipeline m_pipeline;
    Query m_options;
};

} // namespace agent_memory::revision

#endif
