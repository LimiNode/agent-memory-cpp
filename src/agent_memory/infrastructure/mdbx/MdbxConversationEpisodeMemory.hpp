#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_CONVERSATION_EPISODE_MEMORY_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_CONVERSATION_EPISODE_MEMORY_HPP_INCLUDED

#if AGENT_MEMORY_HAS_MDBX
#include <agent_memory/infrastructure/mdbx/MdbxStorageContext.hpp>
#include <agent_memory/storage/ConversationStore.hpp>

#include <cstddef>
#include <memory>
#include <string_view>
#include <vector>

namespace agent_memory::mdbx_detail { struct DestinationReadBudget; }

namespace agent_memory::experimental {

/// NotFound describes absent destination publication, not a missing bound source.
/// Required source absence is Unavailable; it cannot prove the episode stale.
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

/// Cumulative Conversation read charges across the supplied candidate window.
/// Defaults preserve the envelope of sixteen maximally sized candidates.
/// These limits do not cover destination reads, CPU time or total allocations.
struct ConversationEpisodeSourceLimits final {
    std::size_t max_visited_records = 33280;
    std::size_t max_decoded_bytes = 192U * 1024U * 1024U;
    std::size_t max_output_bytes = 72U * 1024U * 1024U;
};

/// Shared Conversation reports plus destination point-read key/value charges.
/// Every destination value is size-checked before owning decode. These are
/// conservative application byte/work allowances, not heap/RSS or page I/O.
struct ConversationEpisodeReadLimits final {
    std::size_t max_visited_records = 65536;
    std::size_t max_decoded_bytes = 200U * 1024U * 1024U;
    std::size_t max_output_bytes = 80U * 1024U * 1024U;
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
    /// Also refuses the entire search if any required Conversation read cannot
    /// be verified within the remaining shared source allowance.
    [[nodiscard]] ConversationEpisodeSearchResult search(const IConversationHistory&, const ConversationStoreAccess&,
        const std::vector<KnowledgeUnitId>& candidates, std::string_view query, const ConversationEpisodeSourceLimits&) const;
    /// Both source-specific and whole-operation allowances apply, without resets.
    [[nodiscard]] ConversationEpisodeSearchResult search(const IConversationHistory&, const ConversationStoreAccess&,
        const std::vector<KnowledgeUnitId>& candidates, std::string_view query,
        const ConversationEpisodeSourceLimits&, const ConversationEpisodeReadLimits&) const;
private:
    [[nodiscard]] ConversationEpisodeRead inspect_with_source_budget(const IConversationHistory&,
        const ConversationStoreAccess&, KnowledgeUnitId, bool historical, ConversationEpisodeSourceLimits*,
        mdbx_detail::DestinationReadBudget*) const;
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace agent_memory::experimental
#endif
#endif
