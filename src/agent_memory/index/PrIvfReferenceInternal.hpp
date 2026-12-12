#pragma once
#ifndef AGENT_MEMORY_HEADER_INDEX_PR_IVF_REFERENCE_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INDEX_PR_IVF_REFERENCE_INTERNAL_HPP_INCLUDED

#include <agent_memory/domain/ByteView.hpp>
#include <agent_memory/domain/SearchProjection.hpp>
#include <agent_memory/embedding/embedding_types.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace agent_memory::index_detail {

using PrIvfDigest = std::array<std::uint8_t, 32>;

// Fixed research profile: Original, FP32 inputs, binary64 cosine. This is
// not the durable exact raw-dot descriptor or a public persistence format.
struct PrIvfDescriptor final {
    std::string generation;
    ScopeId scope;
    std::string model;
    std::string recipe;
    std::uint32_t dimension = 0;
};

struct PrIvfBinding final {
    KnowledgeUnitId unit;
    ProjectionVersionRef projection;
    ResourceId resource;
    std::uint64_t resource_generation = 0;
    PrIvfDigest source_sha256{};
};

struct PrIvfRow final {
    PrIvfBinding binding;
    Embedding original;
};

struct PrIvfCell final {
    Embedding centroid;
    std::vector<std::uint32_t> ordinals;
};

struct PrIvfDataset final {
    PrIvfDescriptor descriptor;
    std::vector<PrIvfRow> rows;
    std::vector<PrIvfCell> cells;
};

struct PrIvfWorkLimits final {
    std::size_t centroids;
    std::size_t postings;
    std::size_t candidates;
};

// ExhaustiveInGeneration only establishes that all admitted generation rows
// were scored. A new canonical member need not exist in the generation.
enum class PrIvfReadStatus { ExhaustiveInGeneration, Approximate, BudgetExceeded, StaleBinding };

struct PrIvfHit final {
    PrIvfBinding binding;
    double score;
};

struct PrIvfRead final {
    PrIvfReadStatus status;
    std::size_t centroids_scored = 0;
    std::size_t postings_visited = 0;
    std::size_t candidates_scored = 0;
    std::vector<PrIvfHit> hits;
};

// Caller supplies a read-only canonical observation pinned for the call.
// The predicate covers full binding identity and lifecycle, not authority to
// disclose a hit; no storage or CAS access is provided by this component.
using PrIvfIsCurrent = std::function<bool(const PrIvfDescriptor&, const PrIvfBinding&)>;

// Internal, bounded fixture transport. No trainer, FAISS, selector or DBI.
[[nodiscard]] ByteBuffer freeze_pr_ivf_reference(const PrIvfDataset& dataset);

class PrIvfReferenceGeneration final {
public:
    // Validate the full payload against a trusted expected digest, descriptor,
    // and canonical observation before exposing a selectable generation.
    [[nodiscard]] static PrIvfReferenceGeneration reopen(
        ByteView bytes, std::size_t max_bytes, const PrIvfDigest& expected_digest,
        const PrIvfDescriptor& expected, const PrIvfIsCurrent& is_current);

    [[nodiscard]] PrIvfRead search(
        const Embedding& query, std::size_t probes, std::size_t limit,
        PrIvfWorkLimits budgets, const PrIvfIsCurrent& is_current) const;

private:
    explicit PrIvfReferenceGeneration(PrIvfDataset dataset);
    PrIvfDataset m_dataset;
};

} // namespace agent_memory::index_detail

#endif
