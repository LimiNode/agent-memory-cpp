#include "MdbxConversationEpisodeMemory.hpp"

#if AGENT_MEMORY_HAS_MDBX
#include "MdbxDerivedPublicationStore.hpp"
#include "MdbxKnowledgeUnitTypedStore.hpp"
#include "MdbxProjectionStore.hpp"
#include "MdbxBoundedDestinationReadInternal.hpp"

#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/lexical/StandardTokenizer.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <set>
#include <stdexcept>
#include <utility>

namespace agent_memory::experimental {
namespace {

constexpr std::size_t kMaxRoots = 8;
constexpr std::size_t kMaxBody = 1024;
constexpr std::size_t kMaxCandidates = 16;
constexpr char kRecipe[] = "conversation-episode.selected-text.v1";
constexpr char kContent[] = "amce.selected-content.v1";
constexpr char kState[] = "amce.selected-state.v1";

void number(ByteBuffer& out, std::uint64_t value) {
    for (unsigned shift = 64; shift != 0; shift -= 8)
        out.push_back(static_cast<std::uint8_t>(value >> (shift - 8)));
}

void field(ByteBuffer& out, std::string_view text) {
    number(out, text.size());
    out.insert(out.end(), text.begin(), text.end());
}

std::array<std::uint8_t, 32> digest(const ByteBuffer& bytes) {
    return sha256({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
}

struct Reader final {
    const ByteBuffer& bytes;
    std::size_t cursor = 0;
    std::uint64_t take_number() {
        if (bytes.size() - cursor < 8) throw std::invalid_argument("short episode binding");
        std::uint64_t result = 0;
        for (unsigned i = 0; i < 8; ++i) result = (result << 8U) | bytes[cursor++];
        return result;
    }
    std::string take_field(std::size_t limit) {
        const auto size = take_number();
        if (size > limit || size > bytes.size() - cursor) throw std::invalid_argument("oversized episode binding");
        std::string result(reinterpret_cast<const char*>(bytes.data() + cursor), static_cast<std::size_t>(size));
        cursor += static_cast<std::size_t>(size);
        return result;
    }
};

struct Binding final {
    EntryRef ref;
    EntryId root;
    std::uint64_t generation;
};

Binding parse_binding(const ScopeId& scope, const DerivedDirectInput& stored) {
    Reader reader{stored.binding};
    if (reader.take_field(256) != scope.value()) throw std::invalid_argument("episode source scope mismatch");
    const ConversationRef conversation{reader.take_field(kMaxConversationNamespaceBytes),
        ConversationId{reader.take_number()}};
    const EntryId root{reader.take_number()};
    const EntryRef ref{conversation, EntryId{reader.take_number()}, EventRevision{reader.take_number()}};
    const auto generation = reader.take_number();
    if (!is_valid_entry_ref(ref) || root.empty() || !generation || reader.cursor != stored.binding.size())
        throw std::invalid_argument("invalid episode source binding");
    return {ref, root, generation};
}

struct SourceRefusal final { EpisodeReadStatus status; };

template <typename Read>
ConversationReadResult read_source(Read&& read, ConversationReadLimits limits, ConversationEpisodeSourceLimits* remaining,
    mdbx_detail::DestinationReadBudget* operation) {
    if (remaining) {
        limits.max_visited_records = std::min(limits.max_visited_records, remaining->max_visited_records);
        limits.max_decoded_bytes = std::min(limits.max_decoded_bytes, remaining->max_decoded_bytes);
        limits.max_output_bytes = std::min(limits.max_output_bytes, remaining->max_output_bytes);
    }
    if (operation) {
        limits.max_visited_records = std::min(limits.max_visited_records, operation->records);
        limits.max_decoded_bytes = std::min(limits.max_decoded_bytes, operation->bytes);
        limits.max_output_bytes = std::min(limits.max_output_bytes, operation->output);
    }
    if (!limits.max_visited_records || !limits.max_decoded_bytes || !limits.max_output_bytes)
        throw SourceRefusal{EpisodeReadStatus::Unavailable};
    auto result = read(limits);
    if (result.visited_records > limits.max_visited_records || result.decoded_bytes > limits.max_decoded_bytes ||
        result.output_bytes > limits.max_output_bytes) throw SourceRefusal{EpisodeReadStatus::Unavailable};
    if (remaining) {
        remaining->max_visited_records -= result.visited_records;
        remaining->max_decoded_bytes -= result.decoded_bytes;
        remaining->max_output_bytes -= result.output_bytes;
    }
    if (operation) operation->consume(result.visited_records, result.decoded_bytes, result.output_bytes);
    return result;
}

DerivedDirectInput input(const IConversationHistory& history, const ConversationStoreAccess& access,
    EntryId root, const EntryRef& ref, const char* profile, std::uint64_t& greatest_generation,
    ConversationEpisodeSourceLimits* remaining, mdbx_detail::DestinationReadBudget* operation,
    std::string* retained_text = nullptr) {
    const auto result = read_source([&](const auto& limits) { return history.read_exact(access, ref, limits); },
        {1, 128U * 1024U, 1, 128U * 1024U}, remaining, operation);
    if (result.status == ConversationReadStatus::Denied) throw SourceRefusal{EpisodeReadStatus::Denied};
    if (result.status == ConversationReadStatus::NotFound) throw SourceRefusal{EpisodeReadStatus::NotFound};
    if (result.status != ConversationReadStatus::Complete || result.records.size() != 1)
        throw SourceRefusal{EpisodeReadStatus::Unavailable};
    const auto& exact = result.records.front();
    if (exact.envelope.metadata.ref != ref || exact.envelope.metadata.scope != access.scope)
        throw SourceRefusal{EpisodeReadStatus::Unavailable};
    if (retained_text) {
        const auto* payload = std::get_if<ConversationPayload>(&exact.envelope.payload);
        const ConversationContent* content = nullptr;
        if (payload) {
            if (const auto* created = std::get_if<ConversationMessageCreated>(payload)) content = &created->content;
            if (const auto* snapshot = std::get_if<ConversationSnapshotObserved>(payload)) content = &snapshot->content;
            if (const auto* edit = std::get_if<ConversationEdited>(payload)) content = &edit->replacement;
        }
        if (!content || !content->text || content->text->empty() || content->text->size() > kMaxBody)
            throw SourceRefusal{EpisodeReadStatus::Unavailable};
        *retained_text = *content->text;
    }
    ByteBuffer binding;
    field(binding, access.scope.value());
    field(binding, ref.conversation.allocation_namespace);
    number(binding, ref.conversation.id.value());
    number(binding, root.value());
    number(binding, ref.entry.value());
    number(binding, ref.revision.value());
    number(binding, exact.commit_generation);
    greatest_generation = std::max(greatest_generation, exact.commit_generation);
    return {profile, std::move(binding), digest(serialize_conversation_envelope(exact.envelope))};
}

bool same_input(const DerivedDirectInput& a, const DerivedDirectInput& b) {
    return a.source_profile == b.source_profile && a.binding == b.binding && a.evidence_sha256 == b.evidence_sha256;
}

struct Derived final {
    std::string body;
    DerivedDirectEvidence evidence{kRecipe, {}};
    std::uint64_t generation = 0;
};

Derived derive(const IConversationHistory& history, const ConversationStoreAccess& access,
    const ConversationRef& conversation, const std::vector<EntryId>& roots,
    ConversationEpisodeSourceLimits* remaining = nullptr, mdbx_detail::DestinationReadBudget* operation = nullptr) {
    if (!is_valid_conversation_ref(conversation) || roots.empty() || roots.size() > kMaxRoots ||
        access.scope.empty() || access.scope.value().size() > 256 || access.policy_binding.empty() ||
        std::find(roots.begin(), roots.end(), EntryId{}) != roots.end() ||
        std::set<EntryId>(roots.begin(), roots.end()).size() != roots.size())
        throw std::invalid_argument("invalid episode roots");
    const auto current = read_source([&](const auto& limits) { return history.read_current(access, conversation, limits); },
        {64, 512U * 1024U, 2048, 8U * 1024U * 1024U}, remaining, operation);
    if (current.status == ConversationReadStatus::Denied) throw SourceRefusal{EpisodeReadStatus::Denied};
    if (current.status == ConversationReadStatus::NotFound) throw SourceRefusal{EpisodeReadStatus::NotFound};
    if (current.status != ConversationReadStatus::Complete || current.continuation)
        throw SourceRefusal{EpisodeReadStatus::Unavailable};
    Derived result;
    for (const auto& root : roots) {
        const auto view = std::find_if(current.messages.begin(), current.messages.end(), [&](const auto& v) {
            return v.origin.entry == root;
        });
        if (view == current.messages.end() || view->status != ConversationMessageState::Live ||
            !view->content || !view->content_ref || !view->content->text || view->content->text->empty())
            throw SourceRefusal{EpisodeReadStatus::Stale};
        if (!result.body.empty()) result.body.push_back('\n');
        if (result.body.size() > kMaxBody || view->content->text->size() > kMaxBody - result.body.size())
            throw SourceRefusal{EpisodeReadStatus::Unavailable};
        result.body += *view->content->text;
        result.evidence.ordered_inputs.push_back(input(history, access, root, *view->content_ref,
            kContent, result.generation, remaining, operation));
        result.evidence.ordered_inputs.push_back(input(history, access, root, view->state,
            kState, result.generation, remaining, operation));
    }
    return result;
}

std::array<std::uint8_t, 32> identity(const ScopeId& scope, std::string_view body, const DerivedDirectEvidence& evidence) {
    ByteBuffer frame;
    field(frame, scope.value());
    field(frame, evidence.recipe_id);
    field(frame, body);
    number(frame, evidence.ordered_inputs.size());
    for (const auto& input : evidence.ordered_inputs) {
        field(frame, input.source_profile);
        number(frame, input.binding.size());
        frame.insert(frame.end(), input.binding.begin(), input.binding.end());
        frame.insert(frame.end(), input.evidence_sha256.begin(), input.evidence_sha256.end());
    }
    return digest(frame);
}

std::string hex(const std::array<std::uint8_t, 32>& bytes) {
    constexpr char alphabet[] = "0123456789abcdef";
    std::string result;
    result.reserve(bytes.size() * 2U);
    for (const auto byte : bytes) {
        result.push_back(alphabet[byte >> 4U]);
        result.push_back(alphabet[byte & 15U]);
    }
    return result;
}

ContentHash short_hash(const std::array<std::uint8_t, 32>& bytes) {
    ContentHash result;
    std::copy_n(bytes.begin(), result.bytes.size(), result.bytes.begin());
    return result;
}

std::string key(KnowledgeUnitId unit) { return "selected-conversation-episode.v1:" + std::to_string(unit.value()); }

template<class Options>
Options options(const std::shared_ptr<MdbxStorageContext>& context, const std::string& prefix) {
    if (!context || prefix.empty() || prefix.size() > 32 || !std::all_of(prefix.begin(), prefix.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    })) throw std::invalid_argument("episode memory requires isolated context and exact prefix");
    Options result;
    result.context = context;
    result.table_prefix = prefix;
    return result;
}

} // namespace

struct MdbxConversationEpisodeMemory::Impl final {
    std::shared_ptr<MdbxStorageContext> context;
    MdbxKnowledgeUnitTypedStore units;
    MdbxProjectionStore projections;
    MdbxDerivedPublicationStore publications;

    Impl(std::shared_ptr<MdbxStorageContext> storage, const std::string& prefix)
        : context(std::move(storage)), units(options<MdbxKnowledgeUnitTypedStoreOptions>(context, prefix)),
          projections(options<MdbxProjectionStoreOptions>(context, prefix)),
          publications(options<MdbxDerivedPublicationStoreOptions>(context, prefix)) {}
};

MdbxConversationEpisodeMemory::MdbxConversationEpisodeMemory(
    std::shared_ptr<MdbxStorageContext> context, std::string prefix)
    : m_impl(std::make_unique<Impl>(std::move(context), prefix)) {}

MdbxConversationEpisodeMemory::~MdbxConversationEpisodeMemory() = default;

KnowledgeUnitId MdbxConversationEpisodeMemory::publish(const IConversationHistory& history,
    const ConversationStoreAccess& access, const ConversationRef& conversation, const std::vector<EntryId>& roots) {
    Derived episode;
    try { episode = derive(history, access, conversation, roots); }
    catch (const SourceRefusal&) { throw std::invalid_argument("episode requires bounded live source evidence"); }
    const auto digest = identity(access.scope, episode.body, episode.evidence);
    const auto stamp = hex(digest);
    KnowledgeUnitCreateRequest unit;
    unit.kind = KnowledgeUnitKind::ConversationEpisode;
    unit.scope_id = access.scope;
    unit.primary_text = episode.body;
    unit.content_hash = short_hash(digest);
    unit.content_hash_recipe_version = 1;
    const auto stored = m_impl->units.create_or_get_unit(std::move(unit));
    if (stored.primary_text != episode.body || stored.revision != 1 ||
        stored.lifecycle_state != KnowledgeUnitLifecycleState::Active)
        throw std::invalid_argument("episode unit collision, changed revision or inactive unit");

    SearchProjection projection;
    projection.scope_id = access.scope;
    projection.unit_id = stored.id;
    projection.kind = ProjectionKind::Summary;
    projection.version = {stored.revision, 1, episode.generation, stamp};
    projection.body = episode.body;
    m_impl->projections.put(std::move(projection));

    DerivedPublicationRequest request;
    request.scope_id = access.scope;
    request.publication_id = key(stored.id);
    request.kind = ProjectionKind::Summary;
    request.output_revision = stored.revision;
    request.body = std::move(episode.body);
    request.generation = episode.generation;
    request.dependency_frontier = stamp;
    request.direct_evidence = std::move(episode.evidence);
    m_impl->publications.publish(std::move(request));
    return stored.id;
}

ConversationEpisodeRead MdbxConversationEpisodeMemory::inspect(const IConversationHistory& history,
    const ConversationStoreAccess& access, KnowledgeUnitId id, bool historical) const {
    const ConversationEpisodeReadLimits limits;
    mdbx_detail::DestinationReadBudget operation{limits.max_visited_records,
        limits.max_decoded_bytes, limits.max_output_bytes};
    return inspect_with_source_budget(history, access, id, historical, nullptr, &operation);
}

ConversationEpisodeRead MdbxConversationEpisodeMemory::inspect_with_source_budget(const IConversationHistory& history,
    const ConversationStoreAccess& access, KnowledgeUnitId id, bool historical,
    ConversationEpisodeSourceLimits* remaining, mdbx_detail::DestinationReadBudget* operation) const try {
    if (access.scope.empty() || access.policy_binding.empty()) return {EpisodeReadStatus::Denied, {}};
    if (id.empty()) return {EpisodeReadStatus::NotFound, {}};
    auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    auto publication = mdbx_detail::BoundedDestinationReadAccess::publication(
        m_impl->publications, access.scope, key(id), txn, *operation);
    const auto source_status = publication.status;
    if (source_status == DerivedPublicationReadStatus::ScopeMismatch) return {EpisodeReadStatus::Denied, {}};
    if (source_status == DerivedPublicationReadStatus::NotFound) return {EpisodeReadStatus::NotFound, {}};
    if (source_status != DerivedPublicationReadStatus::StoredMatch || !publication.publication) return {};
    const auto projection = mdbx_detail::BoundedDestinationReadAccess::projection(
        m_impl->projections, access.scope, id, ProjectionKind::Summary, 1, txn, 2048, *operation);
    const auto unit = mdbx_detail::BoundedDestinationReadAccess::unit(m_impl->units, id, txn, *operation);
    txn.commit();
    const auto& request = publication.publication->request;
    const auto& evidence = request.direct_evidence;
    if (!evidence || evidence->recipe_id != kRecipe || evidence->ordered_inputs.empty() ||
        evidence->ordered_inputs.size() > kMaxRoots * 2 || evidence->ordered_inputs.size() % 2 != 0 ||
        request.kind != ProjectionKind::Summary || request.body.empty() || request.body.size() > kMaxBody)
        return {};
    const auto digest = identity(access.scope, request.body, *evidence);
    const auto& stamp = request.dependency_frontier;
    if (!unit || unit->scope_id != access.scope || unit->kind != KnowledgeUnitKind::ConversationEpisode ||
        unit->lifecycle_state != KnowledgeUnitLifecycleState::Active || unit->revision != request.output_revision ||
        unit->primary_text != request.body || unit->content_hash != short_hash(digest) || stamp != hex(digest))
        return {EpisodeReadStatus::Stale, {}};
    if (!projection || projection->body != request.body ||
        projection->version.unit_revision_at_build != unit->revision ||
        projection->version.derivation_generation != request.generation ||
        projection->version.derivation_fingerprint != stamp) return {EpisodeReadStatus::Stale, {}};

    ConversationEpisodeHit hit{id, unit->revision, request.body, {}};
    std::vector<EntryId> roots;
    std::optional<ConversationRef> conversation;
    std::uint64_t generation = 0;
    std::string retained_body;
    try {
        for (std::size_t i = 0; i < evidence->ordered_inputs.size(); i += 2U) {
            const auto& first = evidence->ordered_inputs[i];
            const auto& second = evidence->ordered_inputs[i + 1U];
            if (first.source_profile != kContent || second.source_profile != kState) return {};
            const auto content = parse_binding(access.scope, first);
            const auto state = parse_binding(access.scope, second);
            if (content.root != state.root || content.ref.conversation != state.ref.conversation ||
                (conversation && *conversation != content.ref.conversation) ||
                std::find(roots.begin(), roots.end(), content.root) != roots.end()) return {};
            std::string text;
            if (!same_input(first, input(history, access, content.root, content.ref, kContent, generation,
                    remaining, operation, &text)) ||
                !same_input(second, input(history, access, state.root, state.ref, kState, generation,
                    remaining, operation))) return {};
            if (!retained_body.empty()) retained_body.push_back('\n');
            if (retained_body.size() > kMaxBody || text.size() > kMaxBody - retained_body.size()) return {};
            retained_body += text;
            conversation = content.ref.conversation;
            roots.push_back(content.root);
            hit.sources.push_back({content.root, content.ref, state.ref});
        }
        if (request.generation != generation || retained_body != request.body) return {};
        if (!historical) {
            const auto fresh = derive(history, access, *conversation, roots, remaining, operation);
            if (fresh.body != request.body || !std::equal(fresh.evidence.ordered_inputs.begin(),
                fresh.evidence.ordered_inputs.end(), evidence->ordered_inputs.begin(), evidence->ordered_inputs.end(), same_input))
                return {EpisodeReadStatus::Stale, {}};
        }
    } catch (const SourceRefusal& error) { return {error.status, {}}; }
    catch (const std::invalid_argument&) { return {}; }
    return {historical ? EpisodeReadStatus::Historical : EpisodeReadStatus::Current, std::move(hit)};
} catch (const std::runtime_error&) { return {}; }

ConversationEpisodeSearchResult MdbxConversationEpisodeMemory::search(const IConversationHistory& history,
    const ConversationStoreAccess& access, const std::vector<KnowledgeUnitId>& candidates, std::string_view query) const {
    return search(history, access, candidates, query, ConversationEpisodeSourceLimits{});
}

ConversationEpisodeSearchResult MdbxConversationEpisodeMemory::search(const IConversationHistory& history,
    const ConversationStoreAccess& access, const std::vector<KnowledgeUnitId>& candidates, std::string_view query,
    const ConversationEpisodeSourceLimits& source_limits) const {
    return search(history, access, candidates, query, source_limits, ConversationEpisodeReadLimits{});
}

ConversationEpisodeSearchResult MdbxConversationEpisodeMemory::search(const IConversationHistory& history,
    const ConversationStoreAccess& access, const std::vector<KnowledgeUnitId>& candidates, std::string_view query,
    const ConversationEpisodeSourceLimits& source_limits, const ConversationEpisodeReadLimits& limits) const {
    if (candidates.size() > kMaxCandidates || query.empty() || query.size() > 256)
        throw std::invalid_argument("episode query exceeds candidate or text limit");
    StandardTokenizer tokenizer;
    const auto words = tokenizer.tokenize(query);
    if (words.empty()) return {EpisodeSearchStatus::Complete, {}};
    std::vector<ConversationEpisodeHit> hits;
    std::set<KnowledgeUnitId> seen;
    auto remaining = source_limits;
    mdbx_detail::DestinationReadBudget operation{limits.max_visited_records,
        limits.max_decoded_bytes, limits.max_output_bytes};
    for (const auto id : candidates) {
        if (!seen.insert(id).second) continue;
        auto current = inspect_with_source_budget(history, access, id, false, &remaining, &operation);
        if (current.status == EpisodeReadStatus::Stale || current.status == EpisodeReadStatus::NotFound ||
            current.status == EpisodeReadStatus::Denied) continue;
        if (current.status != EpisodeReadStatus::Current || !current.hit) return {};
        const auto body = tokenizer.tokenize(current.hit->body);
        if (std::all_of(words.tokens.begin(), words.tokens.end(), [&](const Token& query_word) {
            return std::any_of(body.tokens.begin(), body.tokens.end(), [&](const Token& term) {
                return term.text == query_word.text;
            });
        })) hits.push_back(std::move(*current.hit));
    }
    return {EpisodeSearchStatus::Complete, std::move(hits)};
}

} // namespace agent_memory::experimental
#endif
