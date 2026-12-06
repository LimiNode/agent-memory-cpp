#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_CONVERSATION_DURABLE_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_CONVERSATION_DURABLE_INTERNAL_HPP_INCLUDED

// Internal qualification vertical, not an installed IConversationStore implementation.
// Owner: guides/conversation-durable-physical-contract.md.
#include "ConversationDurableCodecInternal.hpp"
#include "MdbxStorageContext.hpp"

#include <array>
#include <map>
#include <vector>

#if AGENT_MEMORY_HAS_MDBX
struct MDBX_txn;
namespace agent_memory::detail::conversation_durable {

struct MapPolicy final {
    std::uint64_t upper_bytes;
    std::uint64_t growth_bytes;
};

struct DurableOptions final {
    DurableOptions(std::shared_ptr<MdbxStorageContext> context, std::string allocation_namespace,
        Quotas quotas, MapPolicy map_policy);
    std::shared_ptr<MdbxStorageContext> context;
    std::string allocation_namespace;
    Quotas quotas;
    MapPolicy map_policy;
    StorageDescriptor descriptor;
    std::string table_prefix = "agent_memory";
    bool allow_initialize = false;
    // Host-declared COMPLETE environment peak, excluding this three-DBI profile.
    // Include every companion/host table and all simultaneous migration reserves.
    // Actual unaccounted occupied tables cause refusal, never consume the reserve.
    std::uint64_t other_profile_peak_dbis = 0;
    std::uint64_t max_live_bytes = 128U * 1024U * 1024U;
    std::uint64_t max_read_raw_bytes = 32U * 1024U * 1024U;
    std::uint64_t max_read_rows = 262144;
    // Opt-in, instance-local single completed Current fold. Zero disables it;
    // hard cap 64 MiB. Retained cache plus per-call scratch/output must also fit
    // max_live_bytes. A capacity miss evicts/falls back to the bounded full fold.
    // Derived views only: never persisted, authoritative, or owned by tokens.
    std::uint64_t max_current_cache_bytes = 0;
};

// Test-only hooks are passed explicitly, never persisted. They may throw before commit.
enum class WriteStep {
    BeforeTransaction, BeforeWrites, AfterRevision, AfterSource, AfterGeneration,
    AfterConversation, AfterProfile, BeforeCommit, BeforeSchemaCommit
};
enum class CurrentDiagnosticMode { None, PhysicalOnly, DecodeOnly };
// Non-installed experiment DTOs, not an adopted persistence/API contract.
// See the 2026-12-02 isolated decision section of the existing Current note.
struct CurrentOccurrenceState final {
    std::uint64_t root = 0;
    int type = -1;
    std::optional<EntryRef> content_ref;
    EntryRef selected;
};
struct CurrentRootState final {
    ConversationMessageView view; // Compact snapshots leave metadata/content empty.
    std::size_t root_bytes = 0, state_bytes = 0, content_bytes = 0;
};
struct CurrentCheckpointState final {
    Incarnation incarnation{};
    ConversationRef conversation;
    ScopeId scope;
    std::string policy_binding;
    std::uint64_t frontier = 0, next_entry = 1;
    std::map<std::uint64_t, CurrentOccurrenceState> occurrences;
    std::map<std::uint64_t, CurrentRootState> roots;
};
struct CurrentProjectionExperiment final {
    const CurrentCheckpointState* resume = nullptr;
    CurrentCheckpointState* capture = nullptr;
    bool strict_prefix = true;
    bool compact = true;
    bool capture_only = false;
    // Exact-frontier materialization can supply only the requested root page.
    // It may not process a suffix or claim strict full-history validation.
    bool materialized_page = false;
    // Qualification-only exact publication versions of the requested roots.
    // Not encoded in the canonical store or in existing checkpoint grammar.
    const std::map<std::uint64_t, std::uint64_t>* root_reference_generations = nullptr;
    // Exact, ordered candidate chain IDs from the qualification index. The
    // caller checks completeness; only this chain is folded using canonical
    // revisions. No ordinary Current call takes this path.
    const std::vector<std::uint64_t>* chain_entries = nullptr;
    // A caller-owned transaction is used only by the experimental synchronous
    // publication path. It must remain on this thread for the entire call.
    MDBX_txn* transaction = nullptr;
};
[[nodiscard]] constexpr bool current_root_reference_visible(
    std::uint64_t row_generation, std::uint64_t root_generation, std::uint64_t frontier) noexcept {
    return row_generation != 0 && row_generation <= root_generation && root_generation <= frontier;
}
struct QualificationHooks final {
    bool force_digest_collision = false;
    void (*before_commit_step)(WriteStep) = nullptr;
    // Runs only after the wrapper has returned successfully from commit, before
    // the operation returns. Not a native-commit-internal injection point. It
    // cannot throw or promise rollback; the process harness may terminate here.
    void (*after_commit)() noexcept = nullptr;
    // Called after Current releases its owned read transaction, including refused
    // work. The isolated projection experiment may borrow a caller transaction;
    // its nonthrowing observer then runs while that caller transaction is active.
    // The borrowed counter record is valid only during this nonthrowing callback.
    void (*after_current_read)(const CurrentReadWork&) noexcept = nullptr;
    bool profile_current_phases = false;
    // Isolated decision experiment only: these modes intentionally return no
    // Current messages and are never conformant serving implementations.
    CurrentDiagnosticMode current_diagnostic = CurrentDiagnosticMode::None;
    CurrentProjectionExperiment* projection_experiment = nullptr;
    // Explicit isolated qualification seam, never a production host callback.
    void (*publish_projection)(MDBX_txn*, const Profile&, const ConversationRef&, bool correction) = nullptr;
};

class MdbxConversationDurable final : public IConversationImportSink, public IConversationHistory {
public:
    explicit MdbxConversationDurable(DurableOptions, QualificationHooks = {});
    ~MdbxConversationDurable() override;
    MdbxConversationDurable(const MdbxConversationDurable&) = delete;
    MdbxConversationDurable& operator=(const MdbxConversationDurable&) = delete;
    [[nodiscard]] ConversationWriteResult create_conversation(
        const ConversationStoreAccess&, const ConversationRef&);
    [[nodiscard]] ConversationWriteResult import_observation(
        const ConversationStoreAccess&, const ConversationSourceObservation&);
    // Representation CAS, not a new source occurrence. Original mappings and
    // their admission receipts remain immutable; stale CAS precedes NoChange.
    [[nodiscard]] ConversationWriteResult correct(const ConversationStoreAccess&,
        const ConversationEnvelope&, EventRevision expected_revision, const std::string& reason_code);
    [[nodiscard]] ConversationReadResult read_exact(
        const ConversationStoreAccess&, const EntryRef&, const ConversationReadLimits& = {}) const;
    // Owning instance-bound continuation; each call opens a fresh transaction.
    [[nodiscard]] ConversationReadResult read_history(
        const ConversationStoreAccess&, const ConversationRef&, const ConversationReadLimits& = {},
        const std::optional<ConversationContinuation>& continuation = std::nullopt) const;
    [[nodiscard]] ConversationReadResult read_current(
        const ConversationStoreAccess&, const ConversationRef&, const ConversationReadLimits& = {},
        const std::optional<ConversationContinuation>& continuation = std::nullopt) const override;
    [[nodiscard]] const IConversationHistory& history() const noexcept override { return *this; }
    // Qualification-only explicit historical selector, not a portable public API.
    // Frontier is nonzero and not before creation or beyond the current commit.
    // The (entry, revision) pair is exclusive; only (0, 0) starts at the beginning.
    [[nodiscard]] ConversationReadResult read_history_at(const ConversationStoreAccess&,
        const ConversationRef&, const ConversationReadLimits&, std::uint64_t frontier,
        std::uint64_t seek_entry = 0, std::uint64_t seek_revision = 0) const;
    [[nodiscard]] ConversationReadResult read_current_at(const ConversationStoreAccess&,
        const ConversationRef&, const ConversationReadLimits&, std::uint64_t frontier,
        std::uint64_t seek_root = 0) const;
private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace agent_memory::detail::conversation_durable
#endif
#endif
