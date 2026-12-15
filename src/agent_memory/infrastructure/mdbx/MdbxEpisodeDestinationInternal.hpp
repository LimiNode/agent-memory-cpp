#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_EPISODE_DESTINATION_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_EPISODE_DESTINATION_INTERNAL_HPP_INCLUDED

#include "MdbxBoundedDestinationReadInternal.hpp"
#include <agent_memory/lexical/StandardTokenizer.hpp>
#include <agent_memory/storage/EpisodeMemory.hpp>

#include <algorithm>
#include <array>
#include <set>
#include <stdexcept>
#include <utility>

namespace agent_memory::experimental::episode_detail {

inline constexpr std::size_t kMaxBody = 1024;
using Digest = std::array<std::uint8_t, 32>;

struct BindingReader final {
    const ByteBuffer& bytes;
    std::size_t cursor = 0;
    [[nodiscard]] ByteView take(std::size_t);
    [[nodiscard]] std::uint64_t take_number();
    [[nodiscard]] std::string take_field(std::size_t limit);
};

void number(ByteBuffer&, std::uint64_t);
void field(ByteBuffer&, std::string_view);
void field(ByteBuffer&, ByteView);
[[nodiscard]] Digest digest(ByteView);
[[nodiscard]] Digest identity(const ScopeId&, std::string_view, const DerivedDirectEvidence&);
[[nodiscard]] ContentHash short_hash(const Digest&);
[[nodiscard]] bool same_input(const DerivedDirectInput&, const DerivedDirectInput&);

struct SourceRefusal final { EpisodeReadStatus status; };

struct Recipe final {
    KnowledgeUnitKind kind;
    std::string_view id;
    std::string_view publication_namespace;
    std::size_t min_inputs;
    std::size_t max_inputs;
    std::size_t input_stride;
};

struct StoredEpisode final {
    DerivedPublicationRequest request;
    ContentHash key_hash;
};

struct StoredEpisodeRead final {
    EpisodeReadStatus status = EpisodeReadStatus::Unavailable;
    std::optional<StoredEpisode> episode;
};

/// Internal test seam. Interruptions at these points must roll back the entire write.
enum class WriteStage { Unit, Projection, Body, Manifest, Marker };
using WriteProbe = void (*)(WriteStage);

/// One shared destination boundary; owns no source reader and uses no native operations.
class EpisodeDestination final {
public:
    EpisodeDestination(std::shared_ptr<MdbxStorageContext>, const std::string&, WriteProbe = nullptr);
    [[nodiscard]] KnowledgeUnitId publish(const Recipe&, const ScopeId&, std::string body,
        DerivedDirectEvidence, std::uint64_t generation, const Digest* selection = nullptr);
    [[nodiscard]] StoredEpisodeRead read(const Recipe&, const ScopeId&, KnowledgeUnitId,
        mdbx_detail::DestinationReadBudget&, bool selection_keyed = false) const;
private:
    std::shared_ptr<MdbxStorageContext> m_context;
    MdbxKnowledgeUnitTypedStore m_units;
    MdbxProjectionStore m_projections;
    MdbxDerivedPublicationStore m_publications;
    WriteProbe m_probe;
};

template<class Result, class Inspect>
Result search_window(const std::vector<KnowledgeUnitId>& candidates, std::string_view query,
    EpisodeReadStatus eligible, Inspect inspect) {
    if (candidates.size() > 16 || query.empty() || query.size() > 256)
        throw std::invalid_argument("episode query exceeds candidate or text limit");
    StandardTokenizer tokenizer;
    const auto words = tokenizer.tokenize(query);
    if (words.empty()) return {EpisodeSearchStatus::Complete, {}};
    Result result{EpisodeSearchStatus::Complete, {}};
    std::set<KnowledgeUnitId> seen;
    for (const auto id : candidates) {
        if (!seen.insert(id).second) continue;
        auto candidate = inspect(id);
        if (candidate.status == EpisodeReadStatus::Stale || candidate.status == EpisodeReadStatus::NotFound ||
            candidate.status == EpisodeReadStatus::Denied) continue;
        if (candidate.status != eligible || !candidate.hit) return {};
        const auto body = tokenizer.tokenize(candidate.hit->body);
        if (std::all_of(words.tokens.begin(), words.tokens.end(), [&](const Token& query_word) {
            return std::any_of(body.tokens.begin(), body.tokens.end(), [&](const Token& term) {
                return term.text == query_word.text;
            });
        })) result.hits.push_back(std::move(*candidate.hit));
    }
    return result;
}

} // namespace agent_memory::experimental::episode_detail
#endif
