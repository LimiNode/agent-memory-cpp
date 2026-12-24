#include "RevisionInternal.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <tuple>

namespace agent_memory::revision::detail {

bool source(const Target& t) {
    return std::holds_alternative<EntryRef>(t) || std::holds_alternative<ExternalRecord>(t)
        || std::holds_alternative<UnitVersion>(t);
}

// The same logical observation is never created twice. Candidate lookup
// ignores the representation revision; final selection still compares it.
Target lineage(Target t) {
    if (auto* ref = std::get_if<EntryRef>(&t)) ref->revision = EventRevision{std::uint64_t{1}};
    if (auto* ref = std::get_if<ExternalRecord>(&t)) ref->revision = 1;
    if (auto* ref = std::get_if<UnitVersion>(&t)) ref->revision = 1;
    return t;
}

bool party(const Target& t) {
    return std::holds_alternative<ActorRef>(t) || std::holds_alternative<Entity>(t);
}

bool TargetOrder::operator()(const Target& a, const Target& b) const {
    if (a.index() != b.index()) return a.index() < b.index();
    return std::visit([&](const auto& x) {
        using T = std::decay_t<decltype(x)>;
        const auto& y = std::get<T>(b);
        if constexpr (std::is_same_v<T, EntryRef> || std::is_same_v<T, ActorRef>) {
            return x < y;
        } else if constexpr (std::is_same_v<T, Version>) {
            return std::tie(x.space.instance, x.space.scope, x.id, x.revision)
                < std::tie(y.space.instance, y.space.scope, y.id, y.revision);
        } else if constexpr (std::is_same_v<T, UnitVersion>) {
            return std::make_tuple(x.scope, x.id.value(), x.revision)
                < std::make_tuple(y.scope, y.id.value(), y.revision);
        } else {
            if constexpr (std::is_same_v<T, ExternalRecord>) {
                if (x.revision != y.revision) return x.revision < y.revision;
            }
            return serialize_external_object_ref_bytes(x.key) < serialize_external_object_ref_bytes(y.key);
        }
    }, a);
}

bool valid(const Target& t, const Space& space) {
    if (t.valueless_by_exception()) return false;
    return std::visit([&](const auto& x) {
        using T = std::decay_t<decltype(x)>;
        if constexpr (std::is_same_v<T, EntryRef>) {
            return is_valid_entry_ref(x);
        } else if constexpr (std::is_same_v<T, ActorRef>) {
            return is_valid_actor_ref(x);
        } else if constexpr (std::is_same_v<T, Version>) {
            return x.space == space && !x.id.empty() && !x.revision.empty();
        } else if constexpr (std::is_same_v<T, UnitVersion>) {
            return x.scope == space.scope && !x.id.empty() && x.revision > 0;
        } else if constexpr (std::is_same_v<T, ExternalRecord>) {
            return x.revision && is_valid_external_object_ref(x.key);
        } else {
            return is_valid_external_object_ref(x.key);
        }
    }, t);
}

static bool valid_endpoint(Endpoint e) {
    return e.bound == Bound::Known || (e.tick == 0 && (e.bound == Bound::Open || e.bound == Bound::Unknown));
}

static bool valid_period(Validity v) {
    if (!valid_endpoint(v.start) || !valid_endpoint(v.end) || v.precision > Precision::Year) return false;
    bool closed = v.start.bound == Bound::Known && v.end.bound == Bound::Known;
    if (v.point) return closed && v.start.tick == v.end.tick && v.precision == Precision::Exact;
    return !closed || v.start.tick < v.end.tick;
}

bool policy_bound(const Content& c) { return c.kind == Kind::Projection; }

bool valid(const Content& c, const Space& space) {
    if (c.kind > Kind::Projection || c.role > Role::Participant || c.cardinality > Cardinality::Exclusive
        || !valid(c.target, space) || !valid_period(c.valid) || c.access.empty()
        || c.access.size() > 256 || c.topic.size() > 256 || c.context.size() > 256
        || c.property.size() > 256 || c.text.size() > kMaxConversationTextBytes
        || (c.artifact && (c.artifact->empty() || c.artifact->value().size() > 512))
        || c.embedding.size() > 4096 || c.embedding_recipe.size() > 256
        || c.embedding.empty() != c.embedding_recipe.empty() || c.alternatives.size() > 64) return false;
    const auto* subject = std::get_if<Version>(&c.target);
    const auto* object = c.object ? std::get_if<Version>(&*c.object) : nullptr;
    if (c.object && (!valid(*c.object, space) || (!party(*c.object)
        && !(object && c.role == Role::Property && !c.property.empty())))) return false;
    if ((subject || object) && c.alternatives.empty()) return false;
    if (c.account && (c.kind != Kind::Observation || !is_valid_external_object_ref(c.account->key))) return false;
    if (c.kind == Kind::Observation && !source(c.target)) return false;
    if (c.preserve_source && c.kind != Kind::Observation) return false;
    if (c.kind != Kind::Claim && (c.role != Role::Property || c.object)) return false;
    if (c.role == Role::Same && (!party(c.target) || !c.object || c.target == *c.object
        || c.cardinality != Cardinality::Many || !c.property.empty())) return false;
    if (c.kind == Kind::Claim && c.role != Role::Property && !c.object) return false;
    if (c.coverage && (!(c.coverage->space == space) || c.coverage->topic.empty()
        || c.coverage->topic.size() > 256 || c.coverage->topic == c.topic)) return false;
    if (c.kind == Kind::Projection && (c.alternatives.size() > 1
        || (c.alternatives.empty() && !c.coverage))) return false;
    if (c.kind == Kind::Claim && c.alternatives.empty() && !c.coverage) return false;
    if ((c.kind == Kind::Observation || c.kind == Kind::Rule || c.kind == Kind::Context
         || c.kind == Kind::Evidence) && (!c.alternatives.empty() || c.coverage)) return false;
    for (const auto& proof : c.alternatives) {
        if (proof.empty() || proof.size() > 64) return false;
        if ((subject && std::find(proof.begin(), proof.end(), *subject) == proof.end())
            || (object && std::find(proof.begin(), proof.end(), *object) == proof.end())) return false;
        Ids distinct;
        for (const auto& v : proof) {
            if (!(v.space == space) || !v.id.value() || v.revision.empty() || !distinct.insert(v.id).second) return false;
        }
    }
    return std::all_of(c.embedding.begin(), c.embedding.end(), [](float f) { return std::isfinite(f); })
        && (c.embedding.empty() || std::any_of(c.embedding.begin(), c.embedding.end(),
                                              [](float f) { return f != 0; }));
}

bool same_selector(const Content& a, const Content& b) {
    return a.target == b.target && a.role == b.role && a.property == b.property && a.context == b.context;
}

bool matches(const Content& c, const Selector& s) {
    return c.kind == Kind::Claim && c.target == s.target && c.role == s.role
        && c.context == s.context && c.property == s.property;
}

bool same(const Content& a, const Content& b) {
    const auto& x = a.valid;
    const auto& y = b.valid;
    return a.kind == b.kind && same_selector(a, b) && a.object == b.object
        && a.cardinality == b.cardinality && a.account == b.account && a.observed_at == b.observed_at
        && x.start.bound == y.start.bound && x.start.tick == y.start.tick && x.end.bound == y.end.bound
        && x.end.tick == y.end.tick && x.point == y.point && x.precision == y.precision
        && a.text == b.text && a.artifact == b.artifact && a.embedding == b.embedding && a.access == b.access && a.topic == b.topic
        && a.preserve_source == b.preserve_source && a.embedding_recipe == b.embedding_recipe
        && a.alternatives == b.alternatives && a.coverage.has_value() == b.coverage.has_value()
        && (!a.coverage || (a.coverage->space == b.coverage->space && a.coverage->topic == b.coverage->topic
                            && a.coverage->sequence == b.coverage->sequence));
}

template<class Map, class Key>
static void posting(Map& map, const Key& key, RecordId id, bool add) {
    if (add) {
        map[key].insert(id);
    } else {
        const auto it = map.find(key);
        if (it != map.end()) {
            it->second.erase(id);
            if (it->second.empty()) map.erase(it);
        }
    }
}

void Index::change(const Slot& slot, bool add) {
    const auto id = slot.head.version.id;
    const auto& c = slot.head.content;
    posting(subjects, lineage(c.target), id, add);
    if (slot.head.use >= Use::Erased) return;
    if (!add) with_history.erase(id);
    else if (std::any_of(slot.past.begin(), slot.past.end(), [](const Transition& t) {
        return t.details && (!t.details->content.alternatives.empty() || t.details->content.coverage);
    })) with_history.insert(id);
    if (c.object) posting(objects, *c.object, id, add);
    if (c.account) posting(accounts, Target{*c.account}, id, add);
    if (c.coverage) posting(negatives, c.coverage->topic, id, add);
    for (const auto& proof : c.alternatives) {
        for (const auto& v : proof) posting(dependents, v.id, id, add);
    }
    if (policy_bound(c)) {
        if (add) projections.insert(id);
        else projections.erase(id);
    }
}

void State::rebuild() {
    Index next;
    for (const auto& row : rows) next.change(row.second, true);
    index = std::move(next);
}

std::uint64_t coverage_of(const Header& header, const std::string& topic) {
    const auto it = header.coverage.find(topic);
    return it == header.coverage.end() ? 0 : it->second;
}

std::vector<RecordId> closure(const State& state, RecordId root) {
    std::vector<RecordId> work{root};
    Ids seen{root};
    auto append = [&](const auto& map, const auto& key) {
        const auto it = map.find(key);
        if (it == map.end()) return;
        for (auto id : it->second) if (seen.insert(id).second) work.push_back(id);
    };
    for (std::size_t i = 0; i < work.size(); ++i) {
        const auto id = work[i];
        append(state.index.dependents, id);
        auto it = state.rows.find(id);
        if (it != state.rows.end()) append(state.index.negatives, it->second.head.content.topic);
    }
    return work;
}

Transition trace(const Record& r, bool full) {
    Transition t{r.version, r.since, r.audit.recorded_at, r.action, r.audit.reason, std::nullopt};
    if (full) t.details = r;
    return t;
}

void State::validate() const {
    if (!header.policy || header.high != rows.size() || receipts.size() != header.receipt_count
        || (!header.groups && !receipts.empty()) || header.receipt_count > header.cut.sequence) {
        throw std::runtime_error("Revision profile has no consistent head");
    }
    // At most one new ID per non-group cut. Group allocations are exact.
    std::uint64_t ordinary = header.high;
    for (const auto& [cut, receipt] : receipts) {
        if (!cut || cut > header.cut.sequence || !receipt.operation || receipt.creates > 64
            || receipt.creates > ordinary) throw std::runtime_error("Invalid group receipt");
        ordinary -= receipt.creates;
    }
    if (ordinary > header.cut.sequence - header.receipt_count)
        throw std::runtime_error("Allocation exceeds published cuts");
    for (const auto& entry : header.coverage) {
        if (entry.first.empty() || !entry.second || entry.second > header.cut.sequence) {
            throw std::runtime_error("Invalid topic fence");
        }
    }
    std::uint64_t id = 0;
    for (const auto& row : rows) {
        if (++id != row.first.value()) throw std::runtime_error("Revision profile has a gap");
        validate_slot(row.second, header, row.first);
        auto check = [&](const Record& r) {
            for (const auto& group : r.content.alternatives) {
                for (const auto& dependency : group) {
                    auto it = rows.find(dependency.id);
                    if (it == rows.end() || dependency.id == row.first
                        || it->second.head.version.revision < dependency.revision) {
                        throw std::runtime_error("Invalid revision support");
                    }
                }
            }
        };
        check(row.second.head);
        for (const auto& t : row.second.past) if (t.details) check(*t.details);
    }
}

void validate_slot(const Slot& slot, const Header& h, RecordId id) {
    const auto& r = slot.head;
    auto require = [](bool ok) {
        if (!ok) throw std::runtime_error("Invalid retained revision");
    };
    auto details = [&](const Record& d) {
        // The pre-group experimental profile has no exact R1 target tag.
        if (!h.groups) require(!std::holds_alternative<Version>(d.content.target)
            && (!d.content.object || !std::holds_alternative<Version>(*d.content.object)));
        require(d.version.space == h.cut.space && d.version.id == id && !d.version.revision.empty()
            && d.since.space == h.cut.space && d.since.sequence && d.since.sequence <= h.cut.sequence
            && d.version.revision.value() <= d.since.sequence && d.action <= Action::PruneProof
            && d.retention <= Retention::RevisionOnly && d.decision <= Decision::Refuted
            && d.use <= Use::Pending && d.policy && d.policy <= h.policy);
        if (d.content.coverage) {
            require(d.content.coverage->sequence < d.since.sequence
                && (!d.coverage_end || (d.coverage_end <= h.cut.sequence
                    && d.coverage_end > d.content.coverage->sequence)));
        } else require(!d.coverage_end);
        if (d.use >= Use::Erased) {
            const bool erased = d.use == Use::Erased;
            require(d.action == (erased ? Action::Erase : Action::SetRetention)
                && (d.decision == Decision::Withdrawn || (erased && d.decision == Decision::Dismissed))
                && valid(d.content.target, h.cut.space)
                && d.content.kind <= Kind::Projection && d.content.role <= Role::Participant
                && d.content.property.size() <= 256 && d.content.context.size() <= 256
                && (erased || ((d.content.kind == Kind::Projection || d.content.kind == Kind::Claim)
                    && !d.content.access.empty() && d.content.access.size() <= 256)));
        } else {
            if (d.action == Action::PruneProof) {
                require(d.content.kind == Kind::Claim && !d.content.coverage && d.version.revision.value() > 1
                    && d.audit.actor == ActorRef{} && !d.audit.recorded_at && !d.audit.reason);
            } else {
                require(is_valid_actor_ref(d.audit.actor) && d.audit.recorded_at && d.audit.reason);
            }
            require(valid(d.content, h.cut.space)
                && (!d.content.preserve_source || d.retention == Retention::Full));
        }
    };
    details(r);
    if (r.action == Action::PruneProof) require(!slot.operation && slot.past.empty());
    else require(slot.operation || r.use >= Use::Erased);
    require((r.retention != Retention::RevisionOnly && r.use < Use::Erased) || slot.past.empty());
    std::uint64_t previous = 0, cut = 0;
    for (const auto& t : slot.past) {
        require(t.version.space == h.cut.space && t.since.space == h.cut.space && t.version.id == id
            && t.version.revision.value() > previous && t.version.revision < r.version.revision
            && t.since.sequence > cut && t.since.sequence < r.since.sequence
            && t.action <= Action::PruneProof);
        if (t.action == Action::PruneProof) require(!t.recorded_at && !t.reason && t.version.revision.value() > 1);
        else require(t.recorded_at && t.reason);
        if (t.details) {
            details(*t.details);
            require(r.retention == Retention::Full && t.version == t.details->version
                    && t.since == t.details->since && t.action == t.details->action
                    && t.recorded_at == t.details->audit.recorded_at && t.reason == t.details->audit.reason);
        }
        previous = t.version.revision.value();
        cut = t.since.sequence;
    }
}

} // namespace agent_memory::revision::detail
