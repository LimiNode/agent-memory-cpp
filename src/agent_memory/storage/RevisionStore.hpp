#pragma once
#ifndef AGENT_MEMORY_HEADER_STORAGE_REVISION_STORE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_STORAGE_REVISION_STORE_HPP_INCLUDED

/// \file RevisionStore.hpp
/// \brief Conditional edits and authorized reads in one explicitly bound space.

#include <agent_memory/domain/RecallActivation.hpp>
#include <agent_memory/domain/RevisableKnowledge.hpp>
#include <agent_memory/index/IBinarySignatureEncoder.hpp>
#include <agent_memory/index/MultiProbeHammingIndex.hpp>
#include <agent_memory/lexical/ITokenizer.hpp>

#include <limits>
#include <memory>

namespace agent_memory::revision {

struct Cleanup final {
    bool use_blocked = false;
    bool managed_rows_removed = false;
    bool indexes_rebuilt = false;
    std::size_t dependent_rows_removed = 0;
    std::size_t independent_copies = 0;
    /// Host copies, backups and media are outside the profile.
    bool external_pending = false;
};

struct Result final {
    Status status = Status::Invalid;
    Version version;
    Cut cut;
    std::size_t affected = 0;
    Cleanup cleanup;
};

enum class Retrieval : std::uint8_t { All, Lexical, Vector, Hybrid };
struct ByParty final {
    Target party;
    Role role = Role::Author;
    std::string property;
    std::string context;
};

/// Hybrid weights only. Rank is one-based. Zero disables a channel.
struct RankFusion final {
    double constant = 60.0;
    double lexical = 1.0;
    double vector = 1.0;
};

/// Optional per-call candidate stage after R1 admission. The encoder must
/// be deterministic, local, non-reentrant and must not keep input vectors.
struct BinaryCandidates final {
    std::shared_ptr<const IBinarySignatureEncoder> encoder;
    std::size_t shortlist = 0;
    /// No probe options selects exact Hamming. The dense ranking can still
    /// lose recall when the shortlist is smaller than the eligible population.
    std::optional<MultiProbeHammingIndexOptions> probes;
    bool rerank_cosine = true;
    /// Packed signature bytes, query included; not an allocator or CPU limit.
    std::size_t max_bytes = std::numeric_limits<std::size_t>::max();
};

struct BinaryWork final {
    std::size_t population = 0;
    std::size_t compared = 0;
    std::size_t shortlisted = 0;
    std::size_t signature_bytes = 0;
    std::size_t postings = 0;
    bool multiprobe = false;
    bool reranked = false;
};

struct Query final {
    std::optional<Kind> kind;
    std::optional<ByParty> by;
    Retrieval mode = Retrieval::All;
    std::string text;
    std::vector<float> embedding;
    std::string embedding_recipe;
    std::size_t page_size = 10;
    std::size_t max_candidates = 100000;
    bool full_scan = false;
    /// Every exact input actually used to form or expand the query, even
    /// when not a hit. They are required together and are not citations.
    Proof planner_inputs;
    /// Deterministic local tokenizer shared by documents and queries. A
    /// custom tokenizer requires a versioned analysis identifier. No I/O,
    /// store reentry or retained text. Tickets keep this object alive.
    std::shared_ptr<const ITokenizer> tokenizer;
    std::string analysis_id;
    TokenizeOptions token_options;
    /// Each clause must produce one token. Applied to both channels.
    std::vector<std::string> include_terms;
    std::vector<std::string> exclude_terms;
    RankFusion fusion;
    /// Per call across query, clauses and all admitted documents.
    std::size_t max_lexical_bytes = std::numeric_limits<std::size_t>::max();
    std::size_t max_tokens = std::numeric_limits<std::size_t>::max();
    /// Optional inclusive cosine floor on the dense channel, before fusion.
    /// Not a semantic truth threshold; no universal default.
    std::optional<float> min_cosine;
    /// Host must hold a strong reference through use. Never retain usage
    /// history in cursors. Expired snapshots fail Stale, not unranked.
    std::optional<std::weak_ptr<const RecallProfile>> activation;
    /// Disabled by default. Applies only to the vector channel.
    std::optional<BinaryCandidates> binary;
    /// Require 1..64 consecutive normalized whole tokens before scoring.
    /// Set token_options.emit_identifier_parts=false. Not byte equality,
    /// a sentence boundary, an inference or an implicit query rewrite.
    std::optional<std::string> required_phrase;
};

struct Hit final {
    Finding finding;
    double score = 0;
    /// Role and equivalence path, not an authorization grant.
    Proof via;
    /// Only present when activation was requested. score remains relevance.
    std::optional<RecallScore> recall = std::nullopt;
};

namespace detail { struct Ticket; class Backend; class Engine; }

/// Bound to this open store. A different attachment or reopening makes it
/// stale. It contains the supplied query, never returned text or embeddings.
class Cursor final {
public:
    explicit operator bool() const noexcept { return bool(m_ticket); }
private:
    friend class RevisionStore;
    std::shared_ptr<const detail::Ticket> m_ticket;
};

struct Page final {
    Status status = Status::Unavailable;
    std::vector<Hit> hits;
    Cursor next;
    std::size_t examined = 0;
    /// Confirmed inputs of this plan, not semantic grounds for the hits.
    Proof planner_inputs;
    /// Local candidate work on authorized records, not a completeness claim.
    std::optional<BinaryWork> binary_work;
};

/// Opaque prepared work; only deliver() can hydrate it at today's permissions.
class Prepared final {
public:
    [[nodiscard]] Status status() const noexcept { return m_status; }
private:
    friend class RevisionRetriever;
    friend class RevisionStore;
    Status m_status = Status::Unavailable;
    std::shared_ptr<const detail::Ticket> m_ticket;
    struct Selection final {
        Version record;
        Proof grounds;
        Proof via;
    };
    std::vector<Selection> m_matches;
};

struct Context final {
    Status status = Status::Unavailable;
    std::string text;
    std::vector<Version> citations;
    /// What was retrieved may differ from what contributed text. Citations
    /// are exact links, not an attestation of any proposition about that text.
    Proof retrieved;
    Proof included;
    Proof planner_inputs;
};

/// Trusted writer API. Use Read-bound methods for user-facing operations.
/// Writers must never allocate another logical record for a revoked source.
/// Operations serialize on one attachment; the durable backend compares a
/// committed predecessor across attachments. Host callbacks must not reenter.
/// See guides/memory-lifecycle-governance-roadmap.md, R1.
class RevisionStore final {
public:
    explicit RevisionStore(Space space);
    ~RevisionStore();
    RevisionStore(const RevisionStore&) = delete;
    RevisionStore& operator=(const RevisionStore&) = delete;

    [[nodiscard]] Cut cut() const;
    [[nodiscard]] Version next() const;
    [[nodiscard]] Coverage coverage(std::string topic) const;
    [[nodiscard]] std::uint64_t policy() const;
    [[nodiscard]] Status advance_policy(std::uint64_t expected);
    [[nodiscard]] Result apply(const Edit&);
    /// Trusted maintenance only. Returns no content; usable after a restart.
    [[nodiscard]] std::vector<Version> pending() const;
    /// Rebuild disposable current indexes from retained authority.
    void rebuild();
    /// A restored copy stays unavailable until a trusted host supplies
    /// revocations from outside the rollback boundary, including an empty set,
    /// and a fresh instance name. A restored branch must not reissue an ID,
    /// version or knowledge cut from the abandoned future of that instance.
    [[nodiscard]] Status reconcile(const Space& snapshot, const std::vector<RecordId>& revoked,
                                   std::string new_instance);

    [[nodiscard]] Answer get(RecordId, const Read&) const;
    [[nodiscard]] Answer resolve(const Selector&, const Read&) const;
    [[nodiscard]] Explanation history(RecordId, const Read&, std::size_t budget) const;
    /// Budget counts record visits (including aliases and support) and retained
    /// transitions. Exhaustion returns no half-authorized explanation.
    [[nodiscard]] Explanation explain(const Selector&, const Target& party,
                                      const Read&, Cut from, Cut to, std::size_t budget) const;

    [[nodiscard]] Page search(const Query&, const Read&, const Cursor& = {}) const;
    [[nodiscard]] Prepared prepare(const Query&, const Read&, const Cursor& = {}) const;
    [[nodiscard]] Page deliver(const Prepared&, const Access&) const;
    [[nodiscard]] Context context(const Prepared&, const Access&, std::size_t max_bytes) const;

private:
    friend class MdbxRevisionStore;
    RevisionStore(Space, std::unique_ptr<detail::Backend>, bool restored);
    std::unique_ptr<detail::Engine> m_engine;
};

} // namespace agent_memory::revision

#endif
