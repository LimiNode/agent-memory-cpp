#pragma once
#ifndef AGENT_MEMORY_HEADER_RETRIEVAL_SOURCE_TRUST_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_RETRIEVAL_SOURCE_TRUST_HPP_INCLUDED

/// \file SourceTrust.hpp
/// \brief Contextual, non-authoritative preference over an admitted R1 answer.

#include <agent_memory/storage/RevisionStore.hpp>

namespace agent_memory::revision {

/// A host assessment for one exact finding under one policy. Confidence is
/// optional and descriptive; it never votes or overrides priority or truth.
struct SourceAssessment final {
    std::optional<std::int32_t> priority;
    std::optional<double> confidence;
    std::uint32_t reason = 0;
    /// Optional host-attested observation family, not a document or user ID.
    /// Equal nonempty families indicate copying/shared lineage, not votes.
    std::string lineage;
};

enum class Independence { Unknown, Dependent, Independent };

struct SourcePolicy final {
    /// Must be the live RevisionStore::policy(). Advance on policy changes.
    std::uint64_t revision = 0;
    std::size_t max_positions = 64;
    /// Receives only admitted findings with exact grounds. The host can
    /// inspect predicate, subject, context, effective time and attribution.
    std::function<SourceAssessment(const Selector&, Tick, const Finding&)> assess;
};

struct SourcePosition final {
    Version version;
    bool rebuttal = false;
    SourceAssessment assessment;
};

struct SourceDecision final {
    Answer answer;
    Cut frontier;
    std::uint64_t policy = 0;
    std::vector<SourcePosition> positions;
    /// Index into positions, not a replacement answer. May be a rebuttal.
    /// Absent on ties, partial assessments and unknown evidence.
    std::optional<std::size_t> preferred;
};

/// One authorized resolution, then host policy outside the store lock. Reject
/// frontier changes during assessment. No stored truth or access change.
[[nodiscard]] SourceDecision assess_sources(const RevisionStore&, const Selector&,
                                            const Read&, const SourcePolicy&);

/// Explicit host evidence of independence is required even for different
/// families. A shared family or the same version cannot corroborate itself.
[[nodiscard]] Independence independence(const SourcePosition&, const SourcePosition&,
                                        bool independently_attested = false) noexcept;

} // namespace agent_memory::revision

#endif
