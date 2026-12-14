#include "MdbxRuntimeEpisodeMemory.hpp"

#if AGENT_MEMORY_HAS_MDBX
#include "MdbxEpisodeDestinationInternal.hpp"

#include <limits>
#include <map>
#include <utility>

namespace agent_memory::experimental {
namespace {

using episode_detail::BindingReader;
using episode_detail::Digest;
using episode_detail::SourceRefusal;
using episode_detail::digest;
using episode_detail::field;
using episode_detail::identity;
using episode_detail::number;
using episode_detail::same_input;
using episode_detail::short_hash;
using mdbx_detail::DestinationReadBudget;

constexpr std::size_t kMaxRecords = 8;
constexpr episode_detail::Recipe kRecipe{KnowledgeUnitKind::Summary,
    "runtime-episode.selected-text.v1", "selected-runtime-episode.v1:", 2, kMaxRecords + 1U, 1};
constexpr char kReceipt[] = "runtime.original-receipt.v1";
constexpr char kRecord[] = "runtime.exact-record.v1";
constexpr std::size_t kMaxName = 256;
constexpr std::size_t kMaxStoreKey = 3072;
constexpr std::uint64_t kMaxSequence = (std::numeric_limits<std::uint64_t>::max)();
constexpr RecordReadLimits kAnchorRead{1, 8, 256, 2U * 1024U * 1024U};
constexpr RecordReadLimits kReceiptRead{128, 64U * 1024U, 256, 2U * 1024U * 1024U};
constexpr RecordReadLimits kRecordRead{1, 4096, 256, 2U * 1024U * 1024U};

RecordStoreIdentity copy_store(const RecordStoreIdentity& store) {
    return {copy_external_object_ref(store.logical_store), store.incarnation};
}

bool valid_name(std::string_view value) noexcept { return !value.empty() && value.size() <= kMaxName; }

bool authorized(const RuntimeEpisodeAccess& access) noexcept {
    return valid_name(access.scope.value()) && !access.policy_binding.empty() &&
        is_valid_record_store_identity(access.store);
}

bool same_store(const RecordStoreIdentity& lhs, const RecordStoreIdentity& rhs) {
    return is_valid_record_store_identity(lhs) && lhs == rhs;
}

bool stream_in_scope(const RecordStreamId& stream, const ScopeId& scope) {
    return stream.scope == scope && valid_name(stream.name);
}

void check_ref(const RecordRef& ref, const ScopeId& scope) {
    if (!stream_in_scope(ref.stream, scope) || !ref.sequence || ref.sequence == kMaxSequence)
        throw SourceRefusal{EpisodeReadStatus::Unavailable};
}

ByteBuffer anchor_binding(const RecordHistoricalFrontier& anchor) {
    auto encoded = serialize_external_object_ref_bytes(anchor.store.logical_store);
    if (encoded.size() > kMaxStoreKey) throw SourceRefusal{EpisodeReadStatus::Unavailable};
    ByteBuffer out;
    field(out, anchor.batch.scope.value());
    field(out, {encoded.data(), encoded.size()});
    out.insert(out.end(), anchor.store.incarnation.begin(), anchor.store.incarnation.end());
    field(out, anchor.batch.name);
    number(out, anchor.publication_ordinal);
    return out;
}

void encode_ref(ByteBuffer& out, const RecordRef& ref) {
    field(out, ref.stream.name);
    number(out, ref.sequence);
}

void encode_digest(ByteBuffer& out, const std::optional<QualifiedRecordDigest>& content) {
    out.push_back(content ? 1 : 0);
    if (!content) return;
    if (!valid_name(content->profile.name) || !content->profile.revision ||
        content->algorithm != RecordDigestAlgorithm::Sha256V1)
        throw SourceRefusal{EpisodeReadStatus::Unavailable};
    field(out, content->profile.name);
    number(out, content->profile.revision);
    out.push_back(static_cast<std::uint8_t>(content->algorithm));
    out.insert(out.end(), content->bytes.begin(), content->bytes.end());
}

Digest receipt_digest(const ScopeId& scope, const RecordCommit& receipt) {
    const auto& heads = receipt.expected_heads;
    const auto& records = receipt.ordered_records;
    if (heads.empty() || records.empty() || heads.size() > kReceiptRead.max_items ||
        records.size() > kReceiptRead.max_items - heads.size())
        throw SourceRefusal{EpisodeReadStatus::Unavailable};
    ByteBuffer out;
    std::map<std::string_view, std::uint64_t> next;
    number(out, heads.size());
    for (const auto& guard : heads) {
        if (!stream_in_scope(guard.stream, scope) || !guard.next_sequence ||
            (guard.next_sequence == 1) == guard.last_digest.has_value() ||
            !next.emplace(guard.stream.name, guard.next_sequence).second)
            throw SourceRefusal{EpisodeReadStatus::Unavailable};
        field(out, guard.stream.name);
        number(out, guard.next_sequence);
        encode_digest(out, guard.last_digest);
    }
    number(out, records.size());
    for (const auto& ref : records) {
        check_ref(ref, scope);
        const auto item = next.find(ref.stream.name);
        if (item == next.end() || item->second != ref.sequence)
            throw SourceRefusal{EpisodeReadStatus::Unavailable};
        ++item->second;
        encode_ref(out, ref);
    }
    return digest({out.data(), out.size()});
}

void reserve(DestinationReadBudget& remaining, const RecordReadLimits& limits) {
    remaining.consume(limits.max_work_items, limits.max_work_bytes, limits.max_output_bytes);
}

struct Resolved final {
    Digest selection;
    DerivedDirectEvidence evidence;
    RuntimeEpisodeHit hit;
};

Resolved resolve(const IDurableRecordStore& source, const RuntimeEpisodeAccess& access,
    const RuntimeEpisodeSelection& selection, DestinationReadBudget& remaining) {
    const auto& anchor = selection.anchor;
    if (!authorized(access) || !same_store(anchor.store, access.store) || anchor.batch.scope != access.scope)
        throw SourceRefusal{EpisodeReadStatus::Denied};
    if (!anchor.publication_ordinal || !valid_name(anchor.batch.name) ||
        selection.ordered_records.empty() || selection.ordered_records.size() > kMaxRecords)
        throw SourceRefusal{EpisodeReadStatus::Unavailable};
    for (const auto& ref : selection.ordered_records) {
        if (!same_store(ref.store, access.store) || ref.local.stream.scope != access.scope)
            throw SourceRefusal{EpisodeReadStatus::Denied};
        check_ref(ref.local, access.scope);
    }

    DerivedDirectEvidence selection_key{std::string(kRecipe.id), {}};
    selection_key.ordered_inputs.push_back({kReceipt, anchor_binding(anchor), {}});
    reserve(remaining, kAnchorRead);
    const auto pinned = source.resolve_frontier(anchor, kAnchorRead);
    if (pinned.status != RecordReadStatus::Found || !pinned.frontier)
        throw SourceRefusal{EpisodeReadStatus::Unavailable};
    reserve(remaining, kReceiptRead);
    auto original = source.lookup_commit(anchor.batch, kReceiptRead, &*pinned.frontier);
    if (original.status != RecordReadStatus::Found || !original.commit ||
        !(original.commit->batch == anchor.batch) || original.commit->publication_ordinal != anchor.publication_ordinal)
        throw SourceRefusal{EpisodeReadStatus::Unavailable};
    auto& receipt = *original.commit;
    DerivedDirectEvidence evidence{std::string(kRecipe.id), {}};
    evidence.ordered_inputs.push_back({kReceipt, selection_key.ordered_inputs.front().binding,
        receipt_digest(access.scope, receipt)});
    std::string body;
    std::vector<RuntimeEpisodeSource> sources;
    std::size_t next = 0;
    for (const auto& ref : selection.ordered_records) {
        // Establish the requested order and uniqueness without sorting the witness.
        auto member = std::find(receipt.ordered_records.begin() + next, receipt.ordered_records.end(), ref.local);
        if (member == receipt.ordered_records.end()) throw SourceRefusal{EpisodeReadStatus::Unavailable};
        const auto index = static_cast<std::size_t>(member - receipt.ordered_records.begin());
        next = index + 1U;
        reserve(remaining, kRecordRead);
        auto result = source.read_qualified(ref, kRecordRead, &*pinned.frontier);
        if (result.status != RecordReadStatus::Found || !result.record)
            throw SourceRefusal{EpisodeReadStatus::Unavailable};
        auto& row = *result.record;
        auto& envelope = row.envelope;
        const auto& payload = envelope.canonical_payload;
        const auto& profile = envelope.content_digest.profile;
        const auto separator = body.empty() ? 0U : 1U;
        if (!(envelope.ref == ref.local) || !(row.membership.batch == anchor.batch) ||
            row.membership.record_index != index || row.membership.record_count != receipt.ordered_records.size() ||
            profile.name != "runtime.episode-text" || profile.revision != 1 || payload.empty() ||
            separator + body.size() >= episode_detail::kMaxBody ||
            payload.size() > episode_detail::kMaxBody - separator - body.size() ||
            !std::all_of(payload.begin(), payload.end(), [](std::uint8_t c) { return c >= 32U && c <= 126U; }) ||
            !(envelope.content_digest == digest_record_payload(profile, {payload.data(), payload.size()})))
            throw SourceRefusal{EpisodeReadStatus::Unavailable};

        ByteBuffer binding;
        encode_ref(binding, ref.local);
        ByteBuffer witness;
        number(witness, row.membership.record_index);
        number(witness, row.membership.record_count);
        encode_digest(witness, envelope.content_digest);
        encode_digest(witness, envelope.predecessor);
        selection_key.ordered_inputs.push_back({kRecord, binding, {}});
        evidence.ordered_inputs.push_back({kRecord, std::move(binding), digest({witness.data(), witness.size()})});
        if (separator) body.push_back('\n');
        body.append(reinterpret_cast<const char*>(payload.data()), payload.size());
        sources.push_back({{copy_store(access.store), ref.local}, std::move(row.membership),
            std::move(envelope.content_digest), std::move(envelope.predecessor)});
    }
    return {identity(access.scope, "", selection_key), std::move(evidence),
        {{}, 0, std::move(body), {copy_store(access.store), anchor.batch, anchor.publication_ordinal},
            std::move(receipt), std::move(sources)}};
}

RuntimeEpisodeSelection parse_selection(const RuntimeEpisodeAccess& access, const DerivedDirectEvidence& evidence) {
    const auto& inputs = evidence.ordered_inputs;
    if (inputs.size() < 2 || inputs.size() > kMaxRecords + 1 || inputs.front().source_profile != kReceipt)
        throw SourceRefusal{EpisodeReadStatus::Unavailable};
    BindingReader header{inputs.front().binding};
    const auto scope = header.take_field(kMaxName);
    const auto logical = header.take_field(kMaxStoreKey);
    const auto incarnation = header.take(access.store.incarnation.size());
    const auto name = header.take_field(kMaxName);
    const auto ordinal = header.take_number();
    if (header.cursor != header.bytes.size() || scope != access.scope.value())
        throw SourceRefusal{EpisodeReadStatus::Unavailable};
    const auto wanted = serialize_external_object_ref_bytes(access.store.logical_store);
    if (wanted.size() != logical.size() ||
        !std::equal(wanted.begin(), wanted.end(), reinterpret_cast<const std::uint8_t*>(logical.data())) ||
        !std::equal(access.store.incarnation.begin(), access.store.incarnation.end(), incarnation.data))
        throw SourceRefusal{EpisodeReadStatus::Denied};
    RuntimeEpisodeSelection result{{copy_store(access.store), {access.scope, name}, ordinal}, {}};
    for (auto item = inputs.begin() + 1; item != inputs.end(); ++item) {
        if (item->source_profile != kRecord) throw SourceRefusal{EpisodeReadStatus::Unavailable};
        BindingReader point{item->binding};
        RecordRef local{{access.scope, point.take_field(kMaxName)}, point.take_number()};
        if (point.cursor != point.bytes.size()) throw SourceRefusal{EpisodeReadStatus::Unavailable};
        result.ordered_records.push_back({copy_store(access.store), std::move(local)});
    }
    return result;
}

DestinationReadBudget budget(const RuntimeEpisodeReadLimits& limits) {
    return {limits.max_visited_records, limits.max_work_bytes, limits.max_output_bytes};
}

} // namespace

struct MdbxRuntimeEpisodeMemory::Impl final {
    episode_detail::EpisodeDestination destination;
    Impl(std::shared_ptr<MdbxStorageContext> storage, const std::string& prefix)
        : destination(std::move(storage), prefix) {}
};

MdbxRuntimeEpisodeMemory::MdbxRuntimeEpisodeMemory(std::shared_ptr<MdbxStorageContext> context, std::string prefix)
    : m_impl(std::make_unique<Impl>(std::move(context), prefix)) {}

MdbxRuntimeEpisodeMemory::~MdbxRuntimeEpisodeMemory() = default;

KnowledgeUnitId MdbxRuntimeEpisodeMemory::publish(const IDurableRecordStore& source, const RuntimeEpisodeAccess& access,
    const RuntimeEpisodeSelection& selection, const RuntimeEpisodeReadLimits& limits) {
    auto remaining = budget(limits);
    try {
        auto inputs = resolve(source, access, selection, remaining);
        return m_impl->destination.publish(kRecipe, access.scope, std::move(inputs.hit.body),
            std::move(inputs.evidence), selection.anchor.publication_ordinal, &inputs.selection);
    } catch (const SourceRefusal&) {
        throw std::invalid_argument("runtime episode requires authorized and verified exact source evidence");
    }
}

RuntimeEpisodeRead MdbxRuntimeEpisodeMemory::inspect(const IDurableRecordStore& source,
    const RuntimeEpisodeAccess& access, KnowledgeUnitId id, const RuntimeEpisodeReadLimits& limits) const {
    auto remaining = budget(limits);
    return inspect_bounded(source, access, id, remaining);
}

RuntimeEpisodeRead MdbxRuntimeEpisodeMemory::inspect_bounded(const IDurableRecordStore& source,
    const RuntimeEpisodeAccess& access, KnowledgeUnitId id, DestinationReadBudget& remaining) const try {
    if (!authorized(access)) return {EpisodeReadStatus::Denied, {}};
    if (id.empty()) return {EpisodeReadStatus::NotFound, {}};
    const auto stored = m_impl->destination.read(kRecipe, access.scope, id, remaining, true);
    if (!stored.episode) return {stored.status, {}};
    const auto& request = stored.episode->request;
    const auto& evidence = *request.direct_evidence;
    const auto selection = parse_selection(access, evidence);
    auto fresh = resolve(source, access, selection, remaining);
    if (request.generation != fresh.hit.anchor.publication_ordinal || request.body != fresh.hit.body ||
        stored.episode->key_hash != short_hash(fresh.selection) ||
        !std::equal(fresh.evidence.ordered_inputs.begin(), fresh.evidence.ordered_inputs.end(),
            evidence.ordered_inputs.begin(), evidence.ordered_inputs.end(), same_input)) return {};
    fresh.hit.unit = id;
    fresh.hit.revision = request.output_revision;
    return {EpisodeReadStatus::Historical, std::move(fresh.hit)};
} catch (const SourceRefusal& error) { return {error.status, {}}; }
catch (const std::invalid_argument&) { return {}; }
catch (const std::runtime_error&) { return {}; }

RuntimeEpisodeSearchResult MdbxRuntimeEpisodeMemory::search(const IDurableRecordStore& source,
    const RuntimeEpisodeAccess& access, const std::vector<KnowledgeUnitId>& candidates, std::string_view query,
    const RuntimeEpisodeReadLimits& limits) const {
    auto remaining = budget(limits);
    return episode_detail::search_window<RuntimeEpisodeSearchResult>(candidates, query,
        EpisodeReadStatus::Historical, [&](KnowledgeUnitId id) {
            return inspect_bounded(source, access, id, remaining);
        });
}

} // namespace agent_memory::experimental
#endif
