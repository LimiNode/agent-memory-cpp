#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_PERSISTENT_LEXICAL_READ_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_PERSISTENT_LEXICAL_READ_INTERNAL_HPP_INCLUDED

#include "MdbxPersistentLexicalCandidateAdapter.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include "MdbxKb0RetrievalFacade.hpp"

#include <array>
#include <map>
#include <limits>
#include <optional>
#include <set>
#include <string_view>

namespace mdbxc {
class Transaction;
}

namespace agent_memory {

class MdbxKnowledgeUnitStore;
class MdbxProjectionStore;
class MdbxResourceManifestStorage;

namespace mdbx_detail {

struct OwnedPersistentLexicalView final {
    FlatLexicalIndex index;
    LexicalReadFrontier frontier;
};

struct SelectiveLexicalReadWork final {
    std::size_t payload_bytes = 0;
    std::size_t decoded_rows = 0;
    std::uint64_t decoded_tokens = 0;
    std::uint64_t postings_constructed = 0;
};

// Whole flat-v2 value admitted; only requested term postings and matching
// unit evidence survive the materialization. No mapped bytes are retained.
struct SelectedPersistentLexicalView final {
    struct Term final {
        std::optional<FlatLexicalTokenStats> statistics;
        std::vector<FlatLexicalPosting> postings;
    };
    struct Unit final {
        ResourceId resource_id;
        std::uint64_t resource_generation;
        std::uint64_t unit_revision;
        ProjectionVersionRef projection_version;
        std::uint32_t token_count;
    };

    LexicalReadFrontier frontier;
    SelectiveLexicalReadWork work;
    FlatLexicalCollectionStats collection;
    std::map<std::string, TokenId> token_ids;
    std::map<TokenId, Term> terms;
    std::map<KnowledgeUnitId, Unit> units;

    [[nodiscard]] FlatLexicalCollectionStats collection_stats() const noexcept {
        return collection;
    }
    [[nodiscard]] std::uint64_t size() const noexcept { return collection.unit_count; }
    [[nodiscard]] std::optional<TokenId> find_token_id(const std::string& text) const;
    [[nodiscard]] const FlatLexicalTokenStats* find_token_stats(TokenId token_id) const;
    [[nodiscard]] const Unit* find_unit_stats(KnowledgeUnitId unit_id) const;
    [[nodiscard]] std::size_t posting_count(TokenId token_id) const;
    [[nodiscard]] std::vector<FlatLexicalPosting> postings_prefix(
        TokenId token_id, std::size_t limit) const;
};

struct PersistentLexicalReadAccess final {
    [[nodiscard]] static bool matches_namespace(
        const MdbxPersistentLexicalIndex& source,
        const MdbxStorageContext& context,
        std::string_view table_prefix);

    // The operation owns an active read transaction on the calling thread.
    // The returned view owns its data and does not pin the transaction.
    [[nodiscard]] static OwnedPersistentLexicalView capture(
        const MdbxPersistentLexicalIndex& source,
        const mdbxc::Transaction& transaction);

    // Reference generation check against an independently enumerated, complete
    // publication set from this T0. The caller must bound and validate that set
    // against canonical population and exact Original source evidence. Empty
    // means absent/mismatched publication, not successful empty retrieval.
    // Strict publication requires one persisted row per canonical member,
    // even though historical compatible replay tolerates identical repeats.
    // max_payload_bytes is literal and checked before any lexical decode.
    [[nodiscard]] static std::optional<OwnedPersistentLexicalView> capture_matching_publication(
        const MdbxPersistentLexicalIndex& source,
        const mdbxc::Transaction& transaction,
        const std::map<KnowledgeUnitId, FlatLexicalUnitInput>& expected,
        std::size_t max_payload_bytes);

    // Same strict publication rule with B1: one admitted payload decode,
    // then requested-term construction. There is no full replay first.
    [[nodiscard]] static std::optional<SelectedPersistentLexicalView>
    capture_matching_selected_publication(
        const MdbxPersistentLexicalIndex& source,
        const mdbxc::Transaction& transaction,
        const std::map<KnowledgeUnitId, FlatLexicalUnitInput>& expected,
        const std::vector<Token>& query_terms,
        std::size_t max_payload_bytes,
        std::uint64_t max_postings_constructed = std::numeric_limits<std::uint64_t>::max());

    [[nodiscard]] static SelectedPersistentLexicalView capture_selected(
        const MdbxPersistentLexicalIndex& source,
        const mdbxc::Transaction& transaction,
        const std::vector<Token>& query_terms);
};

void require_persistent_read_transaction(
    const MdbxStorageContext& context,
    const mdbxc::Transaction& transaction);

[[nodiscard]] inline bool same_projection_version(
    const ProjectionVersionRef& left,
    const ProjectionVersionRef& right
) noexcept {
    return left.unit_revision_at_build == right.unit_revision_at_build &&
           left.projection_revision == right.projection_revision &&
           left.derivation_generation == right.derivation_generation &&
           left.derivation_fingerprint == right.derivation_fingerprint;
}

// Scores a bounded window without touching MDBX. The lexical frontier
// alone does not establish canonical or whole-query completeness.
[[nodiscard]] PersistentLexicalCandidateResponse score_persistent_lexical_window(
    const OwnedPersistentLexicalView& view,
    const RetrievalQuery& query,
    ITokenizer& tokenizer,
    const PersistentLexicalCandidateOptions& options);

struct ReferenceLexicalScoringLimits final {
    std::size_t max_query_bytes;
    std::size_t max_posting_visits;
    std::uint64_t max_postings_constructed = std::numeric_limits<std::uint64_t>::max();
};

// Only for a view whose entire ranking population the trusted host has
// approved. eligible_ids must already be authorized for the exact bindings in
// that view. No denied row is accumulated and no callback runs in the scorer.
// The response is private: diagnostics/scores are not safe to release.
[[nodiscard]] PersistentLexicalCandidateResponse score_authorized_reference_lexical_window(
    const OwnedPersistentLexicalView& view,
    const RetrievalQuery& query,
    ITokenizer& tokenizer,
    const PersistentLexicalCandidateOptions& options,
    const std::set<KnowledgeUnitId>& eligible_ids,
    ReferenceLexicalScoringLimits limits);

// Product-reference composition of strict publication matching and B1 scoring.
// The same admitted query terms restrict construction and drive scoring.
[[nodiscard]] PersistentLexicalCandidateResponse score_authorized_selected_reference_window(
    const MdbxPersistentLexicalIndex& source,
    const mdbxc::Transaction& transaction,
    const std::map<KnowledgeUnitId, FlatLexicalUnitInput>& expected_publication,
    std::size_t max_lexical_payload_bytes,
    const RetrievalQuery& query,
    ITokenizer& tokenizer,
    const PersistentLexicalCandidateOptions& options,
    const std::set<KnowledgeUnitId>& eligible_ids,
    ReferenceLexicalScoringLimits limits);

// Explicit tokens already admitted by the trusted local product route.
struct ProductBm25Execution;
[[nodiscard]] PersistentLexicalCandidateResponse score_authorized_selected_reference_terms(
    const MdbxPersistentLexicalIndex& source,
    const mdbxc::Transaction& transaction,
    const std::map<KnowledgeUnitId, FlatLexicalUnitInput>& expected_publication,
    std::size_t max_lexical_payload_bytes,
    const std::vector<Token>& terms,
    const PersistentLexicalCandidateOptions& options,
    const std::set<KnowledgeUnitId>& eligible_ids,
    ReferenceLexicalScoringLimits limits,
    ProductBm25Execution* execution = nullptr);

// Operation-local role partition; body TF/length are the residual of the
// existing postings. No field is inferred from text or assigned at query time.
struct ProjectionFieldSplit final {
    enum Role : std::size_t { Title, Heading, Code, Symbol, Tag, Structured, Body };
    struct Part final {
        Role role;
        std::uint32_t length;
        std::map<TokenId, std::uint32_t> frequencies;
    };
    struct Unit final {
        ResourceId resource_id;
        std::uint64_t resource_generation;
        ProjectionVersionRef version;
        std::vector<Part> parts;
    };
    LexicalIndexDescriptorRef descriptor;
    LexicalPublicationSequence sequence;
    std::array<std::uint64_t, Body> totals{};
    // Explicit, versioned role supplied by the publishing recipe. This
    // experiment allows at most one such role, never an authorization.
    std::string structured_recipe;
    std::map<KnowledgeUnitId, Unit> units;
};

enum class SelectedBm25 : std::uint8_t { Classic, Plus, L, Fields, PlusLogN };

struct SelectedBm25Policy final {
    SelectedBm25 formula = SelectedBm25::Classic;
    double delta = 0;
    const ProjectionFieldSplit* fields = nullptr;
    std::string_view structured_recipe{};
};

struct SelectedDaatScoringLimits final {
    std::size_t max_query_terms;
    std::size_t max_postings_per_term;
    std::size_t max_posting_visits;
    std::size_t max_scored_units;
    std::size_t max_retained_candidates;
};

struct SelectedDaatScoringResult final {
    PersistentLexicalCandidateResponse response;
    std::size_t scored_units = 0;
    std::size_t retained_peak = 0;
    std::size_t physical_postings = 0;
    std::size_t distinct_terms = 0;
    std::size_t scratch_bytes = 0;
};

enum class SelectedWalk { Linear, Heap, Dense, ReferenceTaat, ReferenceDaat };

// Host-only, per-operation selection. The request cannot change scoring.
// The private work receipt must never be disclosed to the search audience.
struct ProductBm25Execution final {
    SelectedWalk walk = SelectedWalk::Linear;
    SelectedBm25Policy policy{};
    std::size_t visits = 0;

    [[nodiscard]] MdbxKb0ProductResponse run(
        const MdbxKb0RetrievalFacade& facade,
        const RetrievalQuery& query,
        const MdbxKb0ProductSources& sources,
        const MdbxKb0TrustedLocalGrant* grant,
        const MdbxKb0ProductLimits& limits = {}) {
        visits = 0;
        // The current strict profile certifies only a flat token union;
        // no supplied field split can be authenticated from that union.
        if(policy.formula == SelectedBm25::Fields || policy.fields)
            return {MdbxKb0ProductStatus::Unavailable, {}};
        return facade.execute_bm25(query, sources, grant, limits, this);
    }
};

// Each occurrence still consumes the original logical visit budget. The
// extra counters describe the actual, non-repeated work in this operation.
[[nodiscard]] SelectedDaatScoringResult score_prepared_selected(
    const SelectedPersistentLexicalView& view,
    const std::vector<Token>& terms,
    const Bm25Options& options,
    const std::set<KnowledgeUnitId>& eligible_ids,
    SelectedDaatScoringLimits limits,
    SelectedBm25Policy policy,
    SelectedWalk walk);

// Opt-in scoring only, using the same query terms as the independently
// matched B1 capture. The trusted caller admits the query and supplies
// eligibility bound to that same view.
// examined_postings charges every consumed occurrence, including denied rows;
// scored_units counts completed eligible scores, including zero scores.
// Retention bounds the whole positive window, not the user K: all candidates
// are still provisional until canonical admission, CAS and T1. No partial hits
// or public diagnostics may escape this internal seam.
[[nodiscard]] SelectedDaatScoringResult score_authorized_selected_daat(
    const SelectedPersistentLexicalView& view,
    const std::vector<Token>& terms,
    const Bm25Options& options,
    const std::set<KnowledgeUnitId>& eligible_ids,
    SelectedDaatScoringLimits limits,
    SelectedBm25Policy policy = {});

// Compare the two traversals on exactly the same prevalidated view.
[[nodiscard]] PersistentLexicalCandidateResponse score_authorized_selected_taat(
    const SelectedPersistentLexicalView& view,
    const std::vector<Token>& terms,
    const Bm25Options& options,
    const std::set<KnowledgeUnitId>& eligible_ids,
    SelectedDaatScoringLimits limits,
    SelectedBm25Policy policy = {});

struct PersistentLexicalAdmissionLimits final {
    std::size_t unit_payload_bytes = 0;
    std::size_t projection_payload_bytes = 0;
    std::size_t manifest_payload_bytes = 0;
    std::size_t manifest_records = 0;
    std::size_t* remaining_metadata_bytes = nullptr;
};

// Revalidates one full persistent observation in the supplied operation
// snapshot. All stores must match the configured canonical DBI prefix and
// context. The caller must select the lexical index from that same profile.
// Limits are literal per candidate, before materialization. The optional
// remaining metadata budget is shared with the caller across all candidates
// and other stages. Exceeding any limit throws
// ProjectionAwareLexicalRetrievalBudgetExceeded, not Stale.
// Neither admission nor its output proves coverage, authority or CAS bytes.
[[nodiscard]] RevisionBoundRetrievalResult admit_persistent_lexical_candidate_in_transaction(
    const PersistentLexicalCandidate& candidate,
    const ScopeId& scope,
    const MdbxStorageContext& context,
    std::string_view table_prefix,
    const MdbxKnowledgeUnitStore& units,
    const MdbxProjectionStore& projections,
    const MdbxResourceManifestStorage& manifests,
    const mdbxc::Transaction& transaction,
    const ProjectionAwareLexicalRetrieverOptions& options,
    PersistentLexicalAdmissionLimits limits);

// Explicit opt-in; the public candidate adapter still uses full replay.
[[nodiscard]] PersistentLexicalCandidateResponse score_selected_persistent_lexical_window(
    const MdbxPersistentLexicalIndex& source,
    const mdbxc::Transaction& transaction,
    const RetrievalQuery& query,
    ITokenizer& tokenizer,
    const PersistentLexicalCandidateOptions& options,
    SelectiveLexicalReadWork* work = nullptr);

} // namespace mdbx_detail
} // namespace agent_memory

#endif

#endif
