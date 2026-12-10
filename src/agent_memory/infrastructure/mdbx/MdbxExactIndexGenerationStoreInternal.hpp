#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_EXACT_INDEX_GENERATION_STORE_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_EXACT_INDEX_GENERATION_STORE_INTERNAL_HPP_INCLUDED

#include "MdbxExactIndexGenerationStore.hpp"

#if AGENT_MEMORY_HAS_MDBX
#include <cstddef>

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
    std::vector<ExactIndexHit> canonically_admitted;
};

struct MdbxExactDotReadAccess final {
    // Caller owns the active same-thread, same-environment read transaction.
    // This reads the selected generation and its canonical bindings in T0.
    // No new transaction, authority callback, CAS read or result limit.
    // Authority, declared-universe coverage and release validation belong to
    // the coordinator; canonical admission alone proves none of them.
    [[nodiscard]] static MdbxExactDotCapture capture(
        const MdbxExactIndexGenerationStore& store,
        const mdbxc::Transaction& transaction,
        const ExactIndexSpaceDescriptor& expected,
        const std::vector<float>& query);
};

} // namespace agent_memory
#endif
#endif
