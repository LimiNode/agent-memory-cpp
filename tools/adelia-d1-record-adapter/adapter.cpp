#include "adapter.hpp"

#include <limits>
#include <stdexcept>
#include <utility>

namespace adelia_d1_record_adapter {
namespace {

namespace am = agent_memory;
namespace d1 = adelia::durable;
using adelia::FailureCode;
using adelia::QualifiedDigest;
using adelia::Result;

constexpr std::size_t kMaxName = 256;
constexpr std::size_t kMaxMembers = 256;
constexpr std::size_t kMaxMemberBytes = 2U * 1024U * 1024U;
constexpr std::size_t kMaxBatchPayloadBytes = 16U * 1024U * 1024U;

struct Refusal final { FailureCode code; const char* message; };

template <typename T>
Result<T> fail(FailureCode code, const char* message) {
    return Result<T>::failure({code, message, false});
}

void check_name(const std::string& value) {
    if (value.empty()) throw Refusal{FailureCode::invalid_argument, "empty D1 name"};
    if (value.size() > kMaxName) throw Refusal{FailureCode::schema_mismatch, "name exceeds adapter profile"};
}

std::uint8_t hex_digit(char value) {
    // Called only for a structurally valid lowercase D1 digest.
    return static_cast<std::uint8_t>(value <= '9' ? value - '0' : value - 'a' + 10);
}

void check_profile(const adelia::CanonicalDigestProfile& profile) {
    check_name(profile.canonical_profile_id);
    if (profile.algorithm_id != "sha-256" || profile.algorithm_revision != 1)
        throw Refusal{FailureCode::schema_mismatch, "unsupported D1 digest algorithm"};
}

am::QualifiedRecordDigest to_neutral(const QualifiedDigest& value) {
    if (!value.valid()) throw Refusal{FailureCode::invalid_argument, "invalid D1 digest"};
    check_profile(value.profile);
    am::QualifiedRecordDigest result{{value.profile.canonical_profile_id, value.profile.canonical_profile_revision},
        am::RecordDigestAlgorithm::Sha256V1, {}};
    for (std::size_t i = 0; i < result.bytes.size(); ++i)
        result.bytes[i] = static_cast<std::uint8_t>((hex_digit(value.value_hex[2 * i]) << 4) |
            hex_digit(value.value_hex[2 * i + 1]));
    return result;
}

std::optional<am::QualifiedRecordDigest> to_neutral(const std::optional<QualifiedDigest>& value) {
    return value ? std::optional<am::QualifiedRecordDigest>{to_neutral(*value)} : std::nullopt;
}

QualifiedDigest to_d1(const am::QualifiedRecordDigest& value) {
    check_name(value.profile.name);
    if (!value.profile.revision || value.algorithm != am::RecordDigestAlgorithm::Sha256V1)
        throw Refusal{FailureCode::schema_mismatch, "unsupported neutral digest profile"};
    static constexpr char hex[] = "0123456789abcdef";
    std::string bytes(64, '\0');
    for (std::size_t i = 0; i < value.bytes.size(); ++i) {
        bytes[2 * i] = hex[value.bytes[i] >> 4];
        bytes[2 * i + 1] = hex[value.bytes[i] & 15U];
    }
    return {{value.profile.name, value.profile.revision, "sha-256", 1}, std::move(bytes)};
}

std::optional<QualifiedDigest> to_d1(const std::optional<am::QualifiedRecordDigest>& value) {
    return value ? std::optional<QualifiedDigest>{to_d1(*value)} : std::nullopt;
}

am::RecordBatch to_neutral(const d1::DurableBatch& source, const am::ScopeId& scope) {
    if (source.appends.size() > kMaxMembers || source.expected_heads.size() > kMaxMembers)
        throw Refusal{FailureCode::budget_exceeded, "D1 batch member count exceeds adapter profile"};
    check_name(source.batch_id.value());
    // Bound comparison inputs before D1's general structural checks (including duplicate guards).
    for (const auto& guard : source.expected_heads) check_name(guard.stream_id.value());
    std::size_t payload_bytes = 0;
    for (const auto& member : source.appends) {
        check_name(member.stream_id.value());
        check_profile(member.canonical_profile);
        check_profile(member.qualified_content_digest.profile);
        if (member.canonical_payload.size() > kMaxMemberBytes ||
            member.canonical_payload.size() > kMaxBatchPayloadBytes - payload_bytes)
            throw Refusal{FailureCode::budget_exceeded, "D1 payload exceeds adapter profile"};
        payload_bytes += member.canonical_payload.size();
    }
    if (!source.structurally_valid()) throw Refusal{FailureCode::invalid_argument, "invalid D1 batch"};

    am::RecordBatch converted{{scope, source.batch_id.value()}, {}, {}};
    converted.expected_heads.reserve(source.expected_heads.size());
    converted.appends.reserve(source.appends.size());
    for (const auto& guard : source.expected_heads) {
        if ((guard.next_sequence == 1) == guard.last_digest.has_value())
            throw Refusal{FailureCode::invalid_argument, "inconsistent D1 guard head"};
        converted.expected_heads.push_back(
            {{scope, guard.stream_id.value()}, guard.next_sequence, to_neutral(guard.last_digest)});
    }
    for (const auto& member : source.appends) {
        if (member.stream_sequence == std::numeric_limits<adelia::Sequence>::max())
            throw Refusal{FailureCode::sequence_exhausted, "last D1 sequence is reserved by the adapter profile"};
        auto digest = to_neutral(member.qualified_content_digest);
        auto predecessor = to_neutral(member.storage_predecessor);
        const auto* begin = reinterpret_cast<const std::uint8_t*>(member.canonical_payload.data());
        converted.appends.push_back({{{scope, member.stream_id.value()}, member.stream_sequence},
            std::move(digest), am::ByteBuffer(begin, begin + member.canonical_payload.size()),
            std::move(predecessor)});
    }
    return converted;
}

template <typename T>
Result<T> read_refusal(am::RecordReadStatus status) {
    using S = am::RecordReadStatus;
    switch (status) {
        case S::BudgetExhausted:
            return fail<T>(FailureCode::budget_exceeded, "neutral read budget exhausted");
        case S::UnsupportedDigest: case S::ForeignStore: case S::IncompatibleProfile:
            return fail<T>(FailureCode::schema_mismatch, "incompatible neutral history");
        case S::InvalidRequest: case S::InvalidFrontier:
            return fail<T>(FailureCode::invalid_argument, "invalid neutral read request");
        case S::Corrupt:
            return fail<T>(FailureCode::validation_failed, "corrupt neutral history");
        default:
            return fail<T>(FailureCode::backend_unavailable, "no verified neutral read result");
    }
}

bool verified_position(const am::ExactRecordResult& result, const am::RecordRef& expected) {
    using S = am::RecordReadStatus;
    return (result.status == S::Found && result.record && result.record->envelope.ref == expected) ||
        (result.status == S::NotFound && !result.record);
}

bool matches(const am::RecordStreamHead& a, const am::RecordStreamHead& b) {
    return a.stream == b.stream && a.next_sequence == b.next_sequence && a.last_digest == b.last_digest;
}

bool matches(const am::RecordEnvelope& a, const am::RecordEnvelope& b) {
    return a.ref == b.ref && a.content_digest == b.content_digest && a.predecessor == b.predecessor &&
        a.canonical_payload == b.canonical_payload;
}

} // namespace

Adapter::Adapter(am::IDurableRecordStore& store, am::ScopeId scope, am::RecordStoreIdentity identity,
                 am::RecordReadLimits limits)
    : m_store(store), m_scope(std::move(scope)), m_identity(std::move(identity)), m_limits(limits) {
    if (m_scope.value().empty() || m_scope.value().size() > kMaxName ||
        !am::is_valid_record_store_identity(m_identity))
        throw std::invalid_argument("invalid adapter scope or store identity");
}

Result<d1::DurableStreamHead> Adapter::head(const d1::DurableStreamId& stream) const try {
    check_name(stream.value());
    const am::RecordStreamId id{m_scope, stream.value()};
    const am::RecordRef probe{id, 1};
    const auto verified = m_store.read_qualified({m_identity, probe}, m_limits);
    if (!verified_position(verified, probe))
        return read_refusal<d1::DurableStreamHead>(verified.status);
    const auto result = m_store.head(id, m_limits);
    if (result.status != am::RecordReadStatus::Found)
        return read_refusal<d1::DurableStreamHead>(result.status);
    if (!result.head || !(result.head->stream == id) || !result.head->next_sequence ||
        ((result.head->next_sequence == 1) == result.head->last_digest.has_value()))
        return fail<d1::DurableStreamHead>(FailureCode::validation_failed, "invalid neutral stream head");
    return Result<d1::DurableStreamHead>::success(
        {stream, result.head->next_sequence, to_d1(result.head->last_digest)});
} catch (const Refusal& failure) {
    return fail<d1::DurableStreamHead>(failure.code, failure.message);
}

Result<d1::ReadResult> Adapter::read(const d1::ReadRequest& request) const try {
    check_name(request.stream_id.value());
    using R = Result<d1::ReadResult>;
    using S = am::RecordReadStatus;
    using D = d1::StorageReadStatus;
    if (!request.valid()) return fail<d1::ReadResult>(FailureCode::invalid_argument, "invalid D1 read request");
    const am::RecordRef ref{{m_scope, request.stream_id.value()}, request.stream_sequence};
    const auto result = m_store.read_qualified({m_identity, ref}, m_limits);
    switch (result.status) {
        case S::NotFound:
            return result.record ? R::success({D::Corrupt, {}, "inconsistent neutral absence evidence"}) :
                                   R::success({D::Empty, {}, {}});
        case S::Unavailable: return R::success({D::Unavailable, {}, "neutral store unavailable"});
        case S::Corrupt: return R::success({D::Corrupt, {}, "corrupt neutral history"});
        case S::Found: break;
        default: return read_refusal<d1::ReadResult>(result.status);
    }
    if (!result.record || !(result.record->envelope.ref == ref) ||
        !(result.record->membership.batch.scope == m_scope) ||
        result.record->membership.record_index >= result.record->membership.record_count)
        return R::success({D::Corrupt, {}, "invalid neutral member evidence"});
    const auto& item = *result.record;
    check_name(item.membership.batch.name);
    if (item.envelope.canonical_payload.size() > kMaxMemberBytes || item.membership.record_count > kMaxMembers)
        return fail<d1::ReadResult>(FailureCode::schema_mismatch, "record exceeds adapter profile");
    auto digest = to_d1(item.envelope.content_digest);
    std::string payload;
    if (!item.envelope.canonical_payload.empty()) {
        payload.assign(reinterpret_cast<const char*>(item.envelope.canonical_payload.data()),
                       item.envelope.canonical_payload.size());
    }
    return R::success({D::Found,
        d1::DurableRecordEnvelope{request.stream_id, request.stream_sequence, digest.profile,
            std::move(digest), std::move(payload), to_d1(item.envelope.predecessor)}, {},
        d1::DurableBatchMembership{d1::DurableBatchId{item.membership.batch.name},
            item.membership.record_index, item.membership.record_count}});
} catch (const Refusal& failure) {
    return fail<d1::ReadResult>(failure.code, failure.message);
}

Result<d1::MutationReceipt> Adapter::append(const d1::DurableBatch& proposal) try {
    using S = am::RecordMutationStatus;
    using R = Result<d1::MutationReceipt>;
    using T = d1::MutationReceipt;
    if (m_requires_reconciliation)
        return fail<T>(FailureCode::backend_unavailable, "adapter frozen after unknown publication");
    auto batch = to_neutral(proposal, m_scope);
    // Necessary complete-evidence output bounds are knowable before publication.
    // Future backend/history work is not: it can still refuse reconciliation.
    const auto preflight = am::preflight_record_reconciliation(batch, m_limits);
    if (preflight != am::RecordReadStatus::Found) return read_refusal<T>(preflight);
    const am::RecordRef probe{batch.appends.front().ref.stream, 1};
    const auto verified = m_store.read_qualified({m_identity, probe}, m_limits);
    if (!verified_position(verified, probe))
        return read_refusal<T>(verified.status);
    T receipt{d1::MutationStatus::Committed, proposal.batch_id, {}};
    S status;
    try {
        status = m_store.append_batch(batch);
    } catch (...) {
        m_requires_reconciliation = true;
        return fail<T>(FailureCode::backend_unavailable, "unknown publication outcome; reconcile retained proposal");
    }
    switch (status) {
        case S::Committed: return R::success(std::move(receipt));
        case S::Conflict:
            receipt.status = d1::MutationStatus::Conflict;
            return R::success(std::move(receipt));
        case S::InvalidRequest: return fail<T>(FailureCode::invalid_argument, "invalid neutral batch");
        case S::IntegrityMismatch: return fail<T>(FailureCode::validation_failed, "neutral batch failed integrity validation");
        case S::UnsupportedDigest: case S::IncompatibleProfile:
            return fail<T>(FailureCode::schema_mismatch, "incompatible neutral digest or store profile");
        case S::ResourceLimit: return fail<T>(FailureCode::budget_exceeded, "neutral batch or journal budget exhausted");
        case S::Unavailable: return fail<T>(FailureCode::backend_unavailable, "neutral store unavailable");
        case S::Indeterminate:
            m_requires_reconciliation = true;
            return fail<T>(FailureCode::backend_unavailable, "unknown publication outcome; reconcile retained proposal");
    }
    m_requires_reconciliation = true;
    return fail<T>(FailureCode::internal_error, "unexpected neutral mutation result");
} catch (const Refusal& failure) {
    return fail<d1::MutationReceipt>(failure.code, failure.message);
}

Reconciliation Adapter::reconcile(const d1::DurableBatch& proposal) const try {
    using R = Reconciliation;
    using S = am::RecordReadStatus;
    const auto expected = to_neutral(proposal, m_scope);
    auto remaining = m_limits;
    const auto charge = [&remaining](const auto& result) -> std::optional<R> {
        if (result.status == S::BudgetExhausted) return R::BudgetExhausted;
        if (!am::consume_record_read_usage(remaining, result.usage)) return R::EvidenceUnavailable;
        return std::nullopt;
    };
    const auto captured = m_store.capture_frontier(remaining);
    if (const auto refusal = charge(captured)) return *refusal;
    if (captured.status != S::Found || !captured.frontier) return R::EvidenceUnavailable;
    const auto* pin = &*captured.frontier;
    // A qualified read, even when absent, checks identity before an absence verdict.
    const auto first = m_store.read_qualified({m_identity, expected.appends.front().ref}, remaining, pin);
    if (const auto refusal = charge(first)) return *refusal;
    if (!verified_position(first, expected.appends.front().ref)) return R::EvidenceUnavailable;
    const auto found = m_store.lookup_commit(expected.id, remaining, pin);
    if (const auto refusal = charge(found)) return *refusal;
    if (found.status == S::NotFound) {
        // Do not accept absence with unreadable or contradictory member evidence.
        if (found.commit || (first.record && first.record->membership.batch == expected.id))
            return R::EvidenceUnavailable;
        for (std::size_t i = 1; i < expected.appends.size(); ++i) {
            const auto& ref = expected.appends[i].ref;
            const auto member = m_store.read_qualified({m_identity, ref}, remaining, pin);
            if (const auto refusal = charge(member)) return *refusal;
            if (!verified_position(member, ref) || (member.record && member.record->membership.batch == expected.id))
                return R::EvidenceUnavailable;
        }
        return R::OriginalAbsent;
    }
    if (found.status != S::Found || !found.commit || !(found.commit->batch == expected.id))
        return R::EvidenceUnavailable;
    const auto& receipt = *found.commit;
    if (receipt.expected_heads.size() != expected.expected_heads.size() ||
        receipt.ordered_records.size() != expected.appends.size()) return R::DifferentProposal;
    for (std::size_t i = 0; i < receipt.expected_heads.size(); ++i) {
        if (!matches(receipt.expected_heads[i], expected.expected_heads[i])) return R::DifferentProposal;
    }
    for (std::size_t i = 0; i < receipt.ordered_records.size(); ++i) {
        if (!(receipt.ordered_records[i] == expected.appends[i].ref)) return R::DifferentProposal;
    }
    const auto compare = [&expected](const am::ExactRecordResult& item, std::size_t i) -> std::optional<R> {
        if (item.status != S::Found || !item.record || !(item.record->membership.batch == expected.id) ||
            item.record->membership.record_index != i ||
            item.record->membership.record_count != expected.appends.size()) return R::EvidenceUnavailable;
        if (!matches(item.record->envelope, expected.appends[i])) return R::DifferentProposal;
        return std::nullopt;
    };
    if (const auto mismatch = compare(first, 0)) return *mismatch;
    for (std::size_t i = 1; i < receipt.ordered_records.size(); ++i) {
        const auto member = m_store.read_qualified({m_identity, receipt.ordered_records[i]}, remaining, pin);
        if (const auto refusal = charge(member)) return *refusal;
        if (const auto mismatch = compare(member, i)) return *mismatch;
    }
    return R::OriginalCommitted;
} catch (const Refusal& failure) {
    if (failure.code == FailureCode::budget_exceeded) return Reconciliation::BudgetExhausted;
    return Reconciliation::EvidenceUnavailable;
}

} // namespace adelia_d1_record_adapter
