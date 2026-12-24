#include "RevisionEncodingInternal.hpp"
#include <agent_memory/domain/Sha256.hpp>

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace agent_memory::revision::detail {

static constexpr auto maximum = std::numeric_limits<std::uint64_t>::max();

Engine::Engine(Space space, std::unique_ptr<Backend> backend, bool restored)
    : quarantined(restored), m_backend(std::move(backend)) {
    if (space.scope.empty() || space.instance.empty() || space.instance.size() > 256
        || space.scope.value().size() > 256) throw std::invalid_argument("Invalid revision space");
    state.header.cut.space = std::move(space);
    if (m_backend) m_backend->refresh(state);
}

std::unique_lock<std::mutex> Engine::lock() {
    std::unique_lock<std::mutex> held(m_mutex);
    if (m_backend) m_backend->refresh(state);
    if (m_backend) quarantined = state.header.quarantined;
    if (m_invalid) {
        state.rebuild();
        m_invalid = false;
    }
    return held;
}

bool Engine::install(Delta& delta) {
    if (m_backend && !m_backend->commit(state.header, delta)) return false;
    if (m_backend && !(state.header.cut.space == delta.header.cut.space)) {
        // Only a quarantined attachment can fork. The durable codec stores
        // intra-profile references relative to the header. Reload all of
        // them under the new instance; keep the old sequence until success.
        state.header.cut.space = std::move(delta.header.cut.space);
        m_backend->refresh(state);
        return true;
    }
    // Invalidate before changing a posting: a failed allocation must not
    // allow subsequent reads through an incomplete disposable index.
    m_invalid = true;
    {
        for (const auto& change : delta.rows) {
            const auto before = state.rows.find(change.first);
            if (before != state.rows.end()) state.index.change(before->second, false);
            state.index.change(change.second, true);
        }
    }
    for (const auto& change : delta.rows) state.rows.erase(change.first);
    state.rows.merge(delta.rows);
    state.receipts.merge(delta.receipts);
    state.header = std::move(delta.header);
    m_invalid = false;
    return true;
}

static bool same_lineage(const Target& a, const Target& b, bool advance) {
    if (a.index() != b.index()) return false;
    if (auto x = std::get_if<EntryRef>(&a)) {
        const auto& y = std::get<EntryRef>(b);
        return x->conversation == y.conversation && x->entry == y.entry
            && (x->revision < y.revision || (!advance && x->revision == y.revision));
    }
    if (auto x = std::get_if<ExternalRecord>(&a)) {
        const auto& y = std::get<ExternalRecord>(b);
        return x->key == y.key && (x->revision < y.revision || (!advance && x->revision == y.revision));
    }
    if (auto x = std::get_if<UnitVersion>(&a)) {
        const auto& y = std::get<UnitVersion>(b);
        return x->id == y.id && x->scope == y.scope
            && (x->revision < y.revision || (!advance && x->revision == y.revision));
    }
    return a == b;
}

// Read the proposed heads without modifying the committed rows or postings.
struct Proposed final {
    const State& base;
    const Delta* changes = nullptr;

    const Header& header() const { return changes ? changes->header : base.header; }
    const Record* find(RecordId id) const {
        if (changes) {
            const auto update = changes->rows.find(id);
            if (update != changes->rows.end()) return &update->second.head;
        }
        const auto old = base.rows.find(id);
        return old == base.rows.end() ? nullptr : &old->second.head;
    }
};

static bool accepted_path(const Proposed& state, const Version& v, Ids& visiting, Ids& checked) {
    const auto* record = state.find(v.id);
    if (!record || !(record->version == v)) return false;
    if (checked.count(v.id)) return true;
    if (visiting.size() >= max_proof_depth || !visiting.insert(v.id).second) return false;
    const auto& r = *record;
    const auto& c = r.content;
    bool ok = r.decision == Decision::Accepted && r.use < Use::Blocked
        && (!policy_bound(c) || r.policy == state.header().policy)
        && (!c.coverage || c.coverage->sequence == coverage_of(state.header(), c.coverage->topic));
    if (ok && !c.alternatives.empty()) {
        ok = std::any_of(c.alternatives.begin(), c.alternatives.end(), [&](const Proof& group) {
            return std::all_of(group.begin(), group.end(), [&](const Version& parent) {
                return accepted_path(state, parent, visiting, checked);
            });
        });
    }
    visiting.erase(v.id);
    if (ok) checked.insert(v.id);
    return ok;
}

// Check every logical path, including inactive alternatives. Revisit a
// shared suffix reached at a greater depth: a shallow visit does not prove
// that the suffix fits when reached through a longer chain.
static bool invalid_chain(const Proposed& state, const Content& c, RecordId root) {
    std::map<RecordId, std::size_t> deepest;
    std::vector<std::pair<const Content*, std::size_t>> pending{{&c, 1}};
    while (!pending.empty()) {
        const auto [body, depth] = pending.back();
        pending.pop_back();
        for (const auto& group : body->alternatives) {
            for (const auto& v : group) {
                if (v.id == root || depth >= max_proof_depth) return true;
                const auto* record = state.find(v.id);
                if (!record) continue;
                auto& prior = deepest[v.id];
                if (prior >= depth + 1) continue;
                prior = depth + 1;
                pending.emplace_back(&record->content, prior);
            }
        }
    }
    return false;
}

using Cutoffs = std::map<RecordId, RecordRevision>;

static bool removed(const Version& v, const Cutoffs& cutoffs) {
    auto it = cutoffs.find(v.id);
    return it != cutoffs.end() && !(it->second < v.revision);
}

static void revoke(Slot& slot, const Header& h, bool permanent) {
    if (slot.head.version.revision.value() == maximum) throw std::overflow_error("Revision overflow");
    // Only opaque identity/selector metadata survives to reject re-import.
    Content marker;
    marker.kind = slot.head.content.kind;
    marker.target = slot.head.content.target;
    marker.role = slot.head.content.role;
    marker.property = slot.head.content.property;
    marker.context = slot.head.content.context;
    const auto retention = slot.head.retention;
    const bool suggestion = slot.head.decision == Decision::Proposed
        || slot.head.decision == Decision::Dismissed;
    if (suggestion) permanent = true;
    if (!permanent) {
        marker.access = slot.head.content.access;
        marker.cardinality = slot.head.content.cardinality;
    }
    auto version = slot.head.version;
    version.revision = RecordRevision{version.revision.value() + 1};
    slot = {};
    slot.head.policy = h.policy;
    slot.head.version = std::move(version);
    slot.head.since = h.cut;
    slot.head.retention = permanent ? Retention::RevisionOnly : retention;
    slot.head.use = permanent ? Use::Erased : Use::Pending;
    slot.head.decision = suggestion ? Decision::Dismissed : Decision::Withdrawn;
    slot.head.action = permanent ? Action::Erase : Action::SetRetention;
    slot.head.content = std::move(marker);
}

// The reverse index describes current inputs only. During cleanup include
// retained proofs, never treating a newer independent head as an old copy.
static Cutoffs removal_closure(const State& state, const Ids& roots, Header& next) {
    std::map<RecordId, Ids> historical;
    std::map<std::string, Ids> summaries;
    for (auto id : state.index.with_history) {
        for (const auto& t : state.rows.at(id).past) {
            if (!t.details) continue;
            const auto& c = t.details->content;
            for (const auto& group : c.alternatives) {
                for (const auto& v : group) historical[v.id].insert(id);
            }
            if (c.coverage) summaries[c.coverage->topic].insert(id);
        }
    }

    Cutoffs cutoffs;
    std::vector<RecordId> pending;
    auto mark = [&](const Version& v) {
        if (removed(v, cutoffs)) return;
        cutoffs[v.id] = v.revision;
        pending.push_back(v.id);
    };
    for (auto id : roots) mark(state.rows.at(id).head.version);
    std::set<std::string> topics;
    auto affected = [&](const Content& c) {
        if (c.coverage && topics.count(c.coverage->topic)) return true;
        for (const auto& proof : c.alternatives) {
            for (const auto& v : proof) if (removed(v, cutoffs)) return true;
        }
        return false;
    };
    while (!pending.empty()) {
        auto id = pending.back();
        pending.pop_back();
        const auto& slot = state.rows.at(id);
        Ids possible;
        auto collect = [&](const auto& map, const auto& key) {
            auto it = map.find(key);
            if (it != map.end()) possible.insert(it->second.begin(), it->second.end());
        };
        collect(state.index.dependents, id);
        collect(historical, id);
        auto consider = [&](const Record& r) {
            const auto& topic = r.content.topic;
            if (topic.empty() || !removed(r.version, cutoffs) || !topics.insert(topic).second) return;
            next.coverage[topic] = next.cut.sequence;
            collect(state.index.negatives, topic);
            collect(summaries, topic);
        };
        consider(slot.head);
        for (const auto& t : slot.past) if (t.details) consider(*t.details);
        for (auto child : possible) {
            const auto& candidate = state.rows.at(child);
            if (removed(candidate.head.version, cutoffs)) continue;
            if (affected(candidate.head.content)) {
                mark(candidate.head.version);
                continue;
            }
            // Removing a prefix preserves the meaning of as-of lookup:
            // a missing middle body cannot extend the preceding version.
            for (auto it = candidate.past.rbegin(); it != candidate.past.rend(); ++it) {
                if (removed(it->version, cutoffs)) break;
                if (it->details && affected(it->details->content)) {
                    mark(it->version);
                    break;
                }
            }
        }
    }
    return cutoffs;
}

void erase_rows(const State& state, Delta& d, const Ids& roots, Cleanup& cleanup, bool permanent) {
    const auto cutoffs = removal_closure(state, roots, d.header);
    std::set<std::string> blobs;
    auto remember = [&](const Record& r) {
        if (r.content.artifact) blobs.insert(r.content.artifact->value());
    };

    for (const auto& [id, cutoff] : cutoffs) {
        const auto& slot = state.rows.at(id);
        if (slot.head.use == Use::Erased) continue;
        if (cutoff == slot.head.version.revision) {
            auto& out = d.rows[id] = slot;
            auto& c = out.head.content;
            remember(slot.head);
            for (const auto& t : slot.past) if (t.details) remember(*t.details);
            if (!roots.count(id) && c.kind == Kind::Claim && !c.coverage) {
                auto& groups = c.alternatives;
                groups.erase(std::remove_if(groups.begin(), groups.end(), [&](const Proof& proof) {
                    return std::any_of(proof.begin(), proof.end(), [&](const Version& v) {
                        return removed(v, cutoffs);
                    });
                }), groups.end());
                if (!groups.empty()) {
                    if (out.head.version.revision.value() == maximum) throw std::overflow_error("Revision overflow");
                    out.head.version.revision = RecordRevision{out.head.version.revision.value() + 1};
                    out.head.since = d.header.cut;
                    out.head.action = Action::PruneProof;
                    out.head.audit = {};
                    out.head.content.embedding.clear();
                    out.head.content.embedding_recipe.clear();
                    out.head.content.artifact.reset();
                    out.past.clear();
                    out.operation = 0;
                    continue;
                }
            }
            revoke(out, d.header, permanent || roots.count(id) || slot.head.use == Use::Blocked);
            if (!roots.count(id)) ++cleanup.dependent_rows_removed;
        } else {
            auto& out = d.rows[id] = slot;
            auto last = std::upper_bound(out.past.begin(), out.past.end(), cutoff,
                [](auto value, const Transition& t) { return value < t.version.revision; });
            for (auto it = out.past.begin(); it != last; ++it) if (it->details) remember(*it->details);
            out.past.erase(out.past.begin(), last);
        }
    }
    for (const auto& [id, slot] : state.rows) {
        if (blobs.empty()) break;
        const auto it = d.rows.find(id);
        const auto& live = it == d.rows.end() ? slot : it->second;
        auto count = [&](const Record& r) {
            if (r.content.artifact && blobs.count(r.content.artifact->value())) ++cleanup.independent_copies;
        };
        count(live.head);
        for (const auto& t : live.past) if (t.details) count(*t.details);
    }
    cleanup.use_blocked = cleanup.managed_rows_removed = cleanup.indexes_rebuilt = true;
    cleanup.external_pending = true;
}

static bool needs_content(Action action, bool creating) {
    return creating || action == Action::EditSource || action == Action::CorrectImport
        || action == Action::Correct || action == Action::ChangePeriod || action == Action::Publish
        || action == Action::Refute;
}

static bool retry(const Slot& slot, const Edit& edit) {
    const auto& head = slot.head;
    const bool created = edit.expected.revision.empty();
    if (head.version.revision.value() - 1 != edit.expected.revision.value()
        || slot.operation != edit.operation || head.action != edit.action
        || edit.content.has_value() != needs_content(edit.action, created)
        || edit.access.has_value() != (edit.action == Action::SetAccess)
        || (!created && edit.retention.has_value() != (edit.action == Action::SetRetention))) return false;
    // Erasure deliberately drops actor and reason; don't retain a second
    // copy of the user's data just to compare a retried deletion.
    if (head.use == Use::Erased) return edit.action == Action::Erase;
    if (!(edit.audit.actor == head.audit.actor) || edit.audit.recorded_at != head.audit.recorded_at
        || edit.audit.reason != head.audit.reason || (edit.content && !same(*edit.content, head.content))
        || (edit.access && *edit.access != head.content.access)
        || (edit.action == Action::Publish && edit.policy != head.policy)) return false;
    if (created) {
        const auto fallback = head.content.kind == Kind::Projection
            ? Retention::RevisionOnly : Retention::Full;
        return edit.retention.value_or(fallback) == head.retention;
    }
    return !edit.retention || *edit.retention == head.retention;
}

static Status transition(Record& next, const Edit& edit, bool creating) {
    auto& c = next.content;
    auto& decision = next.decision;
    auto& use = next.use;
    const auto action = edit.action;
    if (action > Action::SetAccess || (edit.retention && *edit.retention > Retention::RevisionOnly)
        || (edit.access.has_value() != (action == Action::SetAccess))
        || (edit.retention && !creating && action != Action::SetRetention)) return Status::Invalid;
    if (needs_content(action, creating) != edit.content.has_value()) return Status::Invalid;
    if (creating) {
        c = *edit.content;
        if ((c.kind == Kind::Projection) != (action == Action::Publish)
            || (action != Action::Create && action != Action::Propose && action != Action::Publish)
            || (action == Action::Propose && c.kind != Kind::Claim)) return Status::Invalid;
        decision = action == Action::Propose ? Decision::Proposed : Decision::Accepted;
        next.retention = edit.retention.value_or(c.kind == Kind::Projection
            ? Retention::RevisionOnly : Retention::Full);
        return Status::Ok;
    }
    if (use == Use::Erased) return Status::Unavailable;
    if (use == Use::Pending && action != Action::Erase) {
        const auto required = c.kind == Kind::Projection ? Action::Publish : Action::Correct;
        if (action != required || !edit.content || c.kind != edit.content->kind
            || c.access != edit.content->access || !same_selector(c, *edit.content)
            || c.cardinality != edit.content->cardinality) return Status::Unavailable;
        c = *edit.content;
        decision = Decision::Accepted;
        use = Use::Normal;
        return Status::Ok;
    }
    if (use == Use::Blocked && action != Action::Reinstate && action != Action::Erase
        && action != Action::SetRetention) return Status::Unavailable;
    switch (action) {
    case Action::Propose:
    case Action::Create: return Status::Invalid;
    case Action::Dismiss:
    case Action::Accept:
        if (decision != Decision::Proposed) return Status::Invalid;
        decision = action == Action::Accept ? Decision::Accepted : Decision::Dismissed;
        break;
    case Action::Withdraw:
        if (decision != Decision::Accepted) return Status::Invalid;
        decision = Decision::Withdrawn;
        break;
    case Action::Refute:
        // The proposition is unchanged. The negative decision must bind
        // its own grounds, not silently reuse the earlier positive proof.
        if (decision != Decision::Accepted || c.kind != Kind::Claim) return Status::Invalid;
        c.alternatives = edit.content->alternatives;
        c.coverage = edit.content->coverage;
        if (!same(c, *edit.content)) return Status::Invalid;
        decision = Decision::Refuted;
        break;
    case Action::Publish:
    case Action::EditSource:
    case Action::CorrectImport:
    case Action::ChangePeriod:
    case Action::Correct: {
        const auto& proposed = *edit.content;
        if (c.kind != proposed.kind || c.access != proposed.access || c.cardinality != proposed.cardinality
            || decision == Decision::Proposed || decision == Decision::Dismissed) return Status::Invalid;
        const bool observed = action == Action::EditSource || action == Action::CorrectImport;
        if (observed != (c.kind == Kind::Observation)
            || (action == Action::Publish) != (c.kind == Kind::Projection)) return Status::Invalid;
        if (observed) {
            if (c.preserve_source != proposed.preserve_source
                || !same_lineage(c.target, proposed.target, action == Action::EditSource)
                || (action == Action::CorrectImport && !(c.artifact == proposed.artifact))
                || (action == Action::EditSource && c.artifact
                    && (!proposed.artifact || c.artifact == proposed.artifact))) return Status::Invalid;
        } else if (!same_selector(c, proposed)) {
            return Status::Invalid;
        }
        if (action == Action::ChangePeriod) {
            // Adjusting applicability cannot turn a withdrawal or the
            // evidence for a negative decision into a positive assertion.
            if (decision != Decision::Accepted) return Status::Invalid;
            auto changed = c;
            changed.valid = proposed.valid;
            if (c.kind != Kind::Claim || !same(changed, proposed)) return Status::Invalid;
        }
        if (decision == Decision::Accepted && same(c, proposed)) return Status::NoChange;
        c = proposed;
        decision = Decision::Accepted;
        break;
    }
    case Action::Demote: use = Use::Demoted; break;
    case Action::Archive: use = Use::Archived; break;
    case Action::Block: use = Use::Blocked; break;
    case Action::Reinstate:
        // Unblocking a record never accepts a previously withdrawn claim.
        if (use != Use::Normal) use = Use::Normal;
        else {
            if (decision == Decision::Dismissed || decision == Decision::Proposed
                || decision == Decision::Refuted) return Status::Invalid;
            decision = Decision::Accepted;
        }
        break;
    case Action::Erase: break;
    case Action::SetRetention:
        if (!edit.retention) return Status::Invalid;
        next.retention = *edit.retention;
        break;
    case Action::SetAccess: c.access = *edit.access; break;
    case Action::PruneProof: return Status::Invalid;
    }
    return Status::Ok;
}

static Status admissible(const Proposed& view, const Record& r, bool check_support) {
    const auto& state = view.base;
    const auto& c = r.content;
    const auto id = r.version.id;
    if (!valid(c, state.header.cut.space)) return Status::Invalid;
    if (!state.header.groups && (std::holds_alternative<Version>(c.target)
        || (c.object && std::holds_alternative<Version>(*c.object)))) return Status::Invalid;
    const auto subject = lineage(c.target);
    auto same_subject = state.index.subjects.find(subject);
    const auto check_peers = [&](const Ids& peers) {
        for (auto other : peers) {
            if (other == id) continue;
            const auto& old = *view.find(other);
            if (old.content.kind != c.kind) continue;
            if (old.use == Use::Erased || old.use == Use::Blocked) {
                if (old.decision == Decision::Dismissed || old.decision == Decision::Proposed) continue;
                // An earlier proposal is not an earlier admission. Queuing it
                // before a prohibition must not bypass today's selector check.
                const auto existing = state.rows.find(id);
                const bool new_admission = existing == state.rows.end()
                    || (r.decision == Decision::Accepted
                        && existing->second.head.decision != Decision::Accepted);
                if (c.kind == Kind::Observation || (same_selector(c, old.content) && new_admission)) {
                    return Status::Unavailable;
                }
            } else if (c.kind == Kind::Observation) {
                return Status::Conflict;
            } else if (same_selector(c, old.content)) {
                if (c.kind == Kind::Rule || c.kind == Kind::Context) return Status::Conflict;
                if (c.cardinality != old.content.cardinality) return Status::Invalid;
            }
        }
        return Status::Ok;
    };
    if (same_subject != state.index.subjects.end()) {
        const auto status = check_peers(same_subject->second);
        if (status != Status::Ok) return status;
    }
    if (view.changes) {
        // Existing records never change their selector lineage. New IDs have
        // no posting until the whole group has passed final-state validation.
        Ids added;
        for (const auto& [other, slot] : view.changes->rows) {
            if (other.value() > state.header.high && lineage(slot.head.content.target) == subject)
                added.insert(other);
        }
        const auto status = check_peers(added);
        if (status != Status::Ok) return status;
    }
    if (!check_support) return Status::Ok;
    if (c.coverage && c.coverage->sequence != coverage_of(view.header(), c.coverage->topic)) {
        return Status::Stale;
    }
    if (invalid_chain(view, c, id)) return Status::Invalid;
    const bool requires_source = source(c.target)
        && (c.kind == Kind::Claim || c.kind == Kind::Projection);
    if (requires_source && c.alternatives.empty()) return Status::Invalid;
    Ids checked, visiting;
    for (const auto& proof : c.alternatives) {
        if (requires_source && std::none_of(proof.begin(), proof.end(), [&](const Version& v) {
            const auto* source_record = view.find(v.id);
            return source_record && source_record->content.kind == Kind::Observation
                && source_record->content.target == c.target;
        })) return Status::Invalid;
        for (const auto& v : proof) {
            if (!accepted_path(view, v, visiting, checked)) return Status::Stale;
        }
    }
    return Status::Ok;
}

static bool close_coverage(const State& state, Delta& d, const Ids& affected, RecordId writing) {
    // Close only the currently subscribed aggregate versions. Persist the
    // first invalidating cut together with the change, never a global log.
    for (auto changed : affected) {
        const auto written = d.rows.find(changed);
        const auto& slot = written == d.rows.end() ? state.rows.at(changed) : written->second;
        const auto& r = slot.head;
        const auto& fence = r.content.coverage;
        if (!fence || r.coverage_end || coverage_of(d.header, fence->topic) == fence->sequence) continue;
        if (changed == writing) return false;
        d.rows.try_emplace(changed, slot).first->second.head.coverage_end = d.header.cut.sequence;
    }
    return true;
}

static bool needs_support(const Edit& edit) {
    return edit.content.has_value() || edit.action == Action::Accept || edit.action == Action::Reinstate;
}

static Result stage(const State& state, Delta& d, const Edit& edit, bool grouped) {
    const auto& h = state.header;
    Result result;
    result.cut = h.cut;
    auto stop = [&](Status status) {
        result.status = status;
        return result;
    };
    const auto id = edit.expected.id;
    if (!edit.operation || !edit.audit.recorded_at || !edit.audit.reason || !id.value()
        || !is_valid_actor_ref(edit.audit.actor)
        || !(edit.expected.space == h.cut.space)) return stop(Status::Invalid);
    const auto it = state.rows.find(id);
    const bool create = it == state.rows.end();
    const auto* old = create ? nullptr : &it->second.head;
    if (old) {
        result.version = old->version;
        if (old->version.revision != edit.expected.revision) {
            return stop(!grouped && retry(it->second, edit) ? Status::Duplicate : Status::Conflict);
        }
    } else {
        if (d.header.high >= maximum - d.header.receipt_count - 1) return stop(Status::Overflow);
        if (id.value() != d.header.high + 1 || !edit.expected.revision.empty()) return stop(Status::Conflict);
    }
    if (edit.policy && *edit.policy != h.policy) return stop(Status::Stale);
    if (edit.action == Action::Publish && !edit.policy) return stop(Status::Invalid);
    if (h.cut.sequence == maximum || edit.expected.revision.value() == maximum) return stop(Status::Overflow);
    Record next = old ? *old : Record{};
    auto status = transition(next, edit, create);
    if (next.content.preserve_source && (next.retention != Retention::Full
        || edit.action == Action::Erase)) return stop(Status::Invalid);
    const bool republish = old && edit.action == Action::Publish && old->policy != h.policy;
    if (status != Status::Ok && !(status == Status::NoChange && republish)) return stop(status);
    if (old && !republish && edit.action != Action::Erase && old->decision == next.decision
        && old->use == next.use && old->retention == next.retention
        && same(old->content, next.content)) return stop(Status::NoChange);
    next.version = edit.expected;
    next.version.revision = RecordRevision{next.version.revision.value() + 1};
    next.since = h.cut;
    ++next.since.sequence;
    next.audit = edit.audit;
    next.action = edit.action;
    if (edit.content) {
        next.policy = h.policy;
        next.coverage_end = 0;
    }
    if (!grouped) {
        status = admissible({state}, next, needs_support(edit));
        if (status != Status::Ok && edit.action != Action::Erase) return stop(status);
    } else if (d.rows.count(id)) {
        return stop(Status::Conflict);
    }
    d.header.cut = next.since;
    if (create) ++d.header.high;
    auto affected = closure(state, id);
    auto touch = [&](const std::string& topic) {
        if (!topic.empty()) d.header.coverage[topic] = next.since.sequence;
    };
    touch(next.content.topic);
    for (auto changed : affected) {
        auto slot = state.rows.find(changed);
        if (slot != state.rows.end()) touch(slot->second.head.content.topic);
    }
    if (auto it2 = state.index.negatives.find(next.content.topic); it2 != state.index.negatives.end()) {
        for (auto other : it2->second) {
            const auto extra = closure(state, other);
            for (auto more : extra) touch(state.rows.at(more).head.content.topic);
            affected.insert(affected.end(), extra.begin(), extra.end());
        }
    }
    const Ids invalidated(affected.begin(), affected.end());
    result.affected = invalidated.size();
    if (old && (edit.action == Action::Erase
        || (next.retention != Retention::Full && (next.retention > old->retention || edit.content)))) {
        try {
            Delta cleanup{d.header, {}};
            erase_rows(state, cleanup, {id}, result.cleanup, edit.action == Action::Erase);
            d.header = std::move(cleanup.header);
            d.rows.merge(cleanup.rows);
            if (!cleanup.rows.empty()) return stop(Status::Conflict);
        } catch (const std::overflow_error&) {
            return stop(Status::Overflow);
        }
        if (edit.action != Action::Erase) result.cleanup.use_blocked = false;
    }
    if (edit.action == Action::Erase) {
        d.rows.at(id).operation = edit.operation;
    } else {
        auto& slot = d.rows[id];
        slot.head = next;
        slot.operation = edit.operation;
        if (old && old->use != Use::Pending && next.retention != Retention::RevisionOnly) {
            slot.past = it->second.past;
            if (next.retention == Retention::Journal) {
                for (auto& t : slot.past) t.details.reset();
            }
            slot.past.push_back(trace(*old, next.retention == Retention::Full));
        }
    }
    if (!close_coverage(state, d, invalidated, edit.content ? id : RecordId{})) {
        result.cleanup = {};
        return stop(Status::Invalid);
    }
    result.version = next.version;
    return stop(Status::Ok);
}

Result Engine::apply(const Edit& edit) {
    auto held = lock();
    if (quarantined) return {Status::Quarantined, {}, state.header.cut, 0, {}};
    Delta d{state.header, {}};
    auto result = stage(state, d, edit, false);
    if (result.status != Status::Ok) return result;
    if (!install(d)) return {Status::Conflict, {}, state.header.cut, 0, {}};
    result.cut = state.header.cut;
    return result;
}

static GroupReceipt witness(const EditGroup& group) {
    Sha256Accumulator digest;
    encoding::Writer out{"AMRK.group.request.v1"};
    out.text(group.before.space.instance);
    out.text(group.before.space.scope.value());
    out.number(group.before.sequence);
    out.number(group.operation);
    out.number(group.first.value());
    out.size(group.edits.size());
    std::uint64_t creates = 0;
    for (const auto& edit : group.edits) {
        out.number(edit.expected.id.value());
        out.number(edit.expected.revision.value());
        out.number(edit.operation);
        out.tag(edit.action);
        out.actor(edit.audit.actor);
        out.number(static_cast<std::uint64_t>(*edit.audit.recorded_at));
        out.number(edit.audit.reason, 4);
        out.tag(edit.content.has_value());
        if (edit.content) out.content(*edit.content, false);
        out.tag(edit.retention.has_value());
        if (edit.retention) out.tag(*edit.retention);
        out.tag(edit.access.has_value());
        if (edit.access) out.text(*edit.access);
        out.tag(edit.policy.has_value());
        if (edit.policy) out.number(*edit.policy);
        digest.update(out.bytes);
        out.bytes.clear();
        if (edit.expected.revision.empty()) ++creates;
    }
    return {group.operation, creates, digest.finish()};
}

GroupResult Engine::apply_group(const EditGroup& group) {
    auto held = lock();
    const auto& h = state.header;
    const auto refuse = [&](Status s) { return GroupResult{s, h.cut, {}}; };
    if (quarantined) return refuse(Status::Quarantined);
    if (!h.groups || !group.operation || group.first.empty() || !(group.before.space == h.cut.space)
        || group.edits.empty() || group.edits.size() > 64) return refuse(Status::Invalid);
    if (group.before.sequence == maximum) return refuse(Status::Overflow);
    Ids unique;
    GroupResult result{Status::Ok, group.before, {}};
    ++result.cut.sequence;
    for (const auto& edit : group.edits) {
        const auto& v = edit.expected;
        if (!(v.space == h.cut.space) || v.id.empty() || !unique.insert(v.id).second
            || !edit.operation || !edit.audit.recorded_at || !edit.audit.reason
            || !is_valid_actor_ref(edit.audit.actor) || edit.action > Action::SetAccess
            || (edit.content && !valid(*edit.content, h.cut.space))
            || (edit.retention && *edit.retention > Retention::RevisionOnly)
            || (edit.access && edit.access->size() > 256)) return refuse(Status::Invalid);
        if (v.revision.value() == maximum) return refuse(Status::Overflow);
        result.versions.push_back({v.space, v.id, RecordRevision{v.revision.value() + 1}});
    }
    // Validate all relative identities before encoding them without their common space.
    const auto receipt = witness(group);
    if (!(group.before == h.cut)) {
        const auto previous = state.receipts.find(result.cut.sequence);
        if (previous == state.receipts.end() || previous->second.operation != receipt.operation
            || previous->second.request != receipt.request) return refuse(Status::Conflict);
        result.status = Status::Duplicate;
        return result;
    }
    if (group.first.value() != h.high + 1) return refuse(Status::Conflict);
    if (h.high >= maximum - h.receipt_count - 1) return refuse(Status::Overflow);
    Delta d{h, {}};
    ++d.header.receipt_count;
    for (const auto& edit : group.edits) {
        const auto staged = stage(state, d, edit, true);
        if (staged.status != Status::Ok) return refuse(staged.status);
    }
    const Proposed proposed{state, &d};
    for (const auto& edit : group.edits) {
        if (edit.action == Action::Erase) continue;
        const auto& next = d.rows.at(edit.expected.id).head;
        const auto status = admissible(proposed, next, needs_support(edit));
        if (status != Status::Ok) return refuse(status);
    }
    d.receipts.emplace(result.cut.sequence, receipt);
    if (!install(d)) return refuse(Status::Conflict);
    return result;
}

} // namespace agent_memory::revision::detail

namespace agent_memory::revision {

RevisionStore::RevisionStore(Space space)
    : RevisionStore(std::move(space), nullptr, false) {}

RevisionStore::RevisionStore(Space space, std::unique_ptr<detail::Backend> backend, bool restored)
    : m_engine(std::make_unique<detail::Engine>(std::move(space), std::move(backend), restored)) {}

RevisionStore::~RevisionStore() = default;

Cut RevisionStore::cut() const {
    auto held = m_engine->lock();
    return m_engine->state.header.cut;
}

Version RevisionStore::next() const {
    auto held = m_engine->lock();
    const auto& h = m_engine->state.header;
    if (h.high == detail::maximum) throw std::overflow_error("No revision IDs left");
    return {h.cut.space, RecordId{h.high + 1}, {}};
}

Coverage RevisionStore::coverage(std::string topic) const {
    auto held = m_engine->lock();
    const auto& h = m_engine->state.header;
    const auto sequence = detail::coverage_of(h, topic);
    return {h.cut.space, std::move(topic), sequence};
}

std::uint64_t RevisionStore::policy() const {
    auto held = m_engine->lock();
    return m_engine->state.header.policy;
}

Status RevisionStore::advance_policy(std::uint64_t expected) {
    auto held = m_engine->lock();
    const auto& h = m_engine->state.header;
    if (m_engine->quarantined) return Status::Quarantined;
    if (h.policy != expected) return Status::Conflict;
    if (expected == detail::maximum || h.cut.sequence == detail::maximum) return Status::Overflow;
    detail::Delta d{h, {}};
    ++d.header.policy;
    ++d.header.cut.sequence;
    const auto& state = m_engine->state;
    detail::Ids touched;
    for (auto id : state.index.projections) {
        if (touched.count(id)) continue;
        const auto affected = detail::closure(state, id);
        touched.insert(affected.begin(), affected.end());
    }
    for (auto id : touched) {
        const auto& topic = state.rows.at(id).head.content.topic;
        if (!topic.empty()) d.header.coverage[topic] = d.header.cut.sequence;
    }
    detail::close_coverage(state, d, touched, {});
    return m_engine->install(d) ? Status::Ok : Status::Conflict;
}

Result RevisionStore::apply(const Edit& edit) { return m_engine->apply(edit); }

Version EditGroup::create(std::size_t i) const {
    if (first.empty() || i >= 64 || i > detail::maximum - first.value())
        throw std::out_of_range("Invalid group allocation");
    return {before.space, RecordId{first.value() + static_cast<std::uint64_t>(i)}, {}};
}

Version EditGroup::created(std::size_t i) const {
    auto v = create(i);
    v.revision = RecordRevision{std::uint64_t{1}};
    return v;
}

EditGroup RevisionStore::plan_group(std::uint64_t operation) const {
    auto held = m_engine->lock();
    const auto& h = m_engine->state.header;
    if (h.high == detail::maximum) throw std::overflow_error("No revision IDs left");
    return {h.cut, operation, RecordId{h.high + 1}, {}};
}

GroupResult RevisionStore::apply_group(const EditGroup& group) {
    return m_engine->apply_group(group);
}

std::vector<Version> RevisionStore::pending() const {
    auto held = m_engine->lock();
    std::vector<Version> work;
    if (m_engine->quarantined) return work;
    detail::Ids checked, visiting;
    const auto& state = m_engine->state;
    for (const auto& pair : state.rows) {
        const auto& r = pair.second.head;
        if (r.use == Use::Pending || (r.use < Use::Blocked && r.decision == Decision::Accepted
            && (r.content.kind == Kind::Projection || r.content.kind == Kind::Claim)
            && !detail::accepted_path({state}, r.version, visiting, checked))) work.push_back(r.version);
    }
    return work;
}

void RevisionStore::rebuild() {
    auto held = m_engine->lock();
    m_engine->state.validate();
    m_engine->state.rebuild();
}

Status RevisionStore::reconcile(const Space& space, const std::vector<RecordId>& revoked,
                                std::string new_instance) {
    auto held = m_engine->lock();
    const auto& state = m_engine->state;
    if (!(space == state.header.cut.space) || !m_engine->quarantined
        || new_instance.empty() || new_instance.size() > 256 || new_instance == space.instance) {
        return Status::Invalid;
    }
    if (state.header.cut.sequence == detail::maximum) return Status::Overflow;
    detail::Delta d{state.header, {}};
    ++d.header.cut.sequence;
    d.header.quarantined = false;
    detail::Ids roots;
    for (auto id : revoked) {
        if (!state.rows.count(id)) return Status::Conflict;
        if (state.rows.at(id).head.content.preserve_source) return Status::Invalid;
        roots.insert(id);
    }
    Cleanup cleanup;
    try {
        detail::erase_rows(state, d, roots, cleanup, true);
    } catch (const std::overflow_error&) {
        return Status::Overflow;
    }
    d.header.cut.space.instance = std::move(new_instance);
    if (!m_engine->install(d)) return Status::Conflict;
    m_engine->quarantined = false;
    return Status::Ok;
}

} // namespace agent_memory::revision
