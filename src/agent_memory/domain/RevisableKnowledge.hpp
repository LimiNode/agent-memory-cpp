#pragma once
#ifndef AGENT_MEMORY_HEADER_DOMAIN_REVISABLE_KNOWLEDGE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_DOMAIN_REVISABLE_KNOWLEDGE_HPP_INCLUDED

/// \file RevisableKnowledge.hpp
/// \brief Scope-bound semantic decisions. No observer, role or alias grants access.
/// \note Contract: guides/memory-lifecycle-governance-roadmap.md, R1.

#include "Conversation.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace agent_memory::revision {

/// Local monotone ID within a single Space. Zero is unassigned.
namespace detail {
template<class Tag>
class Ordinal final {
public:
    constexpr Ordinal() noexcept = default;
    explicit constexpr Ordinal(std::uint64_t value) noexcept : m_value(value) {}
    template<class T, std::enable_if_t<!std::is_same_v<T, std::uint64_t>, int> = 0>
    Ordinal(T) = delete;
    [[nodiscard]] constexpr std::uint64_t value() const noexcept { return m_value; }
    [[nodiscard]] constexpr bool empty() const noexcept { return !m_value; }
    friend constexpr bool operator==(Ordinal a, Ordinal b) noexcept { return a.m_value == b.m_value; }
    friend constexpr bool operator!=(Ordinal a, Ordinal b) noexcept { return !(a == b); }
    friend constexpr bool operator<(Ordinal a, Ordinal b) noexcept { return a.m_value < b.m_value; }
private:
    std::uint64_t m_value = 0;
};
} // namespace detail

using RecordId = detail::Ordinal<struct RecordIdTag>;
using RecordRevision = detail::Ordinal<struct RecordRevisionTag>;

struct Space final {
    std::string instance;
    ScopeId scope;
};

struct Version final {
    Space space;
    RecordId id;
    RecordRevision revision;
};

struct Cut final {
    Space space;
    std::uint64_t sequence = 0;
};

struct ExternalRecord final { ExternalObjectRef key; std::uint64_t revision = 0; };
struct Account final { ExternalObjectRef key; };
struct Entity final { ExternalObjectRef key; };
struct UnitVersion final { ScopeId scope; KnowledgeUnitId id; std::uint64_t revision = 0; };
using Target = std::variant<EntryRef, ExternalRecord, Account, ActorRef, Entity, UnitVersion>;

bool operator==(const Space&, const Space&) noexcept;
bool operator==(const Version&, const Version&) noexcept;
bool operator==(const Cut&, const Cut&) noexcept;
bool operator==(const ExternalRecord&, const ExternalRecord&);
bool operator==(const Account&, const Account&);
bool operator==(const Entity&, const Entity&);
bool operator==(const UnitVersion&, const UnitVersion&) noexcept;

using Tick = std::int64_t;
enum class Bound : std::uint8_t { Open, Known, Unknown };
enum class Precision : std::uint8_t { Exact, Day, Month, Year };
struct Endpoint final {
    Bound bound = Bound::Open;
    Tick tick = 0;
    static Endpoint known(Tick time) noexcept { return {Bound::Known, time}; }
    static Endpoint unknown() noexcept { return {Bound::Unknown, 0}; }
};

/// Half-open interval. A point has two equal known endpoints. An unknown
/// endpoint is never treated as evidence for membership at any exact time.
struct Validity final {
    Endpoint start;
    Endpoint end;
    bool point = false;
    Precision precision = Precision::Exact;
    [[nodiscard]] bool contains(Tick time) const noexcept;
    static Validity at(Tick time) noexcept;
    static Validity between(Tick first, Tick excluded) noexcept;
};

enum class Kind : std::uint8_t { Observation, Evidence, Claim, Rule, Context, Projection };
enum class Role : std::uint8_t {
    Property, Author, Signer, Sender, Controller, Speaker, QuotedAuthor, Subject,
    Source, Observer, Recipient, Aware, Agrees, Same, Successor, Participant
};
enum class Cardinality : std::uint8_t { Many, Exclusive };
enum class Decision : std::uint8_t { Proposed, Accepted, Dismissed, Withdrawn, Refuted };
/// Pending keeps only a selector and a revision for an explicit fresh computation.
enum class Use : std::uint8_t { Normal, Demoted, Archived, Blocked, Erased, Pending };
enum class Retention : std::uint8_t { Full, Journal, RevisionOnly };
enum class Action : std::uint8_t {
    Create, Propose, Accept, Dismiss, CorrectImport, EditSource, Correct,
    ChangePeriod, Withdraw, Refute, Publish, Demote, Archive, Block, Reinstate,
    Erase, SetRetention, SetAccess,
    /// Output only. A surviving claim lost a proof during cleanup at its cut.
    PruneProof
};

/// All terms in one proof are required; distinct proofs are alternatives.
/// Include exact Rule and Context versions whenever they affect meaning.
using Proof = std::vector<Version>;

/// A negative/aggregate proof must bind the membership of a declared topic.
/// One scope can contain many unrelated topics.
struct Coverage final {
    Space space;
    std::string topic;
    std::uint64_t sequence = 0;
};

struct Content final {
    Kind kind = Kind::Claim;
    Target target;
    Role role = Role::Property;
    std::string property;
    std::string context;
    Cardinality cardinality = Cardinality::Many;
    std::optional<Target> object;
    std::optional<Account> account;
    std::optional<Tick> observed_at;
    Validity valid;
    std::string text;
    std::vector<float> embedding;
    std::string embedding_recipe;
    /// Immutable external object. CorrectImport repairs its representation;
    /// EditSource must bind new bytes to a different object.
    std::optional<ArtifactId> artifact;
    /// Observation only. Fixed at creation; forbids trimming or erasure.
    bool preserve_source = false;
    std::string access;
    std::string topic;
    std::vector<Proof> alternatives;
    std::optional<Coverage> coverage;
};

/// Actor is an accountable party or a named processing principal. Reason is a
/// host-defined code, not a quotation or private free-text justification.
struct Audit final {
    ActorRef actor;
    /// Required for edits. An automatic proof reduction has only its cut.
    std::optional<Tick> recorded_at;
    std::uint32_t reason = 0;
};

/// expected.revision == 0 creates exactly the next ID. The operation number
/// is an opaque non-zero retry token, scoped to this record and prior version.
struct Edit final {
    Version expected;
    std::uint64_t operation = 0;
    Action action = Action::Create;
    Audit audit;
    /// Refute keeps the proposition and interval, but requires the basis
    /// of the negative decision (only alternatives and coverage may change).
    std::optional<Content> content;
    std::optional<Retention> retention;
    std::optional<std::string> access;
    std::optional<std::uint64_t> policy;
};

struct Record final {
    Version version;
    Cut since;
    Decision decision = Decision::Accepted;
    Use use = Use::Normal;
    Retention retention = Retention::Full;
    Content content;
    Audit audit;
    Action action = Action::Create;
    /// Generation at publication, not the policy of a newer head.
    std::uint64_t policy = 1;
    /// First cut invalidating this coverage. Internal to durable admission;
    /// public answers omit it to avoid exposing a later or restricted change.
    std::uint64_t coverage_end = 0;
};

enum class Status : std::uint8_t {
    Ok, Unavailable, HistoryUnavailable, Conflict, Duplicate, NoChange,
    Invalid, Stale, Exhausted, Overflow, Quarantined
};

/// All rights are supplied by the host. Missing callbacks deny access.
/// A callback must be pure and non-reentrant for the duration of a call.
/// The empty label is reserved for journal metadata after removal of the
/// earlier body. Grant it only with independent authority for that version.
struct Access final {
    std::string audience;
    std::uint64_t generation = 0;
    std::function<bool(const Version&, std::string_view)> allows;
    /// Optional additional restriction for conversation entries, also through
    /// proofs, roles and history. Never grants access. Advance generation on
    /// any policy change. External records remain the host's responsibility.
    std::function<bool(const ConversationRef&)> allows_conversation = {};
};

struct Read final {
    Access access;
    Tick valid_at = 0;
    std::optional<Cut> known_at;
    /// Per call across the admission graph, not a time or byte limit.
    /// A continuation may lower this ceiling, never raise its issued limit.
    /// Prepared delivery rechecks from a fresh allowance at that ceiling.
    std::size_t max_visits = std::numeric_limits<std::size_t>::max();
};

struct Selector final {
    Target target;
    Role role = Role::Property;
    std::string property;
    std::string context;
};

enum class Truth : std::uint8_t { Unknown, Supported, Disputed, Refuted };

struct Finding final {
    Record record;
    Proof grounds;
};

struct Answer final {
    Status status = Status::Unavailable;
    Truth truth = Truth::Unknown;
    std::vector<Finding> findings;
    /// Accessible negative decisions never appear as affirmative results.
    std::vector<Finding> rebuttals;
};

struct Transition final {
    Version version;
    Cut since;
    std::optional<Tick> recorded_at;
    Action action = Action::Create;
    std::uint32_t reason = 0;
    std::optional<Record> details;
};

struct Explanation final {
    Status status = Status::Unavailable;
    bool before = false;
    bool after = false;
    std::vector<Transition> events;
};

} // namespace agent_memory::revision

#endif
