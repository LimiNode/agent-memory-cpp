#include "RevisionInternal.hpp"

#include <algorithm>
#include <deque>
#include <tuple>

namespace agent_memory::revision::detail {

void View::visit(std::size_t count) const {
    if (count > m_budget) throw OutOfVisits{};
    m_budget -= count;
}

View::View(const State& state, const Read& read, bool full_scan, std::size_t* budget)
    : m_state(state), m_read(read), m_postings(!full_scan && !read.known_at ? &state.index : nullptr),
      m_full_scan(full_scan),
      m_sequence(read.known_at ? read.known_at->sequence : state.header.cut.sequence),
      m_remaining(read.max_visits), m_budget(budget ? *budget : m_remaining) {
    if (read.access.audience.empty() || !read.access.allows) status = Status::Unavailable;
    else if (read.known_at && (!(read.known_at->space == state.header.cut.space)
        || m_sequence > state.header.cut.sequence)) status = Status::HistoryUnavailable;
}

const Record* View::at(RecordId id) const {
    visit();
    auto it = m_state.rows.find(id);
    if (it == m_state.rows.end() || status != Status::Ok) return nullptr;
    const auto& slot = it->second;
    if (slot.head.since.sequence <= m_sequence) return &slot.head;
    auto past = std::upper_bound(slot.past.begin(), slot.past.end(), m_sequence,
        [](auto seq, const Transition& t) { return seq < t.since.sequence; });
    if (past == slot.past.begin()) return nullptr;
    --past;
    return past->details ? &*past->details : nullptr;
}

static bool in_conversation(const Record& r, const Access& access) {
    const auto* entry = std::get_if<EntryRef>(&r.content.target);
    return !entry || !access.allows_conversation || access.allows_conversation(entry->conversation);
}

// A revision-only row cannot prove when its first version was created.
// Never treat a missing permitted body as proof of absence. A denied row,
// however, must behave just like a row that was never inserted.
bool View::gap(RecordId id) const {
    if (!m_read.known_at || !m_sequence || status != Status::Ok) return false;
    const auto it = m_state.rows.find(id);
    if (it == m_state.rows.end()) return false;
    const auto& slot = it->second;
    if (slot.head.version.revision.value() == 1 || at(id)) return false;
    // A dependent stripped by shorter retention still has its selector
    // and access boundary. It is not a permanent revocation or a usable
    // body, but the missing earlier version can affect an old dispute.
    if (slot.head.use == Use::Pending) {
        return in_conversation(slot.head, m_read.access)
            && m_read.access.allows(slot.head.version, slot.head.content.access);
    }
    if (!allowed(slot.head)) return false;
    if (!slot.past.empty() && slot.past.front().version.revision.value() == 1
        && slot.past.front().since.sequence > m_sequence) return false;
    Ids visiting;
    return describable(slot.head, visiting);
}

const Ids& View::potential_gaps(Ids* all) const {
    if (all || !m_gaps) {
        m_gaps.emplace();
        const bool historical = m_read.known_at && m_sequence < m_state.header.cut.sequence;
        if (all || historical) {
            // Share the initial enumeration with an unfiltered candidate pool.
            // A later selector reusing the list still pays for its traversal.
            visit(m_state.rows.size());
            for (const auto& pair : m_state.rows) {
                if (all) all->insert(pair.first);
                // This is only a candidate enumeration. Defer the metered
                // proof check until a selector shows that a gap is relevant.
                const auto& head = pair.second.head;
                if (historical && head.since.sequence > m_sequence && head.version.revision.value() > 1) {
                    m_gaps->insert(pair.first);
                }
            }
        }
    } else {
        visit(m_gaps->size());
    }
    return *m_gaps;
}

// A withdrawal may cite an older input than the one currently selected
// at its own commit. Resolve the exact cited revision, never its substitute.
const Record* View::exact(const Version& version) const {
    const auto it = m_state.rows.find(version.id);
    if (it == m_state.rows.end()) return nullptr;
    const auto& slot = it->second;
    if (slot.head.version == version) return &slot.head;
    auto past = std::lower_bound(slot.past.begin(), slot.past.end(), version.revision,
        [](const Transition& t, auto v) { return t.version.revision < v; });
    if (past == slot.past.end() || !(past->version == version) || !past->details) return nullptr;
    return &*past->details;
}

bool View::describable(const Record& r, Ids& visiting) const {
    visit();
    if (!allowed(r) || visiting.size() >= max_proof_depth || !visiting.insert(r.version.id).second) return false;
    for (const auto& proof : r.content.alternatives) {
        for (const auto& dependency : proof) {
            const auto* parent = exact(dependency);
            if (!parent || parent->since.sequence > r.since.sequence
                || !describable(*parent, visiting)) return false;
        }
    }
    visiting.erase(r.version.id);
    return true;
}

bool View::allowed(const Record& r) const {
    if (status != Status::Ok || r.use >= Use::Blocked) return false;
    const auto& slot = m_state.rows.at(r.version.id);
    const auto& now = slot.head;
    // Test current admission before exposing even the existence of an old version.
    return now.use < Use::Blocked && in_conversation(now, m_read.access)
        && m_read.access.allows(now.version, now.content.access)
        && (now.version == r.version || m_read.access.allows(r.version, r.content.access));
}

static bool same_value(const Content& a, const Content& b) {
    if (a.role == Role::Same && b.role == Role::Same) {
        return (a.target == b.target && a.object == b.object)
            || (a.object == b.target && b.object == a.target);
    }
    return a.object == b.object && (a.object || a.text == b.text);
}

static bool selected(const Content& c, const Selector& selector) {
    if (matches(c, selector)) return true;
    return selector.role == Role::Same && c.role == Role::Same && c.kind == Kind::Claim
        && c.context == selector.context && c.property == selector.property
        && c.object == selector.target;
}

bool View::disputed(const Record& r, Ids& visiting) const {
    const auto& c = r.content;
    if (c.kind != Kind::Claim) return false;
    // A claim's selector is immutable, even when its value is corrected.
    // The subject bucket is therefore a superset at every retained cut.
    // It never decides eligibility, time, value or proof membership.
    Ids candidates;
    auto relevant = [&](RecordId id) {
        const auto& rival = m_state.rows.at(id).head.content;
        if (rival.kind != Kind::Claim) return false;
        return c.role == Role::Same
            ? rival.role == Role::Same && c.context == rival.context
            : same_selector(c, rival);
    };
    // Full scans and transient postings omit rows without a historical
    // body. Check their gaps too. A direct, non-alias get already uses
    // the complete immutable subject bucket, including missing versions.
    if (m_read.known_at && (m_postings || m_full_scan || c.role == Role::Same)) {
        for (auto id : potential_gaps()) {
            if (relevant(id) && gap(id)) throw MissingHistory{};
        }
    }
    if (c.role == Role::Same) candidates = incident(c.target);
    else if (m_postings || m_full_scan) candidates = subjects(c.target);
    else {
        const auto& map = m_state.index.subjects;
        if (auto it = map.find(lineage(c.target)); it != map.end()) {
            visit(it->second.size());
            candidates = it->second;
        }
    }
    for (auto id : candidates) {
        if (id == r.version.id) continue;
        const auto* other = at(id);
        if (!other) {
            if (m_read.known_at && relevant(id) && gap(id)) throw MissingHistory{};
            continue;
        }
        if (other->content.kind != Kind::Claim) continue;
        const auto& value = other->content;
        if (c.role == Role::Same) {
            if (value.role != Role::Same || c.context != value.context) continue;
        } else if (!same_selector(c, value)) continue;
        if (other->decision == Decision::Refuted) {
            if (same_value(c, value)
                && usable_path(*other, nullptr, false, visiting, Decision::Refuted)) return true;
            continue;
        }
        if (c.cardinality != Cardinality::Exclusive || same_value(c, value)) continue;
        // Test a rival's premises, not whether it beats this same claim.
        // Keep the proof stack through equivalence tests: an alias justified
        // only by the contested assertion cannot settle its own dispute.
        if (!usable_path(*other, nullptr, false, visiting, Decision::Accepted, false)) continue;
        if (!c.object || !value.object || !aliases(*c.object, c.context, &visiting).count(*value.object)) {
            return true;
        }
    }
    return false;
}

bool View::usable_path(const Record& r, Proof* selected, bool archive, Ids& visiting, Decision required,
                       bool arbitrate, bool* conflict, std::size_t depth) const {
    const auto& c = r.content;
    if (depth == 1 && !visiting.empty()) ++m_nested_checks;
    if (!allowed(r) || r.decision != required || !c.valid.contains(m_read.valid_at)
        || (!archive && r.use == Use::Archived)
        || (policy_bound(c) && r.policy != m_state.header.policy)) return false;
    if (c.coverage && ((r.coverage_end && m_sequence >= r.coverage_end)
        || (m_sequence == m_state.header.cut.sequence
            && coverage_of(m_state.header, c.coverage->topic) != c.coverage->sequence))) return false;
    if (visiting.count(r.version.id)) {
        ++m_nested_checks;
        return false;
    }
    // A competing proof is independent of the depth of the route that
    // discovered it. Keep the shared cycle guard and a separate bound
    // for nested disputes; exhaustion must never count as a failed rival.
    if (depth > max_proof_depth || visiting.size() >= 2 * max_proof_depth) throw OutOfVisits{};
    // At a fixed cut an ID selects one version. Only reuse a successful
    // ordinary premise when its original proof had at most as much stack
    // space as this one. Rival and alias checks depend on the active path.
    const bool reusable = depth > 1 && visiting.size() + 1 == depth && !c.alternatives.empty();
    if (reusable) {
        const auto it = m_verified_depth.find(r.version.id);
        if (it != m_verified_depth.end() && it->second >= depth) return true;
    }
    const auto nested_before = m_nested_checks;
    visiting.insert(r.version.id);
    const bool requires_source = source(c.target)
        && (c.kind == Kind::Claim || c.kind == Kind::Projection);
    // A missing retained input is not a negative decision. In a proof
    // conjunction an unavailable term matters only if all other terms
    // qualify. A different complete proof can still answer the question.
    struct Pop final {
        Ids& path;
        RecordId id;
        ~Pop() { path.erase(id); }
    } pop{visiting, r.version.id};
    bool incomplete = false;
    bool ok = !requires_source && c.alternatives.empty();
    for (const auto& proof : c.alternatives) {
        bool missing = false;
        bool has_source = !requires_source;
        const bool possible = std::all_of(proof.begin(), proof.end(), [&](const Version& v) {
            const auto* parent = at(v.id);
            if (!parent) {
                if (!gap(v.id)) return false;
                missing = true;
                return true;
            }
            if (!(parent->version == v)) return false;
            if (parent->content.kind == Kind::Observation && parent->content.target == c.target) {
                has_source = true;
            }
            try {
                return usable_path(*parent, nullptr, false, visiting, Decision::Accepted,
                                   true, nullptr, depth + 1);
            } catch (const MissingHistory&) {
                missing = true;
                return true;
            }
        });
        if (!possible) continue;
        if (missing) {
            incomplete = true;
            continue;
        }
        if (!has_source) continue;
        ok = true;
        if (selected) *selected = proof;
        break;
    }
    if (!ok && incomplete) throw MissingHistory{};
    if (ok && arbitrate && required == Decision::Accepted && disputed(r, visiting)) {
        ok = false;
        if (conflict) *conflict = true;
    }
    if (ok && reusable && nested_before == m_nested_checks) m_verified_depth[r.version.id] = depth;
    // Include successful premises of planner inputs, aliases, rival decisions
    // and candidates outside this page. Memo hits already visited the subtree.
    if (ok && m_inputs) {
        if (const auto* unit = std::get_if<UnitVersion>(&c.target)) {
            auto result = m_inputs->units.emplace(unit->id.value(), *unit);
            if (m_inputs->units.size() > m_inputs->max_units) throw OutOfVisits{};
            if (!(result.first->second == *unit)) m_inputs->conflicting_versions = true;
        }
    }
    return ok;
}

bool View::usable(const Record& r, Proof* proof, bool archive, bool* conflict) const {
    Ids visiting;
    return usable_path(r, proof, archive, visiting, Decision::Accepted, true, conflict);
}

bool View::refuted(const Record& r, Proof& proof) const {
    Ids visiting;
    return usable_path(r, &proof, false, visiting, Decision::Refuted);
}

Finding View::finding(const Record& r, const Proof& proof) const {
    Finding f{r, proof};
    f.record.coverage_end = 0;
    // A surviving public proof does not authorize a sibling private proof.
    f.record.content.alternatives.clear();
    if (!proof.empty()) f.record.content.alternatives.push_back(proof);
    return f;
}

Ids View::subjects(const Target& subject) const {
    Ids ids;
    if (m_postings) {
        const auto it = m_postings->subjects.find(lineage(subject));
        if (it != m_postings->subjects.end()) {
            visit(it->second.size());
            ids = it->second;
        }
    } else {
        for (const auto& row : m_state.rows) {
            const auto* r = at(row.first);
            if (r && r->content.target == subject) ids.insert(row.first);
        }
    }
    return ids;
}

Ids View::incident(const Target& focus) const {
    if (!m_postings) {
        Ids rows;
        visit(m_state.rows.size());
        for (const auto& row : m_state.rows) rows.insert(row.first);
        return rows;
    }
    auto edges = subjects(focus);
    auto it = m_postings->objects.find(focus);
    if (it != m_postings->objects.end()) {
        visit(it->second.size());
        edges.insert(it->second.begin(), it->second.end());
    }
    return edges;
}

std::map<Target, Proof, TargetOrder> View::aliases(
        const Target& party_id, const std::string& context, Ids* visiting) const {
    std::map<Target, Proof, TargetOrder> paths;
    paths.emplace(party_id, Proof{});
    std::deque<Target> queue{party_id};
    std::vector<Target> opposed;
    Ids local;
    auto& stack = visiting ? *visiting : local;
    while (!queue.empty()) {
        auto focus = std::move(queue.front());
        queue.pop_front();
        for (auto id : incident(focus)) {
            const auto* r = at(id);
            if (!r || r->content.role != Role::Same || r->content.context != context) continue;
            const auto& c = r->content;
            if (!c.object || (!(focus == c.target) && !(focus == *c.object))) continue;
            const auto& other = focus == c.target ? *c.object : c.target;
            // Resolve the undirected component as a whole. A visible
            // rebuttal also contradicts a chain through a third entity.
            if (r->decision == Decision::Refuted) {
                if (usable_path(*r, nullptr, false, stack, Decision::Refuted)) opposed.push_back(other);
                continue;
            }
            if (paths.count(other)) continue;
            if (!usable_path(*r, nullptr, false, stack, Decision::Accepted, false)) continue;
            visit(paths.at(focus).size());
            auto path = paths.at(focus);
            path.push_back(r->version);
            paths.emplace(other, std::move(path));
            queue.push_back(other);
        }
    }
    for (const auto& other : opposed) {
        if (paths.count(other)) return {{party_id, Proof{}}};
    }
    return paths;
}

bool View::link(const Target& a, const Target& b, const std::string& context, Proof& via) const {
    if (a == b) return true;
    // Break ties among shortest paths from the requested party, even on
    // the scan and explanation paths. Return edges in author-to-party order.
    auto take = [&](const auto& paths) {
        const auto it = paths.find(a);
        if (it == paths.end()) return false;
        visit(it->second.size());
        via.insert(via.end(), it->second.rbegin(), it->second.rend());
        return true;
    };
    if (m_filter && m_filter->party == b && m_filter->context == context) return take(m_paths);
    return take(aliases(b, context));
}

Ids View::candidates(const ByParty& by) const {
    Ids rows;
    if (!m_postings) {
        // Scan the retained roles and observations independently of the
        // index. A gap in another party's proof cannot change this answer.
        // Keep every plausible source, even if a rival might override it;
        // resolve() still checks time, authority and all competing proofs.
        std::set<Target, TargetOrder> possible;
        for (const auto& entry : m_state.rows) {
            const auto* r = at(entry.first);
            if (!r || r->use >= Use::Erased) continue;
            const auto& c = r->content;
            if (c.role == by.role && c.property == by.property && c.context == by.context
                && c.object && m_paths.count(*c.object)) possible.insert(lineage(c.target));
        }
        for (const auto& entry : m_state.rows) {
            const auto* r = at(entry.first);
            if (!r || r->content.kind != Kind::Observation) continue;
            const auto& c = r->content;
            if (possible.count(lineage(c.target)) || (c.account && possible.count(*c.account))) {
                rows.insert(entry.first);
            }
        }
        return rows;
    }
    for (const auto& alias : m_paths) {
        const auto it = m_postings->objects.find(alias.first);
        if (it == m_postings->objects.end()) continue;
        for (auto id : it->second) {
            const auto& c = at(id)->content;
            if (c.role != by.role || c.property != by.property || c.context != by.context) continue;
            const auto& postings = std::holds_alternative<Account>(c.target)
                ? m_postings->accounts : m_postings->subjects;
            auto found = postings.find(lineage(c.target));
            if (found != postings.end()) {
                visit(found->second.size());
                rows.insert(found->second.begin(), found->second.end());
            }
        }
    }
    return rows;
}

Match View::resolve(const Selector& s, const Target* requested) const try {
    Match result;
    auto& answer = result.answer;
    answer.status = status;
    if (status != Status::Ok) return result;
    if (!valid(s.target, m_state.header.cut.space) || s.role > Role::Participant
        || (requested && (!party(*requested) || !valid(*requested, m_state.header.cut.space)))) {
        answer.status = Status::Invalid;
        return result;
    }
    const auto direct = s.role == Role::Same ? incident(s.target) : subjects(s.target);
    for (auto id : potential_gaps()) {
        const auto& c = m_state.rows.at(id).head.content;
        if ((matches(c, s) || (c.kind == Kind::Observation && lineage(c.target) == lineage(s.target))
            || (c.role == Role::Same && c.context == s.context)) && gap(id)) {
            answer.status = Status::HistoryUnavailable;
            return result;
        }
    }
    const Record* observation = nullptr;
    if (source(s.target)) {
        for (auto id : direct) {
            const auto* r = at(id);
            if (r && r->content.kind == Kind::Observation && r->content.target == s.target && usable(*r)) {
                observation = r;
                break;
            }
        }
        if (!observation) return result;
    }
    bool exclusive = false, overrides = false;
    auto pick = [&](const Ids& pool, const Selector& selector, const View& view) {
        for (auto id : pool) {
            auto* r = view.at(id);
            if (!r || !selected(r->content, selector) || !view.allowed(*r)
                || !r->content.valid.contains(view.m_read.valid_at)
                || r->decision == Decision::Proposed || r->decision == Decision::Dismissed) continue;
            // Do not guess the account owner after a specific acceptance is
            // withdrawn. A mere proposal never has this priority.
            overrides = true;
            if (r->decision == Decision::Refuted) {
                Proof negative;
                if (view.refuted(*r, negative)) {
                    answer.rebuttals.push_back(view.finding(*r, negative));
                    answer.truth = Truth::Refuted;
                }
                continue;
            }
            Proof proof;
            // This call returns all authorized positions and arbitrates
            // them below. Their premises must still be uncontested.
            Ids visiting;
            if (!view.usable_path(*r, &proof, false, visiting, Decision::Accepted, false)) continue;
            exclusive = exclusive || r->content.cardinality == Cardinality::Exclusive;
            answer.findings.push_back(view.finding(*r, proof));
        }
    };
    // Account defaults and specific role exceptions describe the same act.
    // Property claims not anchored to that act retain the requested time.
    const bool anchored = observation && observation->content.observed_at && s.role != Role::Property;
    Read at_event = m_read;
    if (anchored) at_event.valid_at = *observation->content.observed_at;
    View event(m_state, at_event, m_full_scan, &m_budget);
    pick(direct, s, anchored ? event : *this);
    if (!overrides && anchored && observation->content.account) {
        // A decision barred from use cannot be recreated automatically
        // via its account default, even on an earlier knowledge cut. No
        // assertion about the earlier author or reason is disclosed.
        auto barred = [&](const Slot& slot) {
            visit();
            const auto& head = slot.head;
            return head.use >= Use::Blocked && head.decision != Decision::Proposed
                && head.decision != Decision::Dismissed && matches(head.content, s);
        };
        if (m_postings) {
            const auto it = m_state.index.subjects.find(lineage(s.target));
            if (it != m_state.index.subjects.end()) {
                for (auto id : it->second) if (barred(m_state.rows.at(id))) return result;
            }
        } else {
            for (const auto& pair : m_state.rows) if (barred(pair.second)) return result;
        }
        Selector account{*observation->content.account, s.role, s.property, s.context};
        for (auto id : potential_gaps()) {
            if (matches(m_state.rows.at(id).head.content, account) && gap(id)) {
                answer.status = Status::HistoryUnavailable;
                return result;
            }
        }
        pick(subjects(account.target), account, event);
    }
    if (answer.findings.empty()) return result;
    answer.truth = Truth::Supported;
    const auto& first = answer.findings.front().record.content;
    for (const auto& f : answer.findings) {
        const auto& c = f.record.content;
        const bool opposed = std::any_of(answer.rebuttals.begin(), answer.rebuttals.end(),
            [&](const Finding& rebuttal) {
                visit();
                return same_value(c, rebuttal.record.content);
            });
        if (opposed) {
            answer.truth = Truth::Disputed;
            if (!exclusive) continue;
            result.matched = false;
            result.via.clear();
            return result;
        }
        if (exclusive) {
            Proof unused;
            const bool equivalent = first.object && c.object
                ? link(*first.object, *c.object, s.context, unused)
                : (!first.object && !c.object && first.text == c.text);
            if (!equivalent) {
                answer.truth = Truth::Disputed;
                result.matched = false;
                result.via.clear();
                return result;
            }
        }
        if (!requested || !c.object || result.matched) continue;
        Proof path{f.record.version};
        if (link(*c.object, *requested, s.context, path)) {
            result.matched = true;
            result.via = std::move(path);
        }
    }
    return result;
} catch (const MissingHistory&) {
    Match result;
    result.answer.status = Status::HistoryUnavailable;
    return result;
} catch (const OutOfVisits&) {
    Match result;
    result.answer.status = Status::Exhausted;
    return result;
}

} // namespace agent_memory::revision::detail

namespace agent_memory::revision {

Answer RevisionStore::get(RecordId id, const Read& read) const try {
    auto held = m_engine->lock();
    Answer answer;
    if (m_engine->quarantined) {
        answer.status = Status::Quarantined;
        return answer;
    }
    const auto& state = m_engine->state;
    detail::View view(state, read);
    if (view.status != Status::Ok) {
        answer.status = view.status;
        return answer;
    }
    const auto* r = view.at(id);
    if (!r) {
        if (view.gap(id)) answer.status = Status::HistoryUnavailable;
        return answer;
    }
    Proof proof;
    if (r->decision == Decision::Refuted) {
        if (view.refuted(*r, proof)) {
            answer.status = Status::Ok;
            answer.truth = Truth::Refuted;
            answer.rebuttals.push_back(view.finding(*r, proof));
        }
        return answer;
    }
    bool conflict = false;
    if (!view.usable(*r, &proof, true, &conflict)) {
        if (conflict) {
            answer.status = Status::Ok;
            answer.truth = Truth::Disputed;
        }
        return answer;
    }
    answer.status = Status::Ok;
    answer.truth = Truth::Supported;
    answer.findings.push_back(view.finding(*r, proof));
    return answer;
} catch (const detail::MissingHistory&) {
    Answer answer;
    answer.status = Status::HistoryUnavailable;
    return answer;
} catch (const detail::OutOfVisits&) {
    Answer answer;
    answer.status = Status::Exhausted;
    return answer;
}

Answer RevisionStore::resolve(const Selector& selector, const Read& read) const {
    auto held = m_engine->lock();
    if (m_engine->quarantined) {
        Answer blocked;
        blocked.status = Status::Quarantined;
        return blocked;
    }
    return detail::View(m_engine->state, read).resolve(selector).answer;
}

namespace {

bool append_history(const detail::State& state, const Record& r, const Read& read,
                    std::size_t& budget, Explanation& result) {
    detail::Ids visited;
    if (!detail::View(state, read, false, &budget).describable(r, visited)) {
        result = {};
        return false;
    }
    result.events.push_back(detail::trace(r, true));
    result.events.back().details->coverage_end = 0;
    return true;
}

} // namespace

Explanation RevisionStore::history(RecordId id, const Read& read, std::size_t budget) const try {
    auto held = m_engine->lock();
    budget = std::min(budget, read.max_visits);
    Explanation result;
    if (m_engine->quarantined) {
        result.status = Status::Quarantined;
        return result;
    }
    const auto& state = m_engine->state;
    detail::View view(state, read, false, &budget);
    if (view.status != Status::Ok) {
        result.status = view.status;
        return result;
    }
    if (!budget) throw detail::OutOfVisits{};
    auto it = state.rows.find(id);
    if (it == state.rows.end() || !view.allowed(it->second.head)) return result;
    const auto& slot = it->second;
    if (slot.head.retention == Retention::RevisionOnly) {
        detail::Ids path;
        if (view.describable(slot.head, path)) result.status = Status::HistoryUnavailable;
        return result;
    }
    const auto last = read.known_at ? read.known_at->sequence : state.header.cut.sequence;
    for (const auto& t : slot.past) {
        if (t.since.sequence > last) break;
        if (t.details) {
            if (!append_history(state, *t.details, read, budget, result)) return result;
        } else {
            if (!budget) {
                result.events.clear();
                result.status = Status::Exhausted;
                return result;
            }
            // The old proof body is deliberately absent. A journal entry
            // requires an explicit host grant for that version's metadata.
            if (!read.access.allows(t.version, {})) return {};
            --budget;
            result.events.push_back(t);
        }
    }
    if (slot.head.since.sequence <= last && !append_history(state, slot.head, read, budget, result)) return result;
    result.status = result.events.empty() ? Status::HistoryUnavailable : Status::Ok;
    return result;
} catch (const detail::OutOfVisits&) {
    Explanation result;
    result.status = Status::Exhausted;
    return result;
}

Explanation RevisionStore::explain(const Selector& selector, const Target& party, const Read& read,
                                   Cut from, Cut to, std::size_t budget) const try {
    auto held = m_engine->lock();
    budget = std::min(budget, read.max_visits);
    Explanation out;
    const auto& state = m_engine->state;
    if (m_engine->quarantined) {
        out.status = Status::Quarantined;
        return out;
    }
    const bool reverse = to.sequence < from.sequence;
    if (reverse) std::swap(from, to);
    if (!(state.header.cut.space == from.space) || !(from.space == to.space)
        || state.header.cut.sequence < to.sequence) {
        out.status = Status::HistoryUnavailable;
        return out;
    }
    if (!detail::party(party) || !detail::valid(party, from.space)
        || !detail::valid(selector.target, from.space)) {
        out.status = Status::Invalid;
        return out;
    }
    Read old = read;
    old.known_at = from;
    detail::View initial(state, old, false, &budget);
    if (initial.status != Status::Ok) return out;
    auto match = initial.resolve(selector, &party);
    if (match.answer.status != Status::Ok) {
        out.status = match.answer.status;
        return out;
    }
    out.before = match.matched;
    bool any_match = match.matched;
    // The full-history oracle visits only retained decisions. A path may
    // have appeared and disappeared between two empty endpoint answers.
    std::map<std::uint64_t, std::vector<const Record*>> events;
    for (const auto& pair : state.rows) {
        const auto& slot = pair.second;
        initial.visit();
        if (!initial.allowed(slot.head)) continue;
        for (const auto& t : slot.past) {
            initial.visit();
            if (t.since.sequence <= from.sequence || t.since.sequence > to.sequence) continue;
            // A gap in a different history does not invalidate this path.
            // Lookups of the selected role and its grounds check for gaps.
            if (t.details) events[t.since.sequence].push_back(&*t.details);
        }
        if (slot.head.since.sequence <= to.sequence && slot.head.since.sequence > from.sequence) {
            events[slot.head.since.sequence].push_back(&slot.head);
        }
    }
    std::set<std::pair<std::uint64_t, RecordId>> included;
    auto take = [&](const Record& r) {
        return !included.emplace(r.since.sequence, r.version.id).second
            || append_history(state, r, read, budget, out);
    };
    auto take_path = [&](const detail::Match& current, const detail::View& view) {
        for (const auto& v : current.via) {
            const auto* r = view.at(v.id);
            if (!r || !(r->version == v) || !take(*r)) return false;
        }
        for (const auto& item : current.answer.findings) if (!take(item.record)) return false;
        for (const auto& item : current.answer.rebuttals) if (!take(item.record)) return false;
        return true;
    };
    if (!take_path(match, initial)) return out;
    for (const auto& entry : events) {
        old.known_at = Cut{from.space, entry.first};
        detail::View step(state, old, false, &budget);
        auto now = step.resolve(selector, &party);
        if (now.answer.status != Status::Ok) {
            out = {};
            out.status = now.answer.status;
            return out;
        }
        any_match = any_match || now.matched;
        if (now.matched != match.matched || now.via != match.via) {
            for (const auto* changed : entry.second) if (!take(*changed)) return out;
            if (!take_path(now, step)) return out;
        }
        match = std::move(now);
    }
    if (!any_match) return {};
    out.after = match.matched;
    if (reverse) std::swap(out.before, out.after);
    std::sort(out.events.begin(), out.events.end(), [reverse](const Transition& a, const Transition& b) {
        return reverse ? b.since.sequence < a.since.sequence : a.since.sequence < b.since.sequence;
    });
    if (!out.events.empty()) out.status = Status::Ok;
    return out;
} catch (const detail::OutOfVisits&) {
    Explanation result;
    result.status = Status::Exhausted;
    return result;
}

} // namespace agent_memory::revision
