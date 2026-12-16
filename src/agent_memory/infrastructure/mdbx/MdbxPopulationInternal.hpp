#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_POPULATION_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_POPULATION_INTERNAL_HPP_INCLUDED

#include "MdbxKnowledgeUnitStore.hpp"
#include "MdbxAuthoritativeArticleHydration.hpp"
#if AGENT_MEMORY_HAS_MDBX
#include <mdbx_containers/KeyValueTable.hpp>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace agent_memory::population {

using Digest = std::array<std::uint8_t, 32>;
using Seq = std::uint64_t;
using Table = mdbxc::KeyValueTable<std::string, std::string>;

struct Stamp {
    Seq incarnation;
    Seq sequence;
    Seq count;
    Seq generation;
    Digest root;
    Digest scope;
    // Per-open identity, not a persisted field or an access grant. Keep
    // only the prefix object alive, never the connection or a read guard.
    std::shared_ptr<const std::string> origin;
};

struct Metrics {
    Seq primary_rows = 0;
    Seq indexed = 0;
    Seq nodes = 0;
    Seq batches = 0;
    Seq largest_batch_bytes = 0;
};

// Called only by the canonical store in the transaction owning this mutation.
void changed(Table& proof, const mdbxc::Transaction& tx, Seq predecessor,
             const KnowledgeUnitEnvelope* before, const KnowledgeUnitEnvelope* after);

// Only for verified members. Coverage includes dependent chunks; a single
// grant cannot authorize them for this profile, even for scoring.
[[nodiscard]] bool single_original(const KnowledgeUnitEnvelope& member) noexcept;

// Internal Original/Chunk covering index. A successful comparison does not
// authorize the source, certify an ANN route, or replace root hydration.
class Population final {
public:
    using Next = std::function<std::optional<KnowledgeUnitEnvelope>()>;
    Population(std::shared_ptr<MdbxStorageContext> context, const std::string& prefix);

    // Independent physical census and actual index input. Staging is invisible
    // until the last transaction. Never reuse an incarnation after restore.
    Metrics bootstrap(Seq incarnation, const std::vector<ScopeId>& scopes, const Next& next);

    [[nodiscard]] Stamp current(const ScopeId& scope, Seq incarnation,
        const mdbxc::Transaction& read, mdbxc::ReadBudget& budget) const;

    [[nodiscard]] std::optional<KnowledgeUnitEnvelope> member(const Stamp& approved,
        const ScopeId& scope, KnowledgeUnitId id, const mdbxc::Transaction& read,
        mdbxc::ReadBudget& budget) const;

    // One ascending window, 1..256 distinct IDs. An empty slot proves
    // absence from this scope. An incomplete read refuses the whole window.
    [[nodiscard]] std::vector<std::optional<KnowledgeUnitEnvelope>> members(
        const Stamp& approved, const ScopeId& scope, const std::vector<KnowledgeUnitId>& ids,
        const mdbxc::Transaction& read, mdbxc::ReadBudget& budget) const;

    // Separate one-evidence profile, never a search result or a K shortcut.
    // The host binds an access decision over the operation, before discovery
    // and after the authoritative read. No live-revocation guarantee.
    [[nodiscard]] std::string open_original(Stamp approved, ScopeId scope,
        KnowledgeUnitId id, Seq revision, MdbxAuthoritativeArticleHydrationOptions source,
        const std::function<bool(const ScopeId&, KnowledgeUnitId, Seq)>& allowed,
        mdbxc::ReadBudget& budget) const;

    // Replay a bounded contiguous prefix. A partial catch-up never reads current.
    Seq advance(const ScopeId& scope, Seq incarnation, Seq maximum);
    Seq compact(const ScopeId& scope, Seq incarnation, Seq maximum);

private:
    std::shared_ptr<mdbxc::Connection> connection;
    const std::shared_ptr<const std::string> table_prefix;
    Table primary;
    Table proof;
};

} // namespace agent_memory::population

#endif // AGENT_MEMORY_HAS_MDBX
#endif
