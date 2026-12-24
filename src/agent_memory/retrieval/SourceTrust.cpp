#include "SourceTrust.hpp"

#include <utility>

namespace agent_memory::revision {

Independence independence(const SourcePosition& a, const SourcePosition& b, bool attested) noexcept {
    if (a.version == b.version) return Independence::Dependent;
    const auto& left = a.assessment.lineage;
    const auto& right = b.assessment.lineage;
    if (left.empty() || right.empty()) return Independence::Unknown;
    if (left == right) return Independence::Dependent;
    return attested ? Independence::Independent : Independence::Unknown;
}

SourceDecision assess_sources(const RevisionStore& store, const Selector& selector, const Read& read,
                              const SourcePolicy& policy) {
    auto refuse = [](Status status) {
        SourceDecision result;
        result.answer.status = status;
        return result;
    };
    if (!policy.assess || !policy.revision) return refuse(Status::Invalid);
    SourceDecision result;
    result.frontier = store.cut();
    result.policy = store.policy();
    if (result.policy != policy.revision) return refuse(Status::Stale);
    result.answer = store.resolve(selector, read);
    if (result.answer.status != Status::Ok) return refuse(result.answer.status);
    if (result.answer.findings.size() > policy.max_positions
        || result.answer.rebuttals.size() > policy.max_positions - result.answer.findings.size())
        return refuse(Status::Exhausted);
    if (!(store.cut() == result.frontier)) return refuse(Status::Stale);

    bool complete = true, tied = false;
    std::optional<std::int32_t> highest;
    auto append = [&](const std::vector<Finding>& findings, bool negative) {
        for (const auto& f : findings) {
            auto a = policy.assess(selector, read.valid_at, f);
            if ((a.confidence && !(*a.confidence >= 0.0 && *a.confidence <= 1.0))
                || (a.priority && !a.reason) || a.lineage.size() > 256)
                return false;
            if (!a.priority) complete = false;
            else if (!highest || *a.priority > *highest) {
                highest = a.priority;
                result.preferred = result.positions.size();
                tied = false;
            } else if (*a.priority == *highest) tied = true;
            result.positions.push_back({f.record.version, negative, std::move(a)});
        }
        return true;
    };
    if (!append(result.answer.findings, false) || !append(result.answer.rebuttals, true))
        return refuse(Status::Invalid);
    if (!complete || tied) result.preferred.reset();
    if (!(store.cut() == result.frontier)) return refuse(Status::Stale);
    return result;
}

} // namespace agent_memory::revision
