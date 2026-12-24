#pragma once
#ifndef AGENT_MEMORY_HEADER_STORAGE_REVISION_STORE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_STORAGE_REVISION_STORE_HPP_INCLUDED

/// \file RevisionStore.hpp
/// \brief Conditional edits and authorized reads in one explicitly bound space.

#include <agent_memory/domain/RevisableKnowledge.hpp>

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
};

struct Hit final {
    Finding finding;
    double score = 0;
    /// Role and equivalence path, not an authorization grant.
    Proof via;
};

namespace detail { struct Ticket; struct ProjectionRead; class Backend; class Engine; }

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
};

/// Opaque prepared work; only deliver() can hydrate it at today's permissions.
class Prepared final {
public:
    [[nodiscard]] Status status() const noexcept { return m_status; }
private:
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

/// Byte and citation ranges for one included record. The added newline is
/// outside the byte range. Offsets refer to this returned Context, never
/// to the original document or to the host's eventual prompt.
struct ContextSlice final {
    std::size_t retrieved_index;
    std::size_t text_offset;
    std::size_t text_bytes;
    /// Record first, then its chosen direct grounds, then its role path.
    std::size_t citation_offset;
    std::size_t grounds_count;
    std::size_t via_count;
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
    /// One per included entry, in order. Never includes planner-only inputs.
    std::vector<ContextSlice> slices;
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
    friend struct detail::ProjectionRead;
    Page search_impl(const Query&, const Read&, const Cursor&, detail::ProjectionRead*) const;
    Page deliver_impl(const Prepared&, const Access&, detail::ProjectionRead*) const;
    RevisionStore(Space, std::unique_ptr<detail::Backend>, bool restored);
    std::unique_ptr<detail::Engine> m_engine;
};

} // namespace agent_memory::revision

#endif
