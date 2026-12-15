#pragma once
#ifndef AGENT_MEMORY_HEADER_STORAGE_DURABLE_RECORD_STORE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_STORAGE_DURABLE_RECORD_STORE_HPP_INCLUDED

/// \file DurableRecordStore.hpp
/// \brief Experimental neutral immutable-record protocol and in-memory reference store.
/// \note No execution, recovery decisions, filesystem durability or persisted format.

#include <agent_memory/domain/ByteView.hpp>
#include <agent_memory/domain/ExternalObjectRef.hpp>
#include <agent_memory/domain/KnowledgeUnit.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace agent_memory {

/// A scope-qualified owner-assigned stream name, not an external object identifier.
struct RecordStreamId final {
    ScopeId scope;
    std::string name;
};

/// Scope-qualified transaction identity; not an operation ID or causal clock.
struct RecordBatchId final {
    ScopeId scope;
    std::string name;
};

/// Immutable position; sequence is one based and local to the stream.
/// UINT64_MAX is reserved for an exhausted next-sequence head, not a record.
struct RecordRef final {
    RecordStreamId stream;
    std::uint64_t sequence = 0;
};

/// Exact identity of one store history. Creation requires a new host-issued
/// nonzero incarnation; reopen preserves it. A physical prefix is not an issuer.
struct RecordStoreIdentity final {
    ExternalObjectRef logical_store;
    std::array<std::uint8_t, 16> incarnation{};
};

/// External evidence; local keys and batch members remain compact.
struct QualifiedRecordRef final {
    RecordStoreIdentity store;
    RecordRef local;
};

/// A durable coordinate naming one confirmed commit, not a cursor or causal clock.
/// A persistent backend may resolve it after reopen; an empty history has no anchor.
struct RecordHistoricalFrontier final {
    RecordStoreIdentity store;
    RecordBatchId batch;
    std::uint64_t publication_ordinal = 0;
};

/// Opaque schema/canonicalization identity, independent of the verification algorithm.
struct RecordPayloadProfile final {
    std::string name;
    std::uint64_t revision = 0;
};

enum class RecordDigestAlgorithm : std::uint8_t { Sha256V1 = 1 };

struct QualifiedRecordDigest final {
    RecordPayloadProfile profile;
    RecordDigestAlgorithm algorithm = RecordDigestAlgorithm::Sha256V1;
    std::array<std::uint8_t, 32> bytes{};
};

[[nodiscard]] bool operator==(const RecordStreamId&, const RecordStreamId&) noexcept;
[[nodiscard]] bool operator==(const RecordBatchId&, const RecordBatchId&) noexcept;
[[nodiscard]] bool operator==(const RecordRef&, const RecordRef&) noexcept;
[[nodiscard]] bool is_valid_record_store_identity(const RecordStoreIdentity&) noexcept;
[[nodiscard]] bool operator==(const RecordStoreIdentity&, const RecordStoreIdentity&);
[[nodiscard]] bool operator==(const QualifiedRecordRef&, const QualifiedRecordRef&);
[[nodiscard]] bool operator==(const RecordHistoricalFrontier&, const RecordHistoricalFrontier&);
[[nodiscard]] bool operator==(const RecordPayloadProfile&, const RecordPayloadProfile&) noexcept;
[[nodiscard]] bool operator==(const QualifiedRecordDigest&, const QualifiedRecordDigest&) noexcept;

/// Hashes only the exact canonical bytes; profile is separately qualified, not hashed in.
/// \throws std::invalid_argument For invalid profile, invalid byte view or payload above 512 MiB.
[[nodiscard]] QualifiedRecordDigest digest_record_payload(RecordPayloadProfile profile, ByteView payload);

struct RecordEnvelope final {
    RecordRef ref;
    QualifiedRecordDigest content_digest;
    ByteBuffer canonical_payload;
    /// Previous content digest in this stream, not semantic or causal lineage.
    std::optional<QualifiedRecordDigest> predecessor;
};

struct RecordStreamHead final {
    RecordStreamId stream;
    std::uint64_t next_sequence = 1;
    std::optional<QualifiedRecordDigest> last_digest;
};

/// CAS operand (same fields as a read head; submitting it confers no authority).
using ExpectedRecordHead = RecordStreamHead;

struct RecordBatch final {
    RecordBatchId id;
    /// Contains each written stream exactly once; may include guard-only streams.
    std::vector<ExpectedRecordHead> expected_heads;
    /// Globally interleavable in caller order, contiguous in each individual stream.
    std::vector<RecordEnvelope> appends;
};

struct RecordBatchMembership final {
    RecordBatchId batch;
    std::size_t record_index = 0;
    std::size_t record_count = 0;
};

struct StoredRecord final {
    RecordEnvelope envelope;
    RecordBatchMembership membership;
};

/// Original receipt: exact positions in original append order, not a reconstruction from current heads.
struct RecordCommit final {
    RecordBatchId batch;
    /// Also retains guard-only heads for explicit lost-acknowledgement reconciliation.
    std::vector<ExpectedRecordHead> expected_heads;
    std::vector<RecordRef> ordered_records;
    /// Local visibility boundary, not a distributed clock or an authorization grant.
    std::uint64_t publication_ordinal = 0;
};

enum class RecordMutationStatus {
    Committed, Conflict, InvalidRequest, IntegrityMismatch, UnsupportedDigest,
    ResourceLimit, Unavailable, Indeterminate, IncompatibleProfile
};

enum class RecordReadStatus {
    Found, Partial, NotFound, InvalidRequest, InvalidFrontier,
    BudgetExhausted, Corrupt, UnsupportedDigest, Unavailable,
    ForeignStore, IncompatibleProfile
};

/// An instance-local frontier pin costs one item and eight logical output bytes,
/// independent of the backend's verification work or the token's allocation size.
struct RecordReadLimits final {
    std::size_t max_items = 64;
    std::size_t max_output_bytes = 4U * 1024U * 1024U;
    /// Independent work ceilings: visited/decoded physical values on a durable backend;
    /// inspected logical values and their charges on the in-memory reference.
    std::size_t max_work_items = 16384;
    std::size_t max_work_bytes = 128U * 1024U * 1024U;
};

/// Charges consumed by one read, including work on absence or refusal.
/// Output counts only returned evidence; work counts the backend's admitted
/// verification work, not heap usage, elapsed time or physical device I/O.
struct RecordReadUsage final {
    std::size_t output_items = 0;
    std::size_t output_bytes = 0;
    std::size_t work_items = 0;
    std::size_t work_bytes = 0;
};

/// Atomically subtracts reported usage. Missing or excessive usage refuses
/// without changing the allowance; an unmetered adapter is not zero-cost.
[[nodiscard]] bool consume_record_read_usage(
    RecordReadLimits& remaining, const std::optional<RecordReadUsage>& usage) noexcept;

/// Necessary output allowance for capture + original receipt + each member
/// read once. Uses shared logical charges, without exposing their formulas.
/// Does not predict history-dependent backend work, admission success or a
/// future reconciliation outcome. Found means only this preflight passed.
[[nodiscard]] RecordReadStatus preflight_record_reconciliation(
    const RecordBatch&, const RecordReadLimits&) noexcept;

struct RecordHeadResult final {
    RecordReadStatus status = RecordReadStatus::InvalidRequest;
    std::optional<RecordStreamHead> head;
};

struct ExactRecordResult final {
    RecordReadStatus status = RecordReadStatus::InvalidRequest;
    std::optional<StoredRecord> record;
    /// Missing means unmetered; callers sharing an allowance must refuse it.
    std::optional<RecordReadUsage> usage = std::nullopt;
};

struct RecordCommitResult final {
    RecordReadStatus status = RecordReadStatus::InvalidRequest;
    std::optional<RecordCommit> commit;
    /// R1/R2 meter successful and absent lookups and attempted verification work.
    std::optional<RecordReadUsage> usage = std::nullopt;
};

struct RecordRangeResult final {
    RecordReadStatus status = RecordReadStatus::InvalidRequest;
    std::vector<StoredRecord> records;
    /// Inclusive position for the next page, using the same frontier.
    std::optional<std::uint64_t> next_sequence;
};

class IDurableRecordStore;

/// An owning, instance-bound historical visibility pin, not a persistent cursor or a grant.
/// It carries no open backend transaction. A default token cannot be used for reads.
class RecordFrontier final {
public:
    RecordFrontier() = default;

private:
    friend class IDurableRecordStore;
    std::shared_ptr<const void> m_identity;
    std::uint64_t m_ordinal = 0;
};

/// No pin is returned on refusal; a missing/unverified store is not an empty cut.
struct RecordFrontierResult final {
    RecordReadStatus status = RecordReadStatus::InvalidRequest;
    std::optional<RecordFrontier> frontier;
    /// Capture is metered by R1/R2; unmetered extensions leave this absent.
    std::optional<RecordReadUsage> usage = std::nullopt;
};

enum class RecordRecoveryStatus {
    Complete, Incomplete, BudgetExhausted, Corrupt, Unavailable,
    InvalidRequest, ForeignStore, IncompatibleProfile, UnsupportedDigest, UnexpectedStream
};

/// A bounded audit of the entire logical journal, not a filter over these streams.
/// Absence of an allowed stream is valid; the evidence then reports its empty head.
struct RecordRecoveryRequest final {
    RecordStoreIdentity store;
    std::vector<RecordStreamId> allowed_streams;
    std::size_t max_records = 1024;
    std::size_t max_batches = 1024;
    std::size_t max_work_items = 16384;
    std::size_t max_work_bytes = 128U * 1024U * 1024U;
};

struct VerifiedRecordRecovery final {
    RecordStoreIdentity store;
    RecordFrontier frontier;
    /// Only a nonempty verified history has a durable anchor.
    std::optional<RecordHistoricalFrontier> anchor;
    /// Includes empty heads, in the request's allowed_streams order.
    std::vector<RecordStreamHead> stream_heads;
    std::size_t committed_records = 0;
    std::size_t committed_batches = 0;
};

struct RecordRecoveryResult final {
    RecordRecoveryStatus status = RecordRecoveryStatus::InvalidRequest;
    /// All-or-nothing evidence. The first audit profile has no continuation.
    std::optional<VerifiedRecordRecovery> evidence;
};

/// \brief Neutral record operations. Scope/authority and semantic interpretation are host responsibilities.
/// \note Buffer and limit ownership are explicit; results do not borrow store memory.
/// Unknown payload schemas remain opaque. A valid digest is not evidence of authority,
/// authenticity or semantic validity. A durable adapter must document recovery and the
/// conditions for an authoritative NotFound; Indeterminate is never a Conflict.
class IDurableRecordStore {
public:
    virtual ~IDurableRecordStore();

    [[nodiscard]] virtual RecordHeadResult head(
        const RecordStreamId&, const RecordReadLimits& = {}) const = 0;
    /// A valid but previously committed batch ID is a Conflict, even if its appends are identical.
    [[nodiscard]] virtual RecordMutationStatus append_batch(const RecordBatch&) = 0;
    /// Lookup never appends or executes anything; resolve the receipt's exact refs to compare bytes.
    [[nodiscard]] virtual RecordCommitResult lookup_commit(
        const RecordBatchId&, const RecordReadLimits& = {}, const RecordFrontier* = nullptr) const = 0;
    [[nodiscard]] virtual ExactRecordResult read_exact(
        const RecordRef&, const RecordReadLimits& = {}, const RecordFrontier* = nullptr) const = 0;
    /// Refuses unqualified/mismatched history even when the local position exists.
    [[nodiscard]] virtual ExactRecordResult read_qualified(
        const QualifiedRecordRef&, const RecordReadLimits& = {}, const RecordFrontier* = nullptr) const = 0;
    [[nodiscard]] virtual RecordFrontierResult capture_frontier(const RecordReadLimits& = {}) const = 0;
    /// Resolves an exact retained committed anchor and issues a new instance-local pin.
    [[nodiscard]] virtual RecordFrontierResult resolve_frontier(
        const RecordHistoricalFrontier&, const RecordReadLimits& = {}) const = 0;
    /// Bounded ordered read at the same pin across pages. A pin is not a causal order.
    /// Start positions follow the RecordRef sequence domain.
    [[nodiscard]] virtual RecordRangeResult read_range(
        const RecordStreamId&, std::uint64_t first_sequence, const RecordFrontier&,
        const RecordReadLimits& = {}) const = 0;

protected:
    [[nodiscard]] static RecordFrontier make_frontier(
        std::shared_ptr<const void> identity, std::uint64_t ordinal) noexcept;
    [[nodiscard]] static std::optional<std::uint64_t> match_frontier(
        const RecordFrontier&, const std::shared_ptr<const void>& identity) noexcept;
};

/// Count and logical-byte limits for this reference instance (not an RSS or production profile).
struct RecordStoreOptions final {
    ScopeId scope;
    std::size_t max_streams = 1024;
    std::size_t max_records = 16384;
    std::size_t max_commits = 16384;
    std::size_t max_record_bytes = 2U * 1024U * 1024U;
    std::size_t max_batch_records = 256;
    std::size_t max_expected_heads = 256;
    std::size_t max_batch_bytes = 16U * 1024U * 1024U;
    std::size_t max_retained_bytes = 128U * 1024U * 1024U;
    /// Optional for local-only R1 use; required for qualified reads and durable anchors.
    std::optional<RecordStoreIdentity> identity = std::nullopt;
};

namespace detail {
struct RecordStoreTestAccess;

/// Internal scheduling seam used only by the R1 concurrency qualification.
/// It is not part of the durable-record API or a production execution hook.
enum class RecordStoreAppendPhaseForTest : std::uint8_t {
    BeforeLock,
    WaitingForLock,
    BeforePublication
};
using RecordStoreAppendPhaseHookForTest = void (*)(RecordStoreAppendPhaseForTest);
} // namespace detail

/// \brief Serialized reference implementation: immutable admitted data and atomic local publication.
/// \throws std::invalid_argument In the constructor for an unsupported scope or quota configuration.
/// \throws std::bad_alloc Allocation failures may propagate before publication.
/// \thread_safety Operations on one instance are serialized; concurrent destruction is not supported.
/// \note This proves API semantics against a local state model, not process reopen or persistence.
class InMemoryDurableRecordStore final : public IDurableRecordStore {
public:
    explicit InMemoryDurableRecordStore(RecordStoreOptions);
    ~InMemoryDurableRecordStore() override;
    InMemoryDurableRecordStore(const InMemoryDurableRecordStore&) = delete;
    InMemoryDurableRecordStore& operator=(const InMemoryDurableRecordStore&) = delete;

    [[nodiscard]] RecordHeadResult head(const RecordStreamId&, const RecordReadLimits& = {}) const override;
    [[nodiscard]] RecordMutationStatus append_batch(const RecordBatch&) override;
    [[nodiscard]] RecordCommitResult lookup_commit(
        const RecordBatchId&, const RecordReadLimits& = {}, const RecordFrontier* = nullptr) const override;
    [[nodiscard]] ExactRecordResult read_exact(
        const RecordRef&, const RecordReadLimits& = {}, const RecordFrontier* = nullptr) const override;
    [[nodiscard]] ExactRecordResult read_qualified(
        const QualifiedRecordRef&, const RecordReadLimits& = {}, const RecordFrontier* = nullptr) const override;
    [[nodiscard]] RecordFrontierResult capture_frontier(const RecordReadLimits& = {}) const override;
    [[nodiscard]] RecordFrontierResult resolve_frontier(
        const RecordHistoricalFrontier&, const RecordReadLimits& = {}) const override;
    [[nodiscard]] RecordRangeResult read_range(
        const RecordStreamId&, std::uint64_t first_sequence, const RecordFrontier&,
        const RecordReadLimits& = {}) const override;
    /// Audits one in-memory cut. Does not confer a writer lease or allow effects.
    [[nodiscard]] RecordRecoveryResult recover_journal(const RecordRecoveryRequest&) const;

private:
    friend struct detail::RecordStoreTestAccess;
    void fail_after_preparing_records_for_test(std::size_t);
    void set_append_phase_hook_for_test(
        detail::RecordStoreAppendPhaseHookForTest) noexcept;

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace agent_memory

#endif
