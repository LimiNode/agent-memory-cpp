#include "../storage/RevisionInternal.hpp"

#include "../index/ExactVectorIndex.hpp"
#include "ExactLexicalRetriever.hpp"
#include "../lexical/StandardTokenizer.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace agent_memory::revision::detail {

using Scores = std::map<RecordId, double>;

static Scores lexical(const std::map<RecordId, Hit>& admitted, const Query& q) {
    std::vector<std::string> ids, texts;
    std::map<std::string, RecordId> binding;
    for (const auto& [id, hit] : admitted) {
        const auto& text = hit.finding.record.content.text;
        if (text.empty()) continue;
        // These are temporary corpus ordinals, not flattened domain keys.
        ids.push_back(std::to_string(ids.size() + 1));
        binding.emplace(ids.back(), id);
        texts.push_back(text);
    }
    Scores scores;
    if (ids.empty()) return scores;
    const auto count = ids.size();
    StandardTokenizer tokenizer;
    ExactLexicalRetriever engine(std::move(ids), std::move(texts), {}, tokenizer, count);
    RetrievalQuery query;
    query.text = q.text;
    query.limit = count;
    for (const auto& chunk : engine.retrieve(query).chunks) {
        scores.emplace(binding.at(chunk.chunk.id.value()), chunk.score);
    }
    return scores;
}

static Scores vectors(const std::map<RecordId, Hit>& admitted, const Query& q) {
    Scores scores;
    ExactVectorIndex engine({q.embedding.size(), SimilarityMetric::Cosine, false});
    std::map<std::string, RecordId> binding;
    for (const auto& [id, hit] : admitted) {
        const auto& c = hit.finding.record.content;
        if (c.embedding.empty() || c.embedding_recipe != q.embedding_recipe) continue;
        const auto ordinal = std::to_string(binding.size() + 1);
        binding.emplace(ordinal, id);
        engine.upsert({ChunkId{ordinal}, Embedding{c.embedding}, {}});
    }
    for (const auto& hit : engine.search({Embedding{q.embedding}, binding.size(), {}})) {
        scores.emplace(binding.at(hit.chunk_id.value()), hit.score);
    }
    return scores;
}

static bool better(const std::pair<RecordId, double>& a, const std::pair<RecordId, double>& b) {
    return a.second != b.second ? a.second > b.second : a.first < b.first;
}

static void fuse(const Scores& scores, Scores& result) {
    std::vector<std::pair<RecordId, double>> ranked(scores.begin(), scores.end());
    std::sort(ranked.begin(), ranked.end(), better);
    std::size_t rank = 0;
    for (const auto& row : ranked) result[row.first] += 1.0 / (60.0 + static_cast<double>(++rank));
}

Page View::select(const Query& q, std::size_t offset, std::size_t& next, ProjectionRead* trace) try {
    m_inputs = trace;
    Page page;
    next = 0;
    page.status = status;
    if (status != Status::Ok) return page;
    const bool words = q.mode == Retrieval::Lexical || q.mode == Retrieval::Hybrid;
    const bool dense = q.mode == Retrieval::Vector || q.mode == Retrieval::Hybrid;
    if (!q.page_size || q.mode > Retrieval::Hybrid || (q.kind && *q.kind > Kind::Projection)
        || (words && q.text.empty()) || (dense && (q.embedding.empty() || q.embedding_recipe.empty()
            || q.embedding.size() > 4096
            || !std::all_of(q.embedding.begin(), q.embedding.end(), [](float v) { return std::isfinite(v); })
            || std::none_of(q.embedding.begin(), q.embedding.end(), [](float v) { return v != 0; })))
        || (q.by && (!valid(q.by->party, m_state.header.cut.space) || !party(q.by->party)
                     || q.by->role > Role::Participant))) {
        page.status = Status::Invalid;
        return page;
    }
    // Validate the actual recipe, not just the hits. An alternative may
    // justify a result but cannot replace a planner input retroactively.
    if (q.planner_inputs.size() > 64) {
        page.status = Status::Invalid;
        return page;
    }
    Ids inputs;
    for (const auto& version : q.planner_inputs) {
        if (!(version.space == m_state.header.cut.space) || version.id.empty() || version.revision.empty()
            || !inputs.insert(version.id).second) {
            page.status = Status::Invalid;
            return page;
        }
        const auto* r = at(version.id);
        if (!r && gap(version.id)) throw MissingHistory{};
        if (!r || !(r->version == version) || !usable(*r)) {
            page.status = Status::Unavailable;
            return page;
        }
    }
    Ids pool;
    for (auto id : potential_gaps(q.by ? nullptr : &pool)) {
        const auto& c = m_state.rows.at(id).head.content;
        // A missing relationship may have had a different object before
        // truncation, so filtering by today's object is not sound.
        const bool relevant = q.by
            ? c.kind == Kind::Observation || (c.kind == Kind::Claim && c.context == q.by->context
                && (c.role == Role::Same || (c.role == q.by->role && c.property == q.by->property)))
            : !q.kind || *q.kind == c.kind;
        if (relevant && gap(id)) {
            page.status = Status::HistoryUnavailable;
            return page;
        }
    }
    if (m_read.known_at && q.by && !q.full_scan) {
        // Construct only the three role postings for this request. Historical
        // access and proof checks still run on the selected exact versions.
        m_snapshot = std::make_unique<Index>();
        for (const auto& pair : m_state.rows) {
            const auto* r = at(pair.first);
            if (!r || r->use == Use::Erased) continue;
            const auto& c = r->content;
            m_snapshot->subjects[lineage(c.target)].insert(pair.first);
            if (c.object) m_snapshot->objects[*c.object].insert(pair.first);
            if (c.account) m_snapshot->accounts[*c.account].insert(pair.first);
        }
        m_postings = m_snapshot.get();
    }
    if (q.by) {
        // Resolve equivalence once per query. Repeating it per hit scans
        // every co-indexed role again on high-fanout components.
        m_filter = &*q.by;
        m_paths = aliases(q.by->party, q.by->context);
        pool = candidates(*q.by);
    }
    std::map<RecordId, Hit> admitted;
    for (auto id : pool) {
        const auto* r = at(id);
        if (!r || r->use >= Use::Archived || (q.kind && *q.kind != r->content.kind)) continue;
        // A subject bucket also contains decisions for other roles. They
        // are not search results; resolve only the requested role below.
        if (q.by && r->content.kind != Kind::Observation) continue;
        Proof proof, path;
        if (!usable(*r, &proof)) continue;
        if (q.by) {
            const auto& by = *q.by;
            auto check = resolve({r->content.target, by.role, by.property, by.context}, &by.party);
            if (check.answer.status != Status::Ok) {
                page = {};
                page.status = check.answer.status;
                return page;
            }
            if (!check.matched) continue;
            path = std::move(check.via);
        }
        if (page.examined == q.max_candidates) {
            throw OutOfVisits{};
        }
        ++page.examined;
        admitted.emplace(id, Hit{finding(*r, proof), 0.0, std::move(path)});
    }

    Scores scores;
    try {
        if (q.mode == Retrieval::Hybrid) {
            fuse(lexical(admitted, q), scores);
            fuse(vectors(admitted, q), scores);
        } else if (words) {
            scores = lexical(admitted, q);
        } else if (dense) {
            scores = vectors(admitted, q);
        } else {
            for (const auto& pair : admitted) scores.emplace(pair.first, 0.0);
        }
    } catch (const std::invalid_argument&) {
        page = {};
        page.status = Status::Invalid;
        return page;
    }
    std::vector<std::pair<RecordId, double>> ranked(scores.begin(), scores.end());
    std::sort(ranked.begin(), ranked.end(), better);
    // Keep ranking scores meaningful within each tier, even when negative.
    std::stable_partition(ranked.begin(), ranked.end(), [&](const auto& entry) {
        return admitted.at(entry.first).finding.record.use == Use::Normal;
    });
    if (offset > ranked.size()) {
        page = {};
        page.status = Status::Stale;
        return page;
    }
    const auto end = offset + std::min(q.page_size, ranked.size() - offset);
    for (auto i = offset; i < end; ++i) {
        auto& hit = admitted.at(ranked[i].first);
        hit.score = ranked[i].second;
        page.hits.push_back(std::move(hit));
    }
    if (end < ranked.size()) next = end;
    page.planner_inputs = q.planner_inputs;
    return page;
} catch (const MissingHistory&) {
    next = 0;
    Page page;
    page.status = Status::HistoryUnavailable;
    return page;
} catch (const OutOfVisits&) {
    next = 0;
    Page page;
    page.status = Status::Exhausted;
    return page;
}

} // namespace agent_memory::revision::detail

namespace agent_memory::revision {

static bool same_query(const Query& a, const Query& b) {
    return a.mode == b.mode && a.kind == b.kind && a.text == b.text
        && a.planner_inputs == b.planner_inputs
        && a.embedding_recipe == b.embedding_recipe && a.embedding == b.embedding
        && a.by.has_value() == b.by.has_value() && (!a.by || (a.by->party == b.by->party
            && a.by->role == b.by->role && a.by->property == b.by->property && a.by->context == b.by->context));
}

static bool compatible(const detail::Ticket& t, const Query& q, const Read& read,
                       const detail::Engine& engine) {
    return t.attachment == engine.attachment && t.prepared_at == engine.state.header.cut
        && t.audience == read.access.audience
        && t.conversation_gate == static_cast<bool>(read.access.allows_conversation)
        && t.generation == read.access.generation && t.valid_at == read.valid_at
        && t.known_at == read.known_at && same_query(t.query, q);
}

Page RevisionStore::search(const Query& q, const Read& read, const Cursor& cursor) const {
    return search_impl(q, read, cursor, nullptr);
}

Page RevisionStore::search_impl(const Query& q, const Read& read, const Cursor& cursor,
                                detail::ProjectionRead* inputs) const {
    auto held = m_engine->lock();
    const auto& state = m_engine->state;
    Page page;
    if (m_engine->quarantined) {
        page.status = Status::Quarantined;
        return page;
    }
    const auto& previous = cursor.m_ticket;
    if (previous && !compatible(*previous, q, read, *m_engine)) {
        page.status = Status::Stale;
        return page;
    }
    const auto ceiling = previous ? std::min(previous->max_visits, read.max_visits) : read.max_visits;
    auto remaining = ceiling;
    detail::View view(state, read, q.full_scan, &remaining);
    std::size_t next = 0;
    page = view.select(q, previous ? previous->offset : 0, next, inputs);
    if (next) {
        page.next.m_ticket = std::make_shared<detail::Ticket>(detail::Ticket{
            m_engine->attachment, q, state.header.cut, read.access.audience, read.access.generation,
            read.valid_at, read.known_at, next, ceiling, static_cast<bool>(read.access.allows_conversation)});
    }
    return page;
}

Prepared RevisionStore::prepare(const Query& q, const Read& read, const Cursor& cursor) const {
    auto held = m_engine->lock();
    const auto& state = m_engine->state;
    Prepared prepared;
    if (m_engine->quarantined) {
        prepared.m_status = Status::Quarantined;
        return prepared;
    }
    const auto& previous = cursor.m_ticket;
    if (previous && !compatible(*previous, q, read, *m_engine)) {
        prepared.m_status = Status::Stale;
        return prepared;
    }
    const auto offset = previous ? previous->offset : 0;
    const auto ceiling = previous ? std::min(previous->max_visits, read.max_visits) : read.max_visits;
    auto remaining = ceiling;
    std::size_t next = 0;
    auto page = detail::View(state, read, q.full_scan, &remaining).select(q, offset, next);
    prepared.m_status = page.status;
    if (page.status == Status::Ok) {
        prepared.m_ticket = std::make_shared<detail::Ticket>(detail::Ticket{
            m_engine->attachment, q, state.header.cut, read.access.audience, read.access.generation,
            read.valid_at, read.known_at, offset, ceiling, static_cast<bool>(read.access.allows_conversation)});
        for (auto& hit : page.hits) prepared.m_matches.push_back({
            hit.finding.record.version, std::move(hit.finding.grounds), std::move(hit.via)});
    }
    return prepared;
}

Page RevisionStore::deliver(const Prepared& prepared, const Access& access) const {
    return deliver_impl(prepared, access, nullptr);
}

Page RevisionStore::deliver_impl(const Prepared& prepared, const Access& access,
                                 detail::ProjectionRead* inputs) const {
    Page page;
    if (!prepared.m_ticket) {
        page.status = prepared.m_status;
        return page;
    }
    Cursor cursor;
    cursor.m_ticket = prepared.m_ticket;
    const auto& t = *cursor.m_ticket;
    if (inputs) {
        if (t.known_at) {
            page.status = Status::Invalid;
            return page;
        }
        inputs->cut = t.prepared_at;
        inputs->valid_at = t.valid_at;
    }
    page = search_impl(t.query, {access, t.valid_at, t.known_at, t.max_visits}, cursor, inputs);
    if (page.status != Status::Ok) return page;
    if (page.hits.size() != prepared.m_matches.size() ||
        !std::equal(page.hits.begin(), page.hits.end(), prepared.m_matches.begin(),
            [](const Hit& hit, const Prepared::Selection& selected) {
                return hit.finding.record.version == selected.record && hit.finding.grounds == selected.grounds
                    && hit.via == selected.via;
            })) {
        page = {};
        page.status = Status::Stale;
    }
    return page;
}

Context RevisionStore::context(const Prepared& prepared, const Access& access, std::size_t max_bytes) const {
    return detail::compose_context(deliver(prepared, access), max_bytes);
}

Context detail::compose_context(Page page, std::size_t max_bytes) {
    Context context;
    context.status = page.status;
    if (page.status != Status::Ok) return context;
    context.planner_inputs = std::move(page.planner_inputs);
    for (const auto& hit : page.hits) {
        context.retrieved.push_back(hit.finding.record.version);
        const auto& text = hit.finding.record.content.text;
        if (text.empty()) continue;
        if (text.size() >= max_bytes - context.text.size()) {
            context = {};
            context.status = Status::Exhausted;
            return context;
        }
        context.slices.push_back({context.retrieved.size() - 1, context.text.size(), text.size(),
                                  context.citations.size(), hit.finding.grounds.size(), hit.via.size()});
        context.text.append(text).push_back('\n');
        context.included.push_back(hit.finding.record.version);
        context.citations.push_back(hit.finding.record.version);
        context.citations.insert(context.citations.end(), hit.finding.grounds.begin(), hit.finding.grounds.end());
        context.citations.insert(context.citations.end(), hit.via.begin(), hit.via.end());
    }
    return context;
}

} // namespace agent_memory::revision
