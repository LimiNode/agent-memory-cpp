# Bind the research-only extracts to reviewed production sources. A change to
# any pinned source requires re-review, not a best-effort text substitution.
function(read_pinned name expected out)
    set(path "${backends}/${name}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
    file(READ "${path}" input)
    string(REPLACE "\r\n" "\n" input "${input}")
    string(SHA256 actual "${input}")
    if(NOT actual STREQUAL expected)
        message(FATAL_ERROR "${name} drifted: ${actual}; review the source view")
    endif()
    set(${out} "${input}" PARENT_SCOPE)
endfunction()

function(slice source first after out)
    string(FIND "${source}" "${first}" start)
    string(FIND "${source}" "${after}" end)
    if(start LESS 0 OR end LESS_EQUAL start)
        message(FATAL_ERROR "Missing or out-of-order source view anchors")
    endif()
    math(EXPR length "${end} - ${start}")
    string(SUBSTRING "${source}" "${start}" "${length}" view)
    set(${out} "${view}" PARENT_SCOPE)
endfunction()

read_pinned(MdbxPersistentLexicalCandidateAdapter.cpp
    535b705b29c41ef6e2f3754d87c9349382264b93fb8ea153e275c6b92b83b1aa scorer)
slice("${scorer}" "struct AccumulatedCandidate final"
    "bool matches_current_projection_observation(" helpers)
slice("${scorer}" "    PersistentLexicalCandidateResponse response;"
    "RevisionBoundRetrievalResponse admit_persistent_lexical_candidates(" ranking)
string(REPLACE "m_index->read_snapshot()" "read_snapshot()" ranking "${ranking}")
string(REPLACE [=[snapshot.index.postings_prefix(
            *token_id, posting_limit)]=]
    [=[timed<Profile>(Stage::PostingPrefix, [&] {
            return snapshot.index.postings_prefix(*token_id, posting_limit);
        })]=] ranking "${ranking}")
string(REPLACE [=[bm25_term_score(
                        posting.term_frequency, posting_count, stats->token_count,
                        collection.unit_count, collection.total_token_count, m_options.bm25)]=]
    [=[timed<Profile>(Stage::Bm25, [&] {
                        return bm25_term_score(
                            posting.term_frequency, posting_count, stats->token_count,
                            collection.unit_count, collection.total_token_count, m_options.bm25);
                    })]=] ranking "${ranking}")
string(REPLACE "    std::stable_sort("
    "    auto selection_timer = ScopedStage<Profile>{Stage::Selection};\n    std::stable_sort("
    ranking "${ranking}")
set(generated "#include <algorithm>\n#include <cmath>\n#include <map>\n\n")
string(APPEND generated "namespace agent_memory::persistent_bm25_research {\nnamespace {\n"
    "${helpers}\n"
    "template<bool Profile = false, typename ReadSnapshot>\n"
    "PersistentLexicalCandidateResponse rank(ITokenizer* m_tokenizer,\n"
    "    const PersistentLexicalCandidateOptions& m_options, const RetrievalQuery& query,\n"
    "    bool apply_query_limit, ReadSnapshot read_snapshot) {\n"
    "${ranking}\n} // namespace\n} // namespace agent_memory::persistent_bm25_research\n")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/shared_rank.hpp"
    CONTENT "${generated}" @ONLY)

read_pinned(MdbxPersistentLexicalIndex.hpp
    042a0215f20defcf76ccd4fbc46df439ff275186d2fe328f1b2dae136097d960 flat_header)
slice("${flat_header}" "class MdbxPersistentLexicalIndex final"
    "} // namespace agent_memory" flat_class)
string(REPLACE "MdbxPersistentLexicalIndex(" "ProfiledFlatIndex(" flat_class "${flat_class}")
string(REPLACE "MdbxPersistentLexicalIndex final" "ProfiledFlatIndex final" flat_class "${flat_class}")
string(REPLACE "MdbxPersistentLexicalIndex&" "ProfiledFlatIndex&" flat_class "${flat_class}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/profiled_flat.hpp" CONTENT
    "#include \"MdbxPersistentLexicalIndex.hpp\"\n#include <string_view>\nnamespace agent_memory {\n${flat_class}\nstd::string duplicate_flat_row_for_research(std::string_view, bool);\n}\n" @ONLY)

read_pinned(MdbxPersistentLexicalIndex.cpp
    551c95c976fd1a6d6c1cb7046987f08460df37f960b0a58e391134a43246caf2 flat_source)
string(REPLACE [=[#include "MdbxPersistentLexicalIndex.hpp"]=]
    [=[#include "profiled_flat.hpp"
#include "profile.hpp"]=] flat_source "${flat_source}")
string(REPLACE "MdbxPersistentLexicalIndex::" "ProfiledFlatIndex::" flat_source "${flat_source}")
string(REPLACE "MdbxPersistentLexicalIndex(" "ProfiledFlatIndex(" flat_source "${flat_source}")
string(REPLACE "namespace agent_memory {\nnamespace {"
    "namespace agent_memory {\nusing namespace persistent_bm25_research;\nnamespace {"
    flat_source "${flat_source}")
string(REPLACE [=[StoredState read_state(Transaction& txn) const {
        const auto stored = table.find(key, txn);]=]
    [=[StoredState read_state(Transaction& txn) const {
        const auto stored = timed<true>(Stage::FetchCopy, [&] { return table.find(key, txn); });
        if(active_profile) active_profile->value_bytes = stored ? stored->size() : 0U;]=]
    flat_source "${flat_source}")
string(REPLACE "auto state = deserialize_state(*stored, decode_limits());"
    "auto state = timed<true>(Stage::Decode, [&] { return deserialize_state(*stored, decode_limits()); });"
    flat_source "${flat_source}")
string(REPLACE "    std::map<std::string, TokenId> texts;"
    "    auto dictionary_timer = ScopedStage<true>{Stage::ValidateDecodedState};\n    std::map<std::string, TokenId> texts;"
    flat_source "${flat_source}")
string(REPLACE "    auto index = rebuild_index(state);"
    "    auto index = timed<true>(Stage::Reconstruct, [&] { return rebuild_index(state); });"
    flat_source "${flat_source}")
string(REPLACE "} // namespace agent_memory" [=[
// Produce controlled counterexamples through the real flat-v2 codec.
std::string duplicate_flat_row_for_research(std::string_view payload, bool conflicting) {
    auto state = deserialize_state(payload, PayloadDecodeLimits{});
    auto duplicate = state.units.back();
    if(conflicting) duplicate.normalized_tokens.push_back(duplicate.normalized_tokens.front());
    state.units.push_back(std::move(duplicate));
    return serialize_state(state);
}

} // namespace agent_memory]=] flat_source "${flat_source}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/profiled_flat.cpp"
    CONTENT "${flat_source}" @ONLY)
