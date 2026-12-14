#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_EXACT_INDEX_GENERATION_STORE_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_EXACT_INDEX_GENERATION_STORE_INTERNAL_HPP_INCLUDED

#include "MdbxExactIndexGenerationStore.hpp"

#if AGENT_MEMORY_HAS_MDBX
#include <cstddef>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>

namespace mdbxc {
class Transaction;
}

namespace agent_memory {

// Detached evidence for an internal coordinator, not a releasable reply.
// The retained count and frontier describe only the selected generation.
// The frontier hashes canonical bindings, not the retained FP32 coordinates.
struct MdbxExactDotCapture final {
    std::string generation_id;
    std::string source_frontier;
    std::size_t retained_count = 0;
    std::size_t generation_payload_bytes = 0;
    std::vector<ExactIndexHit> canonically_admitted;
};

class MdbxExactDotReadBudgetExceeded final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct MdbxExactDotExpectedMember final {
    const KnowledgeUnitEnvelope& unit;
    const SearchProjection& original;
};

struct MdbxExactDotPopulationLimits final {
    std::size_t generation_payload_bytes;
    std::size_t binding_input_bytes;
    std::size_t score_coordinates;
};

struct MdbxExactDotPopulationHit final {
    KnowledgeUnitId unit;
    double score;
};

struct MdbxExactDotPopulationCapture final {
    std::string generation_id;
    std::string source_frontier;
    std::size_t retained_count;
    std::size_t generation_payload_bytes;
    std::size_t binding_input_bytes;
    std::size_t scored_coordinates;
    std::vector<MdbxExactDotPopulationHit> hits;
};

struct MdbxExactDotReadAccess final {
    [[nodiscard]] static bool matches_namespace(
        const MdbxExactIndexGenerationStore& store,
        const MdbxStorageContext& context,
        std::string_view table_prefix,
        std::string_view index_name);

    // Caller owns the active same-thread, same-environment read transaction.
    // This reads the selected generation and its canonical bindings in T0.
    // No new transaction, authority callback, CAS read or result limit.
    // The literal byte budget covers values for the selector, descriptor,
    // progress, completion and retained rows, before copying or decoding.
    // It does not cover canonical reads, keys or memory overhead.
    // Over-budget data throws MdbxExactDotReadBudgetExceeded. Malformed
    // in-budget values and lifecycle failures remain IndexGenerationError.
    // Authority, declared-universe coverage and release validation belong to
    // the coordinator; canonical admission alone proves none of them.
    [[nodiscard]] static MdbxExactDotCapture capture(
        const MdbxExactIndexGenerationStore& store,
        const mdbxc::Transaction& transaction,
        const ExactIndexSpaceDescriptor& expected,
        const std::vector<float>& query,
        std::size_t max_generation_payload_bytes);

    // The coordinator keeps the evidence alive, supplies the expected current
    // population from the same transaction/namespace (including independent
    // proof of active publication/manifest for every member), and establishes
    // the authorized subset. The selected store must match that namespace.
    // Check every retained member's complete v1 binding before scoring any
    // eligible member. No extra canonical lookups, policy callback or early K.
    // The byte limits cover generation values as above and the variable-length
    // binding inputs compared/encoded here; they do not cover upstream reads.
    // This verifies equality to the supplied population; it does not prove
    // coverage of the intended universe, active manifests, authority, CAS or T1.
    // A nonempty approved generation must equal the T0 selector before any
    // retained row is read; a different selector raises Conflict.
    [[nodiscard]] static MdbxExactDotPopulationCapture capture_population(
        const MdbxExactIndexGenerationStore& store,
        const mdbxc::Transaction& transaction,
        std::string_view table_prefix,
        const ExactIndexSpaceDescriptor& expected,
        const std::vector<float>& query,
        const std::map<KnowledgeUnitId, MdbxExactDotExpectedMember>& population,
        const std::set<KnowledgeUnitId>& eligible,
        MdbxExactDotPopulationLimits limits,
        std::string_view approved_generation = {});
};

} // namespace agent_memory
#endif
#endif
