#include "RecallActivation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace agent_memory::revision {

namespace {

struct Basis final {
    std::array<double, 32> rate{}, weight{};

    explicit Basis(unsigned count) {
        const double step = 35.0 / count;
        for (unsigned i = 0; i < count; ++i) {
            rate[i] = std::exp(-32.0 + (i + 0.5) * step);
            weight[i] = step * std::sqrt(rate[i] / std::acos(-1.0)) * std::exp(-rate[i]);
        }
    }
};

const Basis& basis(SpacingWidth width) {
    switch (width) {
    case SpacingWidth::Eight: { static const Basis model(8); return model; }
    case SpacingWidth::Sixteen: { static const Basis model(16); return model; }
    case SpacingWidth::ThirtyTwo: { static const Basis model(32); return model; }
    default: throw std::invalid_argument("Unsupported spacing width");
    }
}

double seconds_since(std::uint64_t last, std::uint64_t now) {
    if (now < last) throw std::invalid_argument("Backward spacing time");
    return static_cast<double>(now - last) / 1000;
}

// At 2^53 a further coincident unit event would no longer be representable.
constexpr double maximum_mass = 9007199254740992.0;
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);

} // namespace

SpacingState::SpacingState(SpacingWidth width) : m_width(width) {
    (void)basis(width);
}

void SpacingState::used(std::uint64_t at_ms) {
    if (empty()) {
        m_mass.assign(static_cast<std::size_t>(m_width), 1.0);
    } else {
        const auto& model = basis(m_width);
        const auto age = seconds_since(m_last_ms, at_ms);
        std::array<double, 32> fresh{};
        for (std::size_t i = 0; i < m_mass.size(); ++i) {
            const auto prior = m_mass[i] * std::exp(-model.rate[i] * age);
            if (prior >= maximum_mass) throw std::overflow_error("Spacing mass overflow");
            fresh[i] = prior + 1;
        }
        std::copy_n(fresh.begin(), m_mass.size(), m_mass.begin());
    }
    m_last_ms = at_ms;
}

double SpacingState::strength(std::uint64_t now_ms) const {
    if (empty()) return 0;
    const auto age = seconds_since(m_last_ms, now_ms);
    const auto& model = basis(m_width);
    double sum = 0;
    for (std::size_t i = 0; i < m_mass.size(); ++i)
        sum += model.weight[i] * m_mass[i] * std::exp(-model.rate[i] * age);
    return sum;
}

std::string SpacingState::pack() const {
    if (empty()) return {};
    std::string bytes;
    bytes.reserve((m_mass.size() + 1) * 8);
    auto append = [&](std::uint64_t x) {
        for (auto i = 8; i; --i) bytes.push_back(static_cast<char>((x >> (8 * (i - 1))) & 255U));
    };
    append(m_last_ms);
    for (const auto& mass : m_mass) {
        std::uint64_t word;
        std::memcpy(&word, &mass, 8);
        append(word);
    }
    return bytes;
}

SpacingState SpacingState::unpack(SpacingWidth width, std::string_view bytes) {
    SpacingState state(width);
    if (bytes.empty()) return state;
    const auto count = static_cast<std::size_t>(width);
    if (bytes.size() != (count + 1) * 8) throw std::invalid_argument("Invalid spacing payload");
    auto next = [&] {
        std::uint64_t word = 0;
        for (const char c : bytes.substr(0, 8)) word = (word << 8) | static_cast<unsigned char>(c);
        bytes.remove_prefix(8);
        return word;
    };
    state.m_last_ms = next();
    state.m_mass.resize(count);
    double limit = maximum_mass;
    for (auto& mass : state.m_mass) {
        const auto word = next();
        std::memcpy(&mass, &word, 8);
        if (!(mass >= 1 && mass <= limit)) throw std::invalid_argument("Invalid spacing component");
        limit = mass;
    }
    return state;
}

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
