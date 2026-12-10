#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_PERSISTENT_LEXICAL_READ_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_PERSISTENT_LEXICAL_READ_INTERNAL_HPP_INCLUDED

#include "MdbxPersistentLexicalCandidateAdapter.hpp"

#if AGENT_MEMORY_HAS_MDBX

namespace mdbxc {
class Transaction;
}

namespace agent_memory::mdbx_detail {

struct OwnedPersistentLexicalView final {
    FlatLexicalIndex index;
    LexicalReadFrontier frontier;
};

struct PersistentLexicalReadAccess final {
    // The operation owns an active read transaction on the calling thread.
    // The returned view owns its data and does not pin the transaction.
    [[nodiscard]] static OwnedPersistentLexicalView capture(
        const MdbxPersistentLexicalIndex& source,
        const mdbxc::Transaction& transaction);
};

// Scores a bounded window without touching MDBX. The lexical frontier
// alone does not establish canonical or whole-query completeness.
[[nodiscard]] PersistentLexicalCandidateResponse score_persistent_lexical_window(
    const OwnedPersistentLexicalView& view,
    const RetrievalQuery& query,
    ITokenizer& tokenizer,
    const PersistentLexicalCandidateOptions& options);

} // namespace agent_memory::mdbx_detail

#endif

#endif
