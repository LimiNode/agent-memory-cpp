#include "DurableRecordStore.hpp"
#include "DurableRecordRecoveryInternal.hpp"

#include "RecordLogicalCharge.hpp"

#include <agent_memory/domain/Sha256.hpp>

#include <algorithm>
#include <limits>
#include <map>
#include <mutex>
#include <new>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace agent_memory {
namespace {

constexpr std::size_t kMaxIdentityBytes = 256;
constexpr std::size_t kMaxCount = 1U << 20;
constexpr std::size_t kMaxBytes = 512U * 1024U * 1024U;
constexpr auto kMaxOrdinal = (std::numeric_limits<std::uint64_t>::max)();

struct ByteNameLess final {
    using is_transparent = void;
    bool operator()(std::string_view left, std::string_view right) const noexcept {
        return left.compare(right) < 0;
    }
};

bool valid_name(const std::string& value) noexcept {
    return !value.empty() && value.size() <= kMaxIdentityBytes;
}

bool valid_profile(const RecordPayloadProfile& profile) noexcept {
    return valid_name(profile.name) && profile.revision != 0;
}

bool valid_optional_digest(const std::optional<QualifiedRecordDigest>& digest) noexcept {
    return !digest || valid_profile(digest->profile);
}

bool is_supported(const std::optional<QualifiedRecordDigest>& digest) noexcept {
    return !digest || digest->algorithm == RecordDigestAlgorithm::Sha256V1;
}

std::array<std::uint8_t, 32> payload_hash(ByteView payload) noexcept {
    if(payload.size == 0) return sha256({});
    // Borrow through the existing byte-safe hashing primitive; no text interpretation or copy.
    return sha256({reinterpret_cast<const char*>(payload.data), payload.size});
}

using record_logical_charge::checked_add;
using record_logical_charge::record_charge;

bool valid_read_limits(const RecordReadLimits& limits) noexcept {
    return limits.max_items <= kMaxCount && limits.max_output_bytes <= kMaxBytes &&
        limits.max_work_items <= kMaxCount && limits.max_work_bytes <= kMaxBytes;
}

constexpr std::size_t kFrontierWorkCharge = sizeof(std::uint64_t);

} // namespace

bool consume_record_read_usage(RecordReadLimits& remaining,
    const std::optional<RecordReadUsage>& usage) noexcept {
    if(!usage || usage->output_items > remaining.max_items ||
        usage->output_bytes > remaining.max_output_bytes || usage->work_items > remaining.max_work_items ||
        usage->work_bytes > remaining.max_work_bytes) return false;
    remaining.max_items -= usage->output_items;
    remaining.max_output_bytes -= usage->output_bytes;
    remaining.max_work_items -= usage->work_items;
    remaining.max_work_bytes -= usage->work_bytes;
    return true;
}

RecordReadStatus preflight_record_reconciliation(const RecordBatch& batch,
    const RecordReadLimits& limits) noexcept {
    if(!valid_read_limits(limits) || !valid_name(batch.id.scope.value()) || !valid_name(batch.id.name) ||
        batch.appends.empty() || batch.appends.size() > kMaxCount ||
        batch.expected_heads.empty() || batch.expected_heads.size() > kMaxCount)
        return RecordReadStatus::InvalidRequest;
    record_logical_charge::Admission charge{record_logical_charge::receipt_base_charge(batch.id)};
    for(const auto& guard : batch.expected_heads) {
        if(!(guard.stream.scope == batch.id.scope) || !valid_name(guard.stream.name) ||
            !valid_optional_digest(guard.last_digest)) return RecordReadStatus::InvalidRequest;
        if(!record_logical_charge::add_expected_head(charge, guard, kMaxBytes))
            return RecordReadStatus::BudgetExhausted;
    }
    for(const auto& record : batch.appends) {
        if(!(record.ref.stream.scope == batch.id.scope) || !valid_name(record.ref.stream.name) ||
            !valid_profile(record.content_digest.profile) || !valid_optional_digest(record.predecessor) ||
            record.canonical_payload.size() > kMaxBytes) return RecordReadStatus::InvalidRequest;
        if(!record_logical_charge::add_record(charge, record, batch.id, kMaxBytes))
            return RecordReadStatus::BudgetExhausted;
    }
    auto output = kFrontierWorkCharge;
    if(1 + batch.expected_heads.size() + 2 * batch.appends.size() > limits.max_items ||
        !checked_add(output, charge.receipt, limits.max_output_bytes) ||
        !checked_add(output, charge.envelopes, limits.max_output_bytes) ||
        limits.max_work_items < 2 + batch.appends.size() || !limits.max_work_bytes)
        return RecordReadStatus::BudgetExhausted;
    return RecordReadStatus::Found;
}

bool operator==(const RecordStreamId& a, const RecordStreamId& b) noexcept {
    return a.scope.value() == b.scope.value() && a.name == b.name;
}
bool operator==(const RecordBatchId& a, const RecordBatchId& b) noexcept {
    return a.scope.value() == b.scope.value() && a.name == b.name;
}
bool operator==(const RecordRef& a, const RecordRef& b) noexcept {
    return a.stream == b.stream && a.sequence == b.sequence;
}
bool is_valid_record_store_identity(const RecordStoreIdentity& identity) noexcept {
    return is_valid_external_object_ref(identity.logical_store) &&
        std::any_of(identity.incarnation.begin(), identity.incarnation.end(),
            [](std::uint8_t octet) { return octet != 0; });
}
bool operator==(const RecordStoreIdentity& a, const RecordStoreIdentity& b) {
    return a.incarnation == b.incarnation && a.logical_store == b.logical_store;
}
bool operator==(const QualifiedRecordRef& a, const QualifiedRecordRef& b) {
    return a.store == b.store && a.local == b.local;
}
bool operator==(const RecordHistoricalFrontier& a, const RecordHistoricalFrontier& b) {
    return a.store == b.store && a.batch == b.batch && a.publication_ordinal == b.publication_ordinal;
}
bool operator==(const RecordPayloadProfile& a, const RecordPayloadProfile& b) noexcept {
    return a.name == b.name && a.revision == b.revision;
}
bool operator==(const QualifiedRecordDigest& a, const QualifiedRecordDigest& b) noexcept {
    return a.profile == b.profile && a.algorithm == b.algorithm && a.bytes == b.bytes;
}

namespace detail {

RecordRecoveryStatus recover_status(RecordReadStatus status) noexcept {
    switch(status) {
    case RecordReadStatus::BudgetExhausted: return RecordRecoveryStatus::BudgetExhausted;
    case RecordReadStatus::Corrupt: return RecordRecoveryStatus::Corrupt;
    case RecordReadStatus::IncompatibleProfile: return RecordRecoveryStatus::IncompatibleProfile;
    case RecordReadStatus::UnsupportedDigest: return RecordRecoveryStatus::UnsupportedDigest;
    case RecordReadStatus::ForeignStore: return RecordRecoveryStatus::ForeignStore;
    case RecordReadStatus::InvalidRequest: return RecordRecoveryStatus::InvalidRequest;
    case RecordReadStatus::Unavailable: return RecordRecoveryStatus::Unavailable;
    default: return RecordRecoveryStatus::Incomplete;
    }
}

RecordRecoveryAudit::RecordRecoveryAudit(const RecordRecoveryRequest& request, const ScopeId& scope)
    : m_request(request) {
    if(!is_valid_record_store_identity(request.store) || request.allowed_streams.size() > 1024 ||
        request.max_records > kMaxCount || request.max_batches > kMaxCount ||
        request.max_work_items > kMaxCount || request.max_work_bytes > kMaxBytes)
        throw RecordRecoveryFailure{RecordRecoveryStatus::InvalidRequest};
    m_heads.reserve(request.allowed_streams.size());
    m_last_guard_ordinal.resize(request.allowed_streams.size());
    for(const auto& id : request.allowed_streams) {
        if(id.scope.value() != scope.value() || !valid_name(id.name) ||
            !m_stream_positions.emplace(id.name, m_heads.size()).second)
            throw RecordRecoveryFailure{RecordRecoveryStatus::InvalidRequest};
        m_heads.push_back({id, 1, std::nullopt});
    }
}

std::size_t RecordRecoveryAudit::stream_position(const RecordStreamId& stream) const {
    const auto position = m_stream_positions.find(stream.name);
    if(position == m_stream_positions.end() || !(m_heads[position->second].stream == stream))
        throw RecordRecoveryFailure{RecordRecoveryStatus::UnexpectedStream};
    return position->second;
}

void RecordRecoveryAudit::begin_commit(const RecordCommit& commit) {
    if(m_current || commit.publication_ordinal != m_batches + 1U || commit.ordered_records.empty())
        throw RecordRecoveryFailure{RecordRecoveryStatus::Corrupt};
    if(m_batches == m_request.max_batches || commit.ordered_records.size() > m_request.max_records - m_records)
        throw RecordRecoveryFailure{RecordRecoveryStatus::BudgetExhausted};
    for(const auto& guard : commit.expected_heads) {
        const auto position = stream_position(guard.stream);
        const auto& head = m_heads[position];
        if(m_last_guard_ordinal[position] == commit.publication_ordinal || head.next_sequence != guard.next_sequence ||
            !(head.last_digest == guard.last_digest))
            throw RecordRecoveryFailure{RecordRecoveryStatus::Corrupt};
        m_last_guard_ordinal[position] = commit.publication_ordinal;
    }
    m_current = &commit;
    m_member_index = 0;
}

void RecordRecoveryAudit::accept_member(const StoredRecord& record) {
    const auto& member = record.membership;
    const auto& envelope = record.envelope;
    const auto position = stream_position(envelope.ref.stream);
    auto& head = m_heads[position];
    if(!m_current || m_member_index >= m_current->ordered_records.size() ||
        !(envelope.ref == m_current->ordered_records[m_member_index]) || !(member.batch == m_current->batch) ||
        member.record_index != m_member_index || member.record_count != m_current->ordered_records.size() ||
        m_last_guard_ordinal[position] != m_current->publication_ordinal || envelope.ref.sequence != head.next_sequence ||
        envelope.ref.sequence == kMaxOrdinal || !(envelope.predecessor == head.last_digest))
        throw RecordRecoveryFailure{RecordRecoveryStatus::Corrupt};
    if(head.next_sequence == 1) ++m_nonempty_heads;
    ++head.next_sequence;
    head.last_digest = envelope.content_digest;
    ++m_member_index;
    ++m_records;
}

void RecordRecoveryAudit::finish_commit() {
    if(!m_current || m_member_index != m_current->ordered_records.size())
        throw RecordRecoveryFailure{RecordRecoveryStatus::Corrupt};
    ++m_batches;
    m_last = m_current;
    m_current = nullptr;
}

void RecordRecoveryAudit::check_head(const RecordStreamHead& observed) const {
    const auto& verified = m_heads[stream_position(observed.stream)];
    if(observed.next_sequence != verified.next_sequence || !(observed.last_digest == verified.last_digest))
        throw RecordRecoveryFailure{RecordRecoveryStatus::Corrupt};
}

void RecordRecoveryAudit::check_coverage(std::uint64_t frontier, std::size_t physical_records,
                                         std::size_t physical_nonempty_heads) const {
    if(m_current || m_batches != frontier || m_records != physical_records || m_nonempty_heads != physical_nonempty_heads)
        throw RecordRecoveryFailure{RecordRecoveryStatus::Corrupt};
}

VerifiedRecordRecovery RecordRecoveryAudit::finish(RecordFrontier frontier) && {
    auto anchor = m_last ? std::optional<RecordHistoricalFrontier>(
        RecordHistoricalFrontier{m_request.store, m_last->batch, m_last->publication_ordinal}) : std::nullopt;
    return {m_request.store, std::move(frontier), std::move(anchor), std::move(m_heads), m_records, m_batches};
}

} // namespace detail

QualifiedRecordDigest digest_record_payload(RecordPayloadProfile profile, ByteView payload) {
    if(!valid_profile(profile) || (payload.size != 0 && !payload.data) || payload.size > kMaxBytes) {
        throw std::invalid_argument("invalid record payload digest input");
    }
    return {std::move(profile), RecordDigestAlgorithm::Sha256V1, payload_hash(payload)};
}

IDurableRecordStore::~IDurableRecordStore() = default;

RecordFrontier IDurableRecordStore::make_frontier(
    std::shared_ptr<const void> identity, std::uint64_t ordinal) noexcept {
    RecordFrontier result;
    result.m_identity = std::move(identity);
    result.m_ordinal = ordinal;
    return result;
}

std::optional<std::uint64_t> IDurableRecordStore::match_frontier(
    const RecordFrontier& frontier, const std::shared_ptr<const void>& identity) noexcept {
    if(!identity || frontier.m_identity != identity) return std::nullopt;
    return frontier.m_ordinal;
}

struct InMemoryDurableRecordStore::Impl final {
    struct PublishedRecord final {
        StoredRecord record;
        std::uint64_t ordinal;
        std::size_t charge;
    };
    struct PublishedCommit final {
        RecordCommit commit;
        std::size_t charge;
    };
    using Stream = std::map<std::uint64_t, PublishedRecord>;
    using Streams = std::map<std::string, Stream, ByteNameLess>;
    using Commits = std::map<std::string, PublishedCommit, ByteNameLess>;

    explicit Impl(RecordStoreOptions options) : m_options(std::move(options)) {}

    template <typename Id>
    bool accepts_id(const Id& id) const noexcept {
        return id.scope.value() == m_options.scope.value() && valid_name(id.name);
    }

    RecordReadStatus check_identity(const RecordStoreIdentity& identity) const {
        if(!is_valid_record_store_identity(identity)) return RecordReadStatus::InvalidRequest;
        if(!m_options.identity) return RecordReadStatus::IncompatibleProfile;
        return *m_options.identity == identity ? RecordReadStatus::Found : RecordReadStatus::ForeignStore;
    }

    const Stream* find_stream(std::string_view name) const {
        const auto found = m_streams.find(name);
        return found == m_streams.end() ? nullptr : &found->second;
    }

    RecordStoreOptions m_options;
    std::shared_ptr<const void> m_identity = std::make_shared<const bool>(true);
    mutable std::mutex m_mutex;
    Streams m_streams;
    Commits m_commits;
    std::uint64_t m_ordinal = 0;
    std::size_t m_record_count = 0;
    std::size_t m_retained_charge = 0;
    std::optional<std::size_t> m_fail_after_prepare;
    detail::RecordStoreAppendPhaseHookForTest m_append_phase_hook = nullptr;
};

InMemoryDurableRecordStore::InMemoryDurableRecordStore(RecordStoreOptions options) {
    if(!valid_name(options.scope.value()) || options.max_streams > kMaxCount ||
        options.max_records > kMaxCount || options.max_commits > kMaxCount ||
        options.max_batch_records > kMaxCount || options.max_expected_heads > kMaxCount ||
        options.max_record_bytes > kMaxBytes || options.max_batch_bytes > kMaxBytes ||
        options.max_retained_bytes > kMaxBytes ||
        (options.identity && !is_valid_record_store_identity(*options.identity))) {
        throw std::invalid_argument("invalid record store scope or quota");
    }
    m_impl = std::make_unique<Impl>(std::move(options));
}

InMemoryDurableRecordStore::~InMemoryDurableRecordStore() = default;

RecordRecoveryResult InMemoryDurableRecordStore::recover_journal(const RecordRecoveryRequest& request) const {
    using Status = RecordRecoveryStatus;
    try {
        detail::RecordRecoveryAudit audit(request, m_impl->m_options.scope);
        const auto identity = m_impl->check_identity(request.store);
        if(identity != RecordReadStatus::Found) return {detail::recover_status(identity), std::nullopt};
        std::lock_guard<std::mutex> lock(m_impl->m_mutex);
        auto items = request.max_work_items;
        auto bytes = request.max_work_bytes;
        const auto charge = [&](std::size_t amount) {
            if(!items || amount > bytes) throw detail::RecordRecoveryFailure{Status::BudgetExhausted};
            --items;
            bytes -= amount;
        };
        charge(sizeof(m_impl->m_ordinal));
        if(m_impl->m_commits.size() > request.max_batches || m_impl->m_record_count > request.max_records ||
            m_impl->m_commits.size() > items)
            return {Status::BudgetExhausted, std::nullopt};
        std::vector<const RecordCommit*> ordered(m_impl->m_commits.size(), nullptr);
        for(const auto& item : m_impl->m_commits) {
            const auto& commit = item.second.commit;
            charge(item.second.charge);
            const auto ordinal = commit.publication_ordinal;
            if(!ordinal || ordinal > ordered.size() || ordered[ordinal - 1U])
                return {Status::Corrupt, std::nullopt};
            ordered[ordinal - 1U] = &commit;
        }
        for(const auto* commit : ordered) {
            audit.begin_commit(*commit);
            for(const auto& ref : commit->ordered_records) {
                const auto* stream = m_impl->find_stream(ref.stream.name);
                if(!stream) return {Status::Corrupt, std::nullopt};
                const auto member = stream->find(ref.sequence);
                if(member == stream->end() || member->second.ordinal != commit->publication_ordinal)
                    return {Status::Corrupt, std::nullopt};
                charge(member->second.charge);
                // R1 has immutable in-memory rows already digest-checked at admission.
                audit.accept_member(member->second.record);
            }
            audit.finish_commit();
        }
        std::size_t records = 0;
        for(const auto& item : m_impl->m_streams) {
            const auto& tail = item.second.rbegin()->second.record.envelope;
            const RecordStreamHead current{tail.ref.stream, tail.ref.sequence + 1U, tail.content_digest};
            charge(record_logical_charge::head_charge(current));
            records += item.second.size();
            audit.check_head(current);
        }
        audit.check_coverage(m_impl->m_ordinal, records, m_impl->m_streams.size());
        return {Status::Complete,
            std::move(audit).finish(make_frontier(m_impl->m_identity, m_impl->m_ordinal))};
    } catch(const detail::RecordRecoveryFailure& failure) {
        return {failure.status, std::nullopt};
    } catch(const std::bad_alloc&) {
        return {Status::BudgetExhausted, std::nullopt};
    }
}

RecordHeadResult InMemoryDurableRecordStore::head(const RecordStreamId& id,
    const RecordReadLimits& limits) const {
    if(!m_impl->accepts_id(id) || !valid_read_limits(limits)) {
        return {RecordReadStatus::InvalidRequest, std::nullopt};
    }
    if(!limits.max_items || !limits.max_output_bytes || !limits.max_work_items || !limits.max_work_bytes) {
        return {RecordReadStatus::BudgetExhausted, std::nullopt};
    }
    std::lock_guard<std::mutex> lock(m_impl->m_mutex);
    const auto* stream = m_impl->find_stream(id.name);
    const auto* tail = stream ? &stream->rbegin()->second.record.envelope : nullptr;
    const auto charge = record_logical_charge::head_charge(id, tail ? &tail->content_digest : nullptr);
    if(charge > limits.max_work_bytes || charge > limits.max_output_bytes) {
        return {RecordReadStatus::BudgetExhausted, std::nullopt};
    }
    if(!tail) return {RecordReadStatus::Found, RecordStreamHead{id, 1, std::nullopt}};
    return {RecordReadStatus::Found, RecordStreamHead{id, tail->ref.sequence + 1, tail->content_digest}};
}

RecordMutationStatus InMemoryDurableRecordStore::append_batch(const RecordBatch& batch) {
    const auto hook = m_impl->m_append_phase_hook;
    std::unique_lock<std::mutex> lock(m_impl->m_mutex, std::defer_lock);
    if(hook) {
        hook(detail::RecordStoreAppendPhaseForTest::BeforeLock);
        if(!lock.try_lock()) {
            hook(detail::RecordStoreAppendPhaseForTest::WaitingForLock);
            lock.lock();
        }
    } else {
        lock.lock();
    }
    const auto& opt = m_impl->m_options;
    const auto batch_count = batch.appends.size();
    if(!m_impl->accepts_id(batch.id) || !batch_count || batch.expected_heads.empty()) {
        return RecordMutationStatus::InvalidRequest;
    }
    if(batch_count > opt.max_batch_records || batch.expected_heads.size() > opt.max_expected_heads) {
        return RecordMutationStatus::ResourceLimit;
    }

    struct PendingHead final {
        const ExpectedRecordHead* expected;
        std::uint64_t next;
        const QualifiedRecordDigest* last;
        bool is_written = false;
    };
    std::map<std::string_view, PendingHead, ByteNameLess> proposed;
    record_logical_charge::Admission logical_charge{record_logical_charge::receipt_base_charge(batch.id)};
    if(logical_charge.receipt > opt.max_batch_bytes) {
        return RecordMutationStatus::ResourceLimit;
    }
    for(const auto& expected : batch.expected_heads) {
        if(!m_impl->accepts_id(expected.stream) || !expected.next_sequence ||
            !valid_optional_digest(expected.last_digest)) {
            return RecordMutationStatus::InvalidRequest;
        }
        if(!record_logical_charge::add_expected_head(logical_charge, expected, opt.max_batch_bytes)) {
            return RecordMutationStatus::ResourceLimit;
        }
        const auto* last = expected.last_digest ? &*expected.last_digest : nullptr;
        if(!proposed.emplace(expected.stream.name, PendingHead{&expected, expected.next_sequence, last}).second) {
            return RecordMutationStatus::InvalidRequest;
        }
    }
    for(const auto& record : batch.appends) {
        if(!m_impl->accepts_id(record.ref.stream) || !record.ref.sequence ||
            !valid_profile(record.content_digest.profile) || !valid_optional_digest(record.predecessor) ||
            proposed.find(record.ref.stream.name) == proposed.end()) {
            return RecordMutationStatus::InvalidRequest;
        }
        if(record.ref.sequence == kMaxOrdinal || record.canonical_payload.size() > opt.max_record_bytes ||
            !record_logical_charge::add_record(logical_charge, record, batch.id, opt.max_batch_bytes)) {
            return RecordMutationStatus::ResourceLimit;
        }
    }
    std::size_t batch_bytes = 0;
    if(!record_logical_charge::total_without_new_streams(logical_charge, batch.id, opt.max_batch_bytes,
            batch_bytes)) {
        return RecordMutationStatus::ResourceLimit;
    }
    if(m_impl->m_commits.find(batch.id.name) != m_impl->m_commits.end()) return RecordMutationStatus::Conflict;

    // Compare every expected head against one synchronized, immutable admitted state.
    for(const auto& item : proposed) {
        const auto& pending = item.second;
        if(!is_supported(pending.expected->last_digest)) return RecordMutationStatus::UnsupportedDigest;
        const auto* stream = m_impl->find_stream(item.first);
        const auto* tail = stream ? &stream->rbegin()->second.record.envelope : nullptr;
        if((tail ? tail->ref.sequence + 1 : 1) != pending.next ||
            static_cast<bool>(tail) != static_cast<bool>(pending.last) ||
            (tail && !(tail->content_digest == *pending.last))) {
            return RecordMutationStatus::Conflict;
        }
    }

    std::size_t new_streams = 0;
    for(const auto& record : batch.appends) {
        auto& pending = proposed.find(record.ref.stream.name)->second;
        if(record.content_digest.algorithm != RecordDigestAlgorithm::Sha256V1 ||
            !is_supported(record.predecessor)) {
            return RecordMutationStatus::UnsupportedDigest;
        }
        if(pending.next == kMaxOrdinal) return RecordMutationStatus::ResourceLimit;
        if(record.ref.sequence != pending.next ||
            static_cast<bool>(pending.last) != record.predecessor.has_value() ||
            (pending.last && !(*pending.last == *record.predecessor)) ||
            payload_hash({record.canonical_payload.data(), record.canonical_payload.size()}) !=
                record.content_digest.bytes) {
            return RecordMutationStatus::IntegrityMismatch;
        }
        if(!pending.is_written) {
            if(pending.next == 1) {
                ++new_streams;
                if(!record_logical_charge::add_new_stream(batch_bytes, record.ref.stream, opt.max_batch_bytes)) {
                    return RecordMutationStatus::ResourceLimit;
                }
            }
            pending.is_written = true;
        }
        ++pending.next;
        pending.last = &record.content_digest;
    }

    auto retained_bytes = m_impl->m_retained_charge;
    if(new_streams > opt.max_streams - m_impl->m_streams.size() ||
        batch_count > opt.max_records - m_impl->m_record_count ||
        m_impl->m_commits.size() >= opt.max_commits || m_impl->m_ordinal == kMaxOrdinal ||
        !checked_add(retained_bytes, batch_bytes, opt.max_retained_bytes)) {
        return RecordMutationStatus::ResourceLimit;
    }

    // Prepare distinct map nodes and all owning return evidence before changing live state.
    // Equal default allocators and non-throwing comparators permit node transfers without allocation.
    const auto ordinal = m_impl->m_ordinal + 1;
    Impl::Streams prepared_streams;
    Impl::Commits prepared_commits;
    const auto fail_if_requested = [&](std::size_t point) {
        if(m_impl->m_fail_after_prepare == point) {
            m_impl->m_fail_after_prepare.reset();
            throw std::bad_alloc();
        }
    };
    fail_if_requested(0);
    RecordCommit receipt{batch.id, batch.expected_heads, {}, ordinal};
    receipt.ordered_records.reserve(batch_count);
    for(std::size_t index = 0; index < batch_count; ++index) {
        const auto& record = batch.appends[index];
        receipt.ordered_records.push_back(record.ref);
        prepared_streams[record.ref.stream.name].emplace(record.ref.sequence, Impl::PublishedRecord{
            {record, {batch.id, index, batch_count}}, ordinal, record_charge(record, batch.id)});
        fail_if_requested(index + 1);
    }
    prepared_commits.emplace(batch.id.name, Impl::PublishedCommit{std::move(receipt), logical_charge.receipt});
    fail_if_requested(batch_count + 1);

    if(hook) {
        hook(detail::RecordStoreAppendPhaseForTest::BeforePublication);
    }

    m_impl->m_streams.merge(prepared_streams);
    for(auto& stream : prepared_streams) {
        m_impl->m_streams.find(stream.first)->second.merge(stream.second);
    }
    m_impl->m_commits.merge(prepared_commits);
    m_impl->m_retained_charge = retained_bytes;
    m_impl->m_record_count += batch_count;
    m_impl->m_ordinal = ordinal;
    return RecordMutationStatus::Committed;
}

void InMemoryDurableRecordStore::fail_after_preparing_records_for_test(std::size_t count) {
    std::lock_guard<std::mutex> lock(m_impl->m_mutex);
    m_impl->m_fail_after_prepare = count;
}

void InMemoryDurableRecordStore::set_append_phase_hook_for_test(
    const detail::RecordStoreAppendPhaseHookForTest hook) noexcept {
    // Test fixtures set this before launching workers and clear it after joining.
    m_impl->m_append_phase_hook = hook;
}

RecordFrontierResult InMemoryDurableRecordStore::capture_frontier(const RecordReadLimits& limits) const {
    if(!valid_read_limits(limits)) return {RecordReadStatus::InvalidRequest, std::nullopt};
    if(!limits.max_items || limits.max_output_bytes < kFrontierWorkCharge ||
        !limits.max_work_items || limits.max_work_bytes < kFrontierWorkCharge) {
        return {RecordReadStatus::BudgetExhausted, std::nullopt};
    }
    std::lock_guard<std::mutex> lock(m_impl->m_mutex);
    return {RecordReadStatus::Found, make_frontier(m_impl->m_identity, m_impl->m_ordinal),
        RecordReadUsage{1, kFrontierWorkCharge, 1, kFrontierWorkCharge}};
}

RecordFrontierResult InMemoryDurableRecordStore::resolve_frontier(const RecordHistoricalFrontier& historical,
    const RecordReadLimits& limits) const {
    if(!m_impl->accepts_id(historical.batch) || !historical.publication_ordinal || !valid_read_limits(limits)) {
        return {RecordReadStatus::InvalidRequest, std::nullopt};
    }
    const auto identity = m_impl->check_identity(historical.store);
    if(identity != RecordReadStatus::Found) return {identity, std::nullopt};
    if(!limits.max_items || limits.max_output_bytes < kFrontierWorkCharge ||
        !limits.max_work_items || !limits.max_work_bytes) {
        return {RecordReadStatus::BudgetExhausted, std::nullopt};
    }
    std::lock_guard<std::mutex> lock(m_impl->m_mutex);
    const auto commit = m_impl->m_commits.find(historical.batch.name);
    if(commit == m_impl->m_commits.end()) return {RecordReadStatus::NotFound, std::nullopt};
    if(commit->second.charge > limits.max_work_bytes) return {RecordReadStatus::BudgetExhausted, std::nullopt};
    if(commit->second.commit.publication_ordinal != historical.publication_ordinal) {
        return {RecordReadStatus::InvalidFrontier, std::nullopt};
    }
    return {RecordReadStatus::Found, make_frontier(m_impl->m_identity, historical.publication_ordinal)};
}

RecordCommitResult InMemoryDurableRecordStore::lookup_commit(const RecordBatchId& id,
    const RecordReadLimits& limits, const RecordFrontier* frontier) const {
    if(!m_impl->accepts_id(id) || !valid_read_limits(limits)) {
        return {RecordReadStatus::InvalidRequest, std::nullopt};
    }
    if(!limits.max_work_items || !limits.max_work_bytes) return {RecordReadStatus::BudgetExhausted, std::nullopt};
    std::lock_guard<std::mutex> lock(m_impl->m_mutex);
    const auto visible = frontier ? match_frontier(*frontier, m_impl->m_identity)
        : std::optional<std::uint64_t>(m_impl->m_ordinal);
    if(!visible) return {RecordReadStatus::InvalidFrontier, std::nullopt};
    const auto commit = m_impl->m_commits.find(id.name);
    if(commit == m_impl->m_commits.end() || commit->second.commit.publication_ordinal > *visible) {
        return {RecordReadStatus::NotFound, std::nullopt, RecordReadUsage{0, 0, 1, 0}};
    }
    const auto items = commit->second.commit.ordered_records.size() + commit->second.commit.expected_heads.size();
    const auto bytes = commit->second.charge;
    if(commit->second.commit.ordered_records.size() + commit->second.commit.expected_heads.size() >
            limits.max_items ||
        commit->second.charge > limits.max_output_bytes || commit->second.charge > limits.max_work_bytes) {
        return {RecordReadStatus::BudgetExhausted, std::nullopt,
            RecordReadUsage{0, 0, 1, std::min(bytes, limits.max_work_bytes)}};
    }
    return {RecordReadStatus::Found, commit->second.commit, RecordReadUsage{items, bytes, 1, bytes}};
}

ExactRecordResult InMemoryDurableRecordStore::read_exact(const RecordRef& ref,
    const RecordReadLimits& limits, const RecordFrontier* frontier) const {
    if(!m_impl->accepts_id(ref.stream) || !ref.sequence || ref.sequence == kMaxOrdinal ||
        !valid_read_limits(limits)) {
        return {RecordReadStatus::InvalidRequest, std::nullopt};
    }
    if(!limits.max_work_items || !limits.max_work_bytes) return {RecordReadStatus::BudgetExhausted, std::nullopt};
    std::lock_guard<std::mutex> lock(m_impl->m_mutex);
    const auto visible = frontier ? match_frontier(*frontier, m_impl->m_identity)
        : std::optional<std::uint64_t>(m_impl->m_ordinal);
    if(!visible) return {RecordReadStatus::InvalidFrontier, std::nullopt};
    const auto* stream = m_impl->find_stream(ref.stream.name);
    if(!stream) return {RecordReadStatus::NotFound, std::nullopt, RecordReadUsage{0, 0, 1, 0}};
    const auto found = stream->find(ref.sequence);
    if(found == stream->end() || found->second.ordinal > *visible) {
        return {RecordReadStatus::NotFound, std::nullopt, RecordReadUsage{0, 0, 1, 0}};
    }
    if(limits.max_items == 0 || found->second.charge > limits.max_output_bytes ||
        found->second.charge > limits.max_work_bytes) {
        return {RecordReadStatus::BudgetExhausted, std::nullopt,
            RecordReadUsage{0, 0, 1, std::min(found->second.charge, limits.max_work_bytes)}};
    }
    return {RecordReadStatus::Found, found->second.record,
        RecordReadUsage{1, found->second.charge, 1, found->second.charge}};
}

ExactRecordResult InMemoryDurableRecordStore::read_qualified(const QualifiedRecordRef& ref,
    const RecordReadLimits& limits, const RecordFrontier* frontier) const {
    const auto identity = m_impl->check_identity(ref.store);
    if(identity != RecordReadStatus::Found) return {identity, std::nullopt};
    return read_exact(ref.local, limits, frontier);
}

RecordRangeResult InMemoryDurableRecordStore::read_range(const RecordStreamId& id,
    std::uint64_t first_sequence, const RecordFrontier& frontier, const RecordReadLimits& limits) const {
    if(!m_impl->accepts_id(id) || !first_sequence || first_sequence == kMaxOrdinal ||
        !valid_read_limits(limits)) {
        return {RecordReadStatus::InvalidRequest, {}, std::nullopt};
    }
    if(!limits.max_work_items || !limits.max_work_bytes) {
        return {RecordReadStatus::BudgetExhausted, {}, first_sequence};
    }
    std::lock_guard<std::mutex> lock(m_impl->m_mutex);
    const auto visible = match_frontier(frontier, m_impl->m_identity);
    if(!visible) return {RecordReadStatus::InvalidFrontier, {}, std::nullopt};
    const auto* stream = m_impl->find_stream(id.name);
    if(!stream) return {RecordReadStatus::NotFound, {}, std::nullopt};
    RecordRangeResult result{RecordReadStatus::NotFound, {}, std::nullopt};
    std::size_t charge = 0;
    for(auto row = stream->lower_bound(first_sequence);
        row != stream->end() && row->second.ordinal <= *visible; ++row) {
        if(result.records.size() == limits.max_items || result.records.size() == limits.max_work_items ||
            !checked_add(charge, row->second.charge, std::min(limits.max_output_bytes, limits.max_work_bytes))) {
            result.status = result.records.empty() ? RecordReadStatus::BudgetExhausted : RecordReadStatus::Partial;
            result.next_sequence = row->first;
            return result;
        }
        result.records.push_back(row->second.record);
        result.status = RecordReadStatus::Found;
    }
    return result;
}

} // namespace agent_memory
