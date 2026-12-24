#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_COMPACT_DIRECTORY_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_COMPACT_DIRECTORY_INTERNAL_HPP_INCLUDED

#include "MdbxStorageContext.hpp"

#if AGENT_MEMORY_HAS_MDBX
#include <agent_memory/domain/KnowledgeUnit.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace agent_memory::compact_directory {

using Digest = std::array<std::uint8_t, 32>;
using Id = std::uint32_t;
using Rows = std::function<std::string(Id layer, Id ordinal)>;

// Only an observed forward gap is a contention outcome. A damaged block,
// lost selector, regressing snapshot or provider error is not a retry.
struct CommitGap final : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Layer {
    Digest representation;
    Id width;
    Id group;
};

struct Layout {
    Digest index;
    Digest incarnation;
    Id capacity;
    Id retained;
    std::vector<Layer> layers;
};

struct Ref {
    Id epoch;
    Digest digest;
};

struct Seal {
    Digest layout;
    Id generation;
    std::vector<Ref> roots;
    std::uint64_t publication;
};

struct Work {
    std::uint64_t values = 0;
    std::uint64_t reads = 0;
    std::uint64_t writes = 0;
    std::uint64_t batches = 0;
    std::size_t largest_batch = 0;
    std::uint64_t hits = 0;
};

class Directory;

// One closed profile: Original active Chunks in one scope. Model and recipe
// identify immutable artifacts, not mutable filenames or caller callbacks.
// The physical order is slot -> canonical ID, not sorted document order.
class ChunkInputs final {
    friend class Directory;
    ChunkInputs() = default;
    std::weak_ptr<MdbxStorageContext> opening;
    std::string prefix;
    std::string directory;
    std::array<std::uint64_t, 3> modifications{};
    Id size = 0;
    Digest index{};
public:
    [[nodiscard]] static ChunkInputs inspect(
        const std::shared_ptr<MdbxStorageContext>& context, const std::string& prefix,
        const mdbxc::KeyValueTable<std::string, std::string>& units,
        const mdbxc::KeyValueTable<std::string, std::string>& projections,
        const mdbxc::KeyValueTable<std::string, std::string>& manifests,
        const ScopeId& scope, const std::vector<KnowledgeUnitId>& order,
        const Digest& recipe, const Digest& model, mdbxc::ReadBudget& budget);
    [[nodiscard]] Digest index_id() const noexcept { return index; }
};

// Process-local and inseparable from the approving opening. No borrowed views,
// mutable callbacks or transactions survive the preparation.
class Renewal final {
    friend class Directory;
    Renewal() = default;
    std::weak_ptr<MdbxStorageContext> opening;
    std::string directory;
    Seal previous{};
    std::uint64_t snapshot = 0;
    std::array<std::uint64_t, 3> source_versions{};
    std::uint64_t directory_version = 0;
};

struct PublicationTime {
    std::uint64_t wait_ns = 0;
    std::uint64_t hold_ns = 0;
};

// Process-local proof of a committed stage. Never deserialize from user bytes.
class Certificate {
    friend class Directory;
    Certificate() = default;
    std::weak_ptr<mdbxc::Connection> opening;
    std::string name;
    std::uint64_t snapshot = 0;
    Seal seal{};
};

// Not shared between threads. Holds verified owned directory bytes, never leaves.
class Cache {
    friend class Directory;
    std::string root;
    std::size_t limit;
    std::size_t used = 0;
    std::unordered_map<std::uint64_t, std::string> pages;
public:
    explicit Cache(std::size_t bytes) : limit(bytes) {}
    [[nodiscard]] std::size_t payload_bytes() const noexcept { return used; }
    [[nodiscard]] std::size_t entries() const noexcept { return pages.size(); }
};

class Directory final {
public:
    Directory(std::shared_ptr<MdbxStorageContext> context, std::string prefix, Layout layout);

    // Independent sources: build input vs authoritative rows in physical order.
    Seal stage(const Rows& source, Work& work);
    Certificate certify(Seal staged, const Rows& authoritative, Work& work) const;
    Seal activate(const Certificate& proof);
    Seal revalidate(const Seal& approved, Work& work);
    // Narrower fence only for an externally approved ChunkInputs layout.
    // Re-present the currently authorized immutable inputs at publication.
    [[nodiscard]] Renewal prepare_refresh(Seal approved, const ChunkInputs& inputs,
                                          mdbxc::ReadBudget& budget, Work& work) const;
    [[nodiscard]] Seal publish_refresh(const Renewal& proof, const ChunkInputs& current,
                                       Work& work, PublicationTime* time = nullptr);
    // Require one row per representation. Retain the old path for
    // byte-identical layers. A failure in a later layer rolls back all.
    Seal replace(const Seal& approved, Id ordinal, const std::vector<std::string_view>& rows, Work& work);

    // Sorted unique ordinals; no partial output. Caller may retain a read
    // transaction across several layers. Budget is cumulative across calls.
    [[nodiscard]] std::string read(const mdbxc::Transaction& txn, const Seal& approved,
        Id layer, const std::vector<Id>& ordinals, mdbxc::ReadBudget& budget,
        Work& work, Cache* cache = nullptr) const;

private:
    using Table = mdbxc::KeyValueTable<std::string, std::string>;
    std::shared_ptr<MdbxStorageContext> opening;
    std::shared_ptr<mdbxc::Connection> connection;
    Layout shape;
    Digest identity;
    std::string name;
    Table table;

    Id count(Id layer, Id level) const;
    Id height(Id layer) const;
    Id width(Id layer, Id level, Id index) const;
    std::string key(Id layer, Id level, Id index, Id epoch) const;
    std::string selector(const Seal& seal) const;
    void pin(const mdbxc::Transaction& txn, const Seal& seal, mdbxc::ReadBudget& budget) const;
    void check_inputs(const ChunkInputs& inputs, const mdbxc::Transaction& txn) const;
    void walk(const mdbxc::Transaction& txn, const Seal& approved,
              mdbxc::ReadBudget& budget, Work& work) const;
    std::string block(const mdbxc::Transaction& txn, Id layer, Id level, Id index,
        const Ref& ref, mdbxc::ReadBudget& budget, Work& work) const;
};

} // namespace agent_memory::compact_directory

#endif // AGENT_MEMORY_HAS_MDBX
#endif
