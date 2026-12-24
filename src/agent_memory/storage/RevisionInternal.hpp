#pragma once
#ifndef AGENT_MEMORY_HEADER_STORAGE_REVISION_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_STORAGE_REVISION_INTERNAL_HPP_INCLUDED

#include "RevisionStore.hpp"

#include <map>
#include <mutex>
#include <set>
#include <utility>

namespace agent_memory::revision::detail {

using Ids = std::set<RecordId>;
// Internal short circuit, converted to a payload-free status at read boundaries.
struct MissingHistory final {};
struct OutOfVisits final {};
inline constexpr std::size_t max_proof_depth = 128;
struct TargetOrder final {
    bool operator()(const Target&, const Target&) const;
};
using Posting = std::map<Target, Ids, TargetOrder>;

struct Slot final {
    Record head;
    std::uint64_t operation = 0;
    std::vector<Transition> past;
};
using Rows = std::map<RecordId, Slot>;

struct Header final {
    Cut cut;
    std::uint64_t high = 0;
    std::uint64_t policy = 1;
    bool quarantined = false;
    std::map<std::string, std::uint64_t> coverage;
};

/// Disposable and audience-neutral. Only the immutable subject bucket
/// may narrow candidates for a historical claim; all grants, values and
/// proof paths are read at the requested cut.
struct Index final {
    Posting subjects;
    Posting objects;
    Posting accounts;
    std::map<RecordId, Ids> dependents;
    std::map<std::string, Ids> negatives;
    Ids projections;
    /// Slots whose past can reference another revision. No historical text,
    /// proof bodies or audience-specific postings are duplicated.
    Ids with_history;
    void change(const Slot&, bool add);
};

struct State final {
    Header header;
    Rows rows;
    Index index;
    void rebuild();
    void validate() const;
};

/// An atomic delta for one decision, never a cloned store.
struct Delta final {
    Header header;
    Rows rows;
};

/// A backend checks the predecessor inside its write transaction. Reads
/// validate the attachment against a single committed header or reload.
class Backend {
public:
    virtual ~Backend() = default;
    virtual void refresh(State&) = 0;
    virtual bool commit(const Header&, const Delta&) = 0;
};

// A cut and record version can coincide in two attached copies of a
// profile. A ticket must not replay against another live or restored copy.
struct Attachment final {};

struct Ticket final {
    std::shared_ptr<const Attachment> attachment;
    Query query;
    Cut prepared_at;
    std::string audience;
    std::uint64_t generation = 0;
    Tick valid_at = 0;
    std::optional<Cut> known_at;
    std::size_t offset = 0;
    std::size_t max_visits = 0;
    bool conversation_gate = false;
};

// Internal only. Do not expose consulted dependencies outside the adapter:
// contributing records need not be visible on the final page.
struct ProjectionRead final {
    Cut cut;
    Tick valid_at = 0;
    std::map<std::uint64_t, UnitVersion> units;
    std::size_t max_units = 0;
    bool conflicting_versions = false;
    Page run(const RevisionStore& store, const Prepared& prepared, const Access& access) {
        return store.deliver_impl(prepared, access, this);
    }
};

Context compose_context(Page, std::size_t max_bytes);

struct Match final {
    Answer answer;
    Proof via;
    bool matched = false;
};

class View final {
public:
    View(const State&, const Read&, bool full_scan = false, std::size_t* budget = nullptr);
    View(const View&) = delete;
    View& operator=(const View&) = delete;
    void visit(std::size_t count = 1) const;
    Status status = Status::Ok;
    const Record* at(RecordId) const;
    bool gap(RecordId) const;
    bool describable(const Record&, Ids&) const;
    const Ids& potential_gaps(Ids* all = nullptr) const;
    bool allowed(const Record&) const;
    bool usable(const Record&, Proof* = nullptr, bool archive = false, bool* conflict = nullptr) const;
    bool refuted(const Record&, Proof&) const;
    Finding finding(const Record&, const Proof&) const;
    Match resolve(const Selector&, const Target* = nullptr) const;
    Page select(const Query&, std::size_t offset, std::size_t& next, ProjectionRead* = nullptr);
    Ids subjects(const Target&) const;
    bool link(const Target&, const Target&, const std::string&, Proof&) const;
    Ids candidates(const ByParty&) const;
private:
    const Record* exact(const Version&) const;
    bool usable_path(const Record&, Proof*, bool, Ids&, Decision = Decision::Accepted,
                     bool arbitrate = true, bool* conflict = nullptr, std::size_t depth = 1) const;
    bool disputed(const Record&, Ids&) const;
    Ids incident(const Target&) const;
    std::map<Target, Proof, TargetOrder> aliases(const Target&, const std::string&, Ids* = nullptr) const;
    const State& m_state;
    const Read& m_read;
    const Index* m_postings;
    bool m_full_scan;
    std::unique_ptr<Index> m_snapshot;
    const ByParty* m_filter = nullptr;
    ProjectionRead* m_inputs = nullptr;
    std::map<Target, Proof, TargetOrder> m_paths;
    std::uint64_t m_sequence;
    mutable std::optional<Ids> m_gaps;
    mutable std::size_t m_remaining;
    std::size_t& m_budget;
    // Only positive, ordinary, non-recursive-arbitration proof checks.
    // The local view fixes cut, access decision, policy and effective time.
    mutable std::map<RecordId, std::size_t> m_verified_depth;
    mutable std::size_t m_nested_checks = 0;
};

class Engine final {
public:
    Engine(Space space, std::unique_ptr<Backend>, bool restored);
    std::unique_lock<std::mutex> lock();
    Result apply(const Edit&);
    bool install(Delta&);
    const std::shared_ptr<const Attachment> attachment = std::make_shared<Attachment>();
    State state;
    bool quarantined;
private:
    std::mutex m_mutex;
    bool m_invalid = false;
    std::unique_ptr<Backend> m_backend;
};

bool valid(const Target&, const Space&);
bool valid(const Content&, const Space&);
bool same(const Content&, const Content&);
bool same_selector(const Content&, const Content&);
bool matches(const Content&, const Selector&);
bool source(const Target&);
Target lineage(Target);
bool party(const Target&);
std::uint64_t coverage_of(const Header&, const std::string&);
std::vector<RecordId> closure(const State&, RecordId);
void erase_rows(const State&, Delta&, const Ids&, Cleanup&, bool permanent);
Transition trace(const Record&, bool full);
bool policy_bound(const Content&);
void validate_slot(const Slot&, const Header&, RecordId);

} // namespace agent_memory::revision::detail

#endif
