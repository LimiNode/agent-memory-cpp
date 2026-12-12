#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_CONVERSATION_EPISODE_MEMORY_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_CONVERSATION_EPISODE_MEMORY_HPP_INCLUDED

#if AGENT_MEMORY_HAS_MDBX
#include <agent_memory/infrastructure/mdbx/MdbxStorageContext.hpp>
#include <agent_memory/storage/ConversationStore.hpp>

#include <memory>
#include <string_view>
#include <vector>

namespace agent_memory::experimental {

enum class EpisodeReadStatus { Current, Historical, Stale, NotFound, Denied, Unavailable };

struct ConversationEpisodeSource final {
    EntryId root;
    EntryRef content;
    EntryRef state;
};

struct ConversationEpisodeHit final {
    KnowledgeUnitId unit;
    std::uint64_t revision;
    std::string body;
    std::vector<ConversationEpisodeSource> sources;
};

struct ConversationEpisodeRead final {
    EpisodeReadStatus status = EpisodeReadStatus::Unavailable;
    std::optional<ConversationEpisodeHit> hit;
};

/// Completion is relative to the supplied candidate window and access scope.
enum class EpisodeSearchStatus { Complete, Unavailable };

struct ConversationEpisodeSearchResult final {
    EpisodeSearchStatus status = EpisodeSearchStatus::Unavailable;
    /// Empty on refusal, even if an earlier candidate matched.
    std::vector<ConversationEpisodeHit> hits;
};

/// A bounded recipe over selected live messages, not an authoritative Current service.
/// Use an isolated typed-KnowledgeUnit/projection/publication prefix. The host
/// owns authorization and serializes source and destination writers against
/// these operations. Views do not hold a source transaction across publication.
class MdbxConversationEpisodeMemory final {
public:
    MdbxConversationEpisodeMemory(std::shared_ptr<MdbxStorageContext>, std::string table_prefix);
    ~MdbxConversationEpisodeMemory();
    MdbxConversationEpisodeMemory(const MdbxConversationEpisodeMemory&) = delete;
    MdbxConversationEpisodeMemory& operator=(const MdbxConversationEpisodeMemory&) = delete;

    /// Ordered roots from a single conversation. Throws on incomplete evidence.
    /// Repeating exact inputs is idempotent. Only the final committed derived
    /// marker is searchable; pre-marker units/projections may survive failure.
    [[nodiscard]] KnowledgeUnitId publish(const IConversationHistory&, const ConversationStoreAccess&,
        const ConversationRef&, const std::vector<EntryId>& ordered_roots);
    [[nodiscard]] ConversationEpisodeRead inspect(const IConversationHistory&, const ConversationStoreAccess&,
        KnowledgeUnitId, bool historical = false) const;
    /// Token-match within an explicitly supplied bounded candidate window, not a census.
    /// Stale, absent and denied candidates are excluded without revealing details.
    /// Unavailable evidence refuses the entire search and returns no hits.
    [[nodiscard]] ConversationEpisodeSearchResult search(const IConversationHistory&,
        const ConversationStoreAccess&, const std::vector<KnowledgeUnitId>& candidates, std::string_view query) const;
private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace agent_memory::experimental
#endif
#endif
