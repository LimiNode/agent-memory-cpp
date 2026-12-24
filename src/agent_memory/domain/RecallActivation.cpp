#include "RecallActivation.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace agent_memory::revision {

static bool valid_usage(const UsageStats& u, std::uint64_t time) {
    auto valid = [&](std::optional<std::uint64_t> t) {
        return !t || (u.since_ms <= *t && *t <= time);
    };
    return u.since_ms <= time && valid(u.last_delivery) && valid(u.last_use) && valid(u.last_reinforcement)
        && (u.uses != 0) == u.last_use.has_value()
        && (u.reinforcements != 0) == u.last_reinforcement.has_value();
}

bool UsageStats::record(UsageEvent event, std::uint64_t at) noexcept {
    if (!valid_usage(*this, at)) return false;
    switch (event) {
    case UsageEvent::Delivered:
        last_delivery = at;
        return true;
    case UsageEvent::Used:
        if (uses == std::numeric_limits<std::uint64_t>::max()) return false;
        ++uses;
        last_use = at;
        return true;
    case UsageEvent::Reinforced:
        if (reinforcements == std::numeric_limits<std::uint64_t>::max()) return false;
        ++reinforcements;
        last_reinforcement = at;
        return true;
    }
    return false;
}

double decay_factor(const DecayPolicy& p, std::uint64_t elapsed) {
    const auto weight = [](double x) { return x >= 0 && x <= 1000000; };
    const auto unit = [](double x) { return x >= 0 && x <= 1; };
    if (!weight(p.use_boost) || !weight(p.reinforcement_boost)
        || !weight(p.importance_boost) || !weight(p.max_boost)
        || !unit(p.cooldown_factor) || !unit(p.self_echo_factor)
        || !std::isfinite(p.half_life_ms) || p.half_life_ms < 0
        || (p.half_life_ms == 0 && p.mode != DecayMode::None))
        throw std::invalid_argument("Invalid recall policy");
    if (p.mode == DecayMode::None) return 1;
    const auto age = static_cast<double>(elapsed) / p.half_life_ms;
    switch (p.mode) {
    case DecayMode::Linear: return std::max(0.0, 1.0 - 0.5 * age);
    case DecayMode::Exponential: return std::exp2(-age);
    case DecayMode::Logistic: {
        const double tail = std::exp(-std::log(3.0) * age);
        return (2.0 * tail) / (1.0 + tail);
    }
    default: throw std::invalid_argument("Unknown decay mode");
    }
}

RecallScore recall_score(const DecayPolicy& p, const RecallSignal& s, std::uint64_t now, double base) {
    const auto& u = s.usage;
    if (!std::isfinite(base) || base < 0 || !valid_usage(u, now)
        || !(s.importance >= 0 && s.importance <= 1))
        throw std::invalid_argument("Invalid recall inputs");
    RecallScore score;
    auto last = std::max(u.last_use.value_or(u.since_ms), u.last_reinforcement.value_or(u.since_ms));
    score.decay = decay_factor(p, now - last);
    score.boost = std::min(p.max_boost, p.use_boost * std::log1p(static_cast<double>(u.uses))
        + p.reinforcement_boost * std::log1p(static_cast<double>(u.reinforcements))
        + p.importance_boost * s.importance);
    if (u.last_delivery && now - *u.last_delivery < p.cooldown_ms)
        score.suppression = p.cooldown_factor;
    if (s.self_echo) score.suppression *= p.self_echo_factor;
    score.value = (base * score.decay + score.boost) * score.suppression;
    return score;
}

} // namespace agent_memory::revision
