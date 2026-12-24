#pragma once
#ifndef AGENT_MEMORY_HEADER_DOMAIN_RECALL_ACTIVATION_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_DOMAIN_RECALL_ACTIVATION_HPP_INCLUDED

/// \file RecallActivation.hpp
/// \brief Optional, host-scoped recall scoring for already admitted records.

#include <agent_memory/domain/RevisableKnowledge.hpp>

namespace agent_memory::revision {

enum class DecayMode { None, Linear, Exponential, Logistic };
enum class UsageEvent { Delivered, Used, Reinforced };

struct DecayPolicy final {
    DecayMode mode = DecayMode::None;
    double half_life_ms = 0;
    double use_boost = 0;
    double reinforcement_boost = 0;
    double importance_boost = 0;
    double max_boost = 1;
    std::uint64_t cooldown_ms = 0;
    double cooldown_factor = 1;
    double self_echo_factor = 1;
};

/// One host-owned record for one audience and exact version. Serialize
/// read-modify-write externally. Never infer usage from a search result.
struct UsageStats final {
    std::uint64_t since_ms = 0;
    std::uint64_t uses = 0;
    std::uint64_t reinforcements = 0;
    std::optional<std::uint64_t> last_delivery;
    std::optional<std::uint64_t> last_use;
    std::optional<std::uint64_t> last_reinforcement;

    /// Rejects backward time and counter overflow without changing state.
    [[nodiscard]] bool record(UsageEvent, std::uint64_t at_ms) noexcept;
};

struct RecallSignal final {
    UsageStats usage;
    double importance = 0;
    bool self_echo = false;
};

struct RecallScore final {
    double decay = 1;
    double boost = 0;
    double suppression = 1;
    double value = 0;
};

/// Throws std::invalid_argument on invalid parameters, time or signal.
[[nodiscard]] double decay_factor(const DecayPolicy&, std::uint64_t elapsed_ms);
[[nodiscard]] RecallScore recall_score(const DecayPolicy&, const RecallSignal&,
                                       std::uint64_t now_ms, double nonnegative_base);

/// Immutable per-request snapshot. The host retains it across continuations
/// and drops it on reset or erasure. Functions must be pure, local and
/// non-reentrant. They receive only authorized, eligible versions.
struct RecallProfile final {
    Cut frontier;
    std::string audience;
    std::uint64_t generation = 0;
    std::uint64_t now_ms = 0;
    DecayPolicy policy;
    std::function<std::optional<RecallSignal>(const Version&)> signal;
    /// Optional host customization after decay/boost, before suppression.
    std::function<double(const Version&, const RecallSignal&, double)> adjust;
};

} // namespace agent_memory::revision

#endif
