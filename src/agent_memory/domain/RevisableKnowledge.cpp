#include "RevisableKnowledge.hpp"

namespace agent_memory::revision {

bool operator==(const Space& a, const Space& b) noexcept {
    return a.instance == b.instance && a.scope == b.scope;
}

bool operator==(const Version& a, const Version& b) noexcept {
    return a.id == b.id && a.revision == b.revision && a.space == b.space;
}

bool operator==(const Cut& a, const Cut& b) noexcept {
    return a.space == b.space && a.sequence == b.sequence;
}

bool operator==(const ExternalRecord& a, const ExternalRecord& b) {
    return a.revision == b.revision && a.key == b.key;
}

bool operator==(const Account& a, const Account& b) { return a.key == b.key; }
bool operator==(const Entity& a, const Entity& b) { return a.key == b.key; }

bool operator==(const UnitVersion& a, const UnitVersion& b) noexcept {
    return a.scope == b.scope && a.id == b.id && a.revision == b.revision;
}

bool Validity::contains(Tick time) const noexcept {
    if (point) return start.bound == Bound::Known && start.tick == time;
    return (start.bound == Bound::Open || (start.bound == Bound::Known && time >= start.tick))
        && (end.bound == Bound::Open || (end.bound == Bound::Known && time < end.tick));
}

Validity Validity::at(Tick time) noexcept {
    return {Endpoint::known(time), Endpoint::known(time), true, Precision::Exact};
}

Validity Validity::between(Tick first, Tick excluded) noexcept {
    return {Endpoint::known(first), Endpoint::known(excluded), false, Precision::Exact};
}

} // namespace agent_memory::revision
