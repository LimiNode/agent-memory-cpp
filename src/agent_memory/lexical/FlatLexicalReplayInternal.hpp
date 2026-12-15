#pragma once
#ifndef AGENT_MEMORY_HEADER_LEXICAL_FLAT_LEXICAL_REPLAY_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_LEXICAL_FLAT_LEXICAL_REPLAY_INTERNAL_HPP_INCLUDED

namespace agent_memory {

struct FlatLexicalUnitInput;

namespace flat_lexical_detail {

// For admitted rows with the same unit ID: replay carries no expected
// state, so only an identical upsert is allowed to be a no-op.
void require_replay_noop(const FlatLexicalUnitInput& first,
                         const FlatLexicalUnitInput& repeated);

} // namespace flat_lexical_detail
} // namespace agent_memory

#endif
