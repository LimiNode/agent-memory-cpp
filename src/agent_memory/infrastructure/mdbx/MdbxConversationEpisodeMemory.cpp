#include "MdbxConversationEpisodeMemory.hpp"

#if AGENT_MEMORY_HAS_MDBX
#include "MdbxEpisodeDestinationInternal.hpp"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <utility>

namespace agent_memory::experimental {
namespace {

constexpr std::size_t kMaxRoots = 8;
using episode_detail::BindingReader;
using episode_detail::SourceRefusal;
using episode_detail::field;
using episode_detail::kMaxBody;
using episode_detail::number;
using episode_detail::same_input;
constexpr episode_detail::Recipe kRecipe{KnowledgeUnitKind::ConversationEpisode,
    "conversation-episode.selected-text.v1", "selected-conversation-episode.v1:", 2, kMaxRoots * 2, 2};
constexpr char kContent[] = "amce.selected-content.v1";
constexpr char kState[] = "amce.selected-state.v1";

struct Binding final {
    EntryRef ref;
    EntryId root;
    std::uint64_t generation;
};

Binding parse_binding(const ScopeId& scope, const DerivedDirectInput& stored) {
    BindingReader reader{stored.binding};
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
    // An absent bound input cannot establish the validity of a stored episode.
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
    const auto encoded = serialize_conversation_envelope(exact.envelope);
    return {profile, std::move(binding), episode_detail::digest({encoded.data(), encoded.size()})};
}

struct Derived final {
    std::string body;
    DerivedDirectEvidence evidence{std::string(kRecipe.id), {}};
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
    const auto current = read_source([&](const auto& limits) {
        return history.read_current_roots(access, conversation, roots, limits);
    },
        {64, 512U * 1024U, 2048, 8U * 1024U * 1024U}, remaining, operation);
    if (current.status == ConversationReadStatus::Denied) throw SourceRefusal{EpisodeReadStatus::Denied};
    // Historical exact reads below cannot establish currentness on their own.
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

} // namespace

struct MdbxConversationEpisodeMemory::Impl final {
    episode_detail::EpisodeDestination destination;

    Impl(std::shared_ptr<MdbxStorageContext> storage, const std::string& prefix)
        : destination(std::move(storage), prefix) {}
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
    return m_impl->destination.publish(kRecipe, access.scope, std::move(episode.body),
        std::move(episode.evidence), episode.generation);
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
    const auto stored = m_impl->destination.read(kRecipe, access.scope, id, *operation);
    if (!stored.episode) return {stored.status, {}};
    const auto& request = stored.episode->request;
    const auto& evidence = *request.direct_evidence;
    ConversationEpisodeHit hit{id, request.output_revision, request.body, {}};
    std::vector<EntryId> roots;
    std::optional<ConversationRef> conversation;
    std::uint64_t generation = 0;
    std::string retained_body;
    try {
        for (std::size_t i = 0; i < evidence.ordered_inputs.size(); i += 2U) {
            const auto& first = evidence.ordered_inputs[i];
            const auto& second = evidence.ordered_inputs[i + 1U];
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
                fresh.evidence.ordered_inputs.end(), evidence.ordered_inputs.begin(), evidence.ordered_inputs.end(), same_input))
                return {EpisodeReadStatus::Stale, {}};
        }
    } catch (const SourceRefusal& error) { return {error.status, {}}; }
    catch (const std::invalid_argument&) { return {}; }
    return {historical ? EpisodeReadStatus::Historical : EpisodeReadStatus::Current, std::move(hit)};
} catch (const std::runtime_error&) { return {}; }
catch (const std::invalid_argument&) { return {}; }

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
    auto remaining = source_limits;
    mdbx_detail::DestinationReadBudget operation{limits.max_visited_records,
        limits.max_decoded_bytes, limits.max_output_bytes};
    return episode_detail::search_window<ConversationEpisodeSearchResult>(candidates, query,
        EpisodeReadStatus::Current, [&](KnowledgeUnitId id) {
            return inspect_with_source_budget(history, access, id, false, &remaining, &operation);
        });
}

} // namespace agent_memory::experimental
#endif
