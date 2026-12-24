#include "../storage/RevisionInternal.hpp"

#include "../index/ExactVectorIndex.hpp"
#include "../index/FlatBinarySignatureIndex.hpp"
#include "../lexical/ExactLexicalIndex.hpp"
#include "../lexical/StandardTokenizer.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <type_traits>

namespace agent_memory::revision::detail {

using Scores = std::map<RecordId, double>;

// A flat sequence of overlapping identifier parts or stacked synonyms
// cannot demonstrate adjacency. Only accept an ordered, whole-token stream.
static void check_stream(const TokenizationResult& stream, std::size_t bytes) {
    std::uint64_t end = 0;
    std::size_t position = 0;
    for (const auto& token : stream.tokens) {
        const auto range = token.source_range;
        if (token.text.empty() || token.position != position++ || range.offset < end
            || !range.length || range.offset > bytes || range.length > bytes - range.offset)
            throw std::invalid_argument("Phrase requires consecutive nonoverlapping tokens");
        end = range.offset + range.length;
    }
}

// Only records that already passed semantic and permission checks enter
// this transient index. A punctuation-only document is not a lexical error.
static Scores lexical(std::map<RecordId, Hit>& admitted, const Query& q, bool score) {
    StandardTokenizer fallback;
    const ITokenizer& tokenizer = q.tokenizer ? *q.tokenizer : fallback;
    auto bytes = q.max_lexical_bytes, tokens = q.max_tokens;
    auto tokenize = [&](const std::string& text) {
        if (text.size() > bytes) throw OutOfVisits{};
        bytes -= text.size();
        auto result = tokenizer.tokenize(text, q.token_options);
        if (result.size() > tokens) throw OutOfVisits{};
        tokens -= result.size();
        return result;
    };
    auto clauses = [&](const std::vector<std::string>& values) {
        std::vector<std::string> terms;
        for (const auto& value : values) {
            auto result = tokenize(value);
            if (result.size() != 1 || result.tokens.front().empty())
                throw std::invalid_argument("Expected one normalized term per clause");
            terms.push_back(std::move(result.tokens.front().text));
        }
        return terms;
    };
    const auto include = clauses(q.include_terms);
    const auto exclude = clauses(q.exclude_terms);
    TokenizationResult phrase;
    if (q.required_phrase) {
        if (q.token_options.emit_identifier_parts)
            throw std::invalid_argument("Disable identifier parts for phrase matching");
        phrase = tokenize(*q.required_phrase);
        if (phrase.empty() || phrase.size() > 64)
            throw std::invalid_argument("Expected a bounded nonempty phrase");
        check_stream(phrase, q.required_phrase->size());
    }
    LexicalSearchQuery query;
    if (score) {
        auto result = tokenize(q.text);
        for (auto& token : result.tokens) query.terms.push_back(std::move(token.text));
    }
    const ResourceRevision revision{ResourceId{"r1:admitted"}, 1, 0, 0, std::nullopt};
    ExactLexicalIndex index;
    std::map<std::string, RecordId> binding;
    for (auto it = admitted.begin(); it != admitted.end();) {
        const auto& text = it->second.finding.record.content.text;
        auto result = tokenize(text);
        if (q.required_phrase) check_stream(result, text.size());
        const auto contains = [&](const std::string& term) {
            return std::any_of(result.tokens.begin(), result.tokens.end(),
                [&](const Token& token) { return token.text == term; });
        };
        if (!std::all_of(include.begin(), include.end(), contains)
            || std::any_of(exclude.begin(), exclude.end(), contains)
            || (q.required_phrase && std::search(result.tokens.begin(), result.tokens.end(),
                phrase.tokens.begin(), phrase.tokens.end(), [](const Token& a, const Token& b) {
                    return a.text == b.text;
                }) == result.tokens.end())) {
            it = admitted.erase(it);
            continue;
        }
        if (!query.terms.empty() && !result.empty()) {
            // Temporary ordinal, not a flattened canonical key or locator.
            const auto ordinal = std::to_string(binding.size() + 1);
            binding.emplace(ordinal, it->first);
            LexicalDocumentRecord record;
            record.chunk_id = ChunkId{ordinal};
            record.revision = revision;
            record.tokens = std::move(result.tokens);
            index.upsert(std::move(record));
        }
        ++it;
    }
    Scores scores;
    if (index.size()) {
        query.limit = index.size();
        for (const auto& hit : index.search(query))
            scores.emplace(binding.at(hit.chunk_id.value()), hit.score);
    }
    return scores;
}

using Ordinals = std::map<std::string, RecordId>;

static std::vector<BinarySignatureSearchResult> shortlist(
    const std::map<RecordId, Hit>& admitted, const Ordinals& ids, const Query& q, BinaryWork& work) {
    const auto& route = *q.binary;
    if (!route.encoder || !route.shortlist || (!route.rerank_cosine && q.min_cosine))
        throw std::invalid_argument("Invalid binary route");
    const auto& encoder = *route.encoder;
    EmbeddingModelInfo model;
    // The local signature family is qualified by the complete recipe.
    model.model_id = q.embedding_recipe;
    model.dimension = q.embedding.size();
    const auto identity = make_binary_signature_info(encoder.info(), model, "r1:admitted");
    const auto width = binary_signature_word_count(identity.bit_count) * sizeof(std::uint64_t);
    if (!width || ids.size() >= route.max_bytes / width) throw OutOfVisits{};
    work.population = ids.size();
    work.signature_bytes = (work.population + 1) * width;
    work.multiprobe = route.probes.has_value();
    work.reranked = route.rerank_cosine;
    auto run = [&](auto& index) {
        for (const auto& pair : ids) {
            const auto& c = admitted.at(pair.second).finding.record.content;
            index.upsert({ChunkId{pair.first}, encoder.encode(Embedding{c.embedding}), identity, {}});
        }
        BinarySignatureSearchQuery query{encoder.encode(Embedding{q.embedding}), identity,
                                         std::min(ids.size(), route.shortlist), {}};
        if constexpr (std::is_same_v<std::decay_t<decltype(index)>, MultiProbeHammingIndex>) {
            auto result = index.search_with_diagnostics(query);
            work.compared = result.candidate_count;
            work.postings = result.visited_posting_count;
            return std::move(result.results);
        } else {
            work.compared = ids.size();
            return index.search(query);
        }
    };
    if (route.probes) {
        auto options = *route.probes;
        if (options.signature_info && *options.signature_info != identity)
            throw std::invalid_argument("Binary projection identity mismatch");
        options.signature_info = identity;
        MultiProbeHammingIndex index(std::move(options));
        return run(index);
    }
    FlatBinarySignatureIndex index({identity});
    return run(index);
}

static Scores vectors(const std::map<RecordId, Hit>& admitted, const Query& q, Page& page) {
    ExactVectorIndex engine({q.embedding.size(), SimilarityMetric::Cosine, false});
    Ordinals binding;
    for (const auto& [id, hit] : admitted) {
        const auto& c = hit.finding.record.content;
        if (c.embedding.empty() || c.embedding_recipe != q.embedding_recipe) continue;
        if (c.embedding.size() != q.embedding.size())
            throw std::invalid_argument("Inconsistent vector recipe dimension");
        // Preserve ID order across decimal boundaries on Hamming ties.
        auto ordinal = std::to_string(binding.size() + 1);
        if (q.binary) ordinal.insert(0, 20 - ordinal.size(), '0');
        binding.emplace(ordinal, id);
        if (!q.binary) engine.upsert({ChunkId{ordinal}, Embedding{c.embedding}, {}});
    }
    Scores scores;
    if (q.binary) {
        auto& work = page.binary_work.emplace();
        const auto rows = shortlist(admitted, binding, q, work);
        work.shortlisted = rows.size();
        for (const auto& row : rows) {
            const auto id = binding.at(row.chunk_id.value());
            if (!q.binary->rerank_cosine) {
                const auto bits = q.binary->encoder->info().bit_count;
                scores.emplace(id, 1.0 - static_cast<double>(row.hamming_distance) / static_cast<double>(bits));
            } else {
                const auto& c = admitted.at(id).finding.record.content;
                engine.upsert({row.chunk_id, Embedding{c.embedding}, {}});
            }
        }
        if (!q.binary->rerank_cosine) return scores;
    }
    for (const auto& hit : engine.search({Embedding{q.embedding}, engine.size(), {}})) {
        if (q.min_cosine && hit.score < *q.min_cosine) continue;
        scores.emplace(binding.at(hit.chunk_id.value()), hit.score);
    }
    return scores;
}

static bool better(const std::pair<RecordId, double>& a, const std::pair<RecordId, double>& b) {
    return a.second != b.second ? a.second > b.second : a.first < b.first;
}

static void fuse(const Scores& scores, Scores& result, double constant, double weight) {
    std::vector<std::pair<RecordId, double>> ranked(scores.begin(), scores.end());
    std::sort(ranked.begin(), ranked.end(), better);
    std::size_t rank = 0;
    for (const auto& row : ranked)
        result[row.first] += weight / (constant + static_cast<double>(++rank));
}

Page View::select(const Query& q, std::size_t offset, std::size_t& next) try {
    Page page;
    next = 0;
    page.status = status;
    if (status != Status::Ok) return page;
    const auto activation = q.activation ? q.activation->lock() : nullptr;
    if (q.activation && (!activation || activation->audience != m_read.access.audience
        || activation->generation != m_read.access.generation
        || !(activation->frontier == m_read.known_at.value_or(m_state.header.cut)))) {
        page.status = Status::Stale;
        return page;
    }
    const auto& f = q.fusion;
    const bool hybrid = q.mode == Retrieval::Hybrid;
    const bool words = q.mode == Retrieval::Lexical || (hybrid && f.lexical > 0);
    const bool dense = q.mode == Retrieval::Vector || (hybrid && f.vector > 0);
    const auto bounded = [](double x) { return x >= 0.0 && x <= 1000000.0; };
    if (!q.page_size || q.mode > Retrieval::Hybrid || (q.kind && *q.kind > Kind::Projection)
        || !bounded(f.constant) || !bounded(f.lexical) || !bounded(f.vector)
        || (q.min_cosine && !(*q.min_cosine >= -1.0F && *q.min_cosine <= 1.0F))
        || (hybrid && !words && !dense) || (q.tokenizer && q.analysis_id.empty())
        || q.analysis_id.size() > 1024 || q.include_terms.size() > 64 || q.exclude_terms.size() > 64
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
        if (activation) {
            if (!activation->signal) throw std::invalid_argument("Missing recall signal provider");
            (void)decay_factor(activation->policy, 0);
        }
        Scores sparse;
        if (words || !q.include_terms.empty() || !q.exclude_terms.empty() || q.required_phrase)
            sparse = lexical(admitted, q, words);
        if (hybrid) {
            if (words) fuse(sparse, scores, f.constant, f.lexical);
            if (dense) fuse(vectors(admitted, q, page), scores, f.constant, f.vector);
        } else if (words) {
            scores = std::move(sparse);
        } else if (dense) {
            scores = vectors(admitted, q, page);
        } else {
            for (const auto& pair : admitted) scores.emplace(pair.first, 0.0);
        }
        if (activation) for (auto& [id, relevance] : scores) {
            auto& hit = admitted.at(id);
            hit.score = relevance;
            const auto& version = hit.finding.record.version;
            auto signal = activation->signal(version);
            // A missing hint is neutral. It cannot provide an extra candidate.
            if (!signal) {
                signal.emplace();
                signal->usage.since_ms = activation->now_ms;
            }
            // Suppressing a negative cosine by multiplication alone would
            // improve its rank. Shift the whole dense list to [0,1] first.
            const bool cosine = q.mode == Retrieval::Vector && (!q.binary || q.binary->rerank_cosine);
            const double base = cosine ? (1.0 + relevance) * 0.5
                : q.mode == Retrieval::All ? 1.0 : relevance;
            auto score = recall_score(activation->policy, *signal, activation->now_ms, base);
            if (activation->adjust) {
                const double adjusted = activation->adjust(version, *signal, base * score.decay + score.boost);
                if (!std::isfinite(adjusted) || adjusted < 0)
                    throw std::invalid_argument("Invalid recall adjustment");
                score.value = adjusted * score.suppression;
            }
            hit.recall = score;
            relevance = score.value;
        }
    } catch (const std::invalid_argument&) {
        page = {};
        page.status = Status::Invalid;
        return page;
    } catch (const std::overflow_error&) {
        page = {};
        page.status = Status::Overflow;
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
        if (!activation) hit.score = ranked[i].second;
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

static bool same_route(const std::optional<BinaryCandidates>& a, const std::optional<BinaryCandidates>& b) {
    if (!a || !b) return a.has_value() == b.has_value();
    if (a->encoder != b->encoder || a->shortlist != b->shortlist
        || a->rerank_cosine != b->rerank_cosine || a->probes.has_value() != b->probes.has_value()
        || b->max_bytes > a->max_bytes) return false;
    if (!a->probes) return true;
    const auto& x = *a->probes;
    const auto& y = *b->probes;
    return x.signature_info == y.signature_info && x.table_count == y.table_count
        && x.bits_per_table == y.bits_per_table && x.max_probe_radius == y.max_probe_radius
        && x.candidate_multiplier == y.candidate_multiplier && x.minimum_candidate_count == y.minimum_candidate_count;
}

static bool same_query(const Query& a, const Query& b) {
    return a.mode == b.mode && a.kind == b.kind && a.text == b.text
        && same_route(a.binary, b.binary)
        && a.planner_inputs == b.planner_inputs
        && a.tokenizer == b.tokenizer && a.analysis_id == b.analysis_id
        && a.token_options.lowercase_ascii == b.token_options.lowercase_ascii
        && a.token_options.emit_symbol_tokens == b.token_options.emit_symbol_tokens
        && a.token_options.emit_identifier_parts == b.token_options.emit_identifier_parts
        && a.include_terms == b.include_terms && a.exclude_terms == b.exclude_terms
        && a.required_phrase == b.required_phrase
        && a.fusion.constant == b.fusion.constant && a.fusion.lexical == b.fusion.lexical
        && a.fusion.vector == b.fusion.vector
        && a.min_cosine == b.min_cosine
        && a.activation.has_value() == b.activation.has_value()
        && (!a.activation || (!a.activation->owner_before(*b.activation)
            && !b.activation->owner_before(*a.activation) && a.activation->lock() == b.activation->lock()))
        && a.embedding_recipe == b.embedding_recipe && a.embedding == b.embedding
        && a.by.has_value() == b.by.has_value() && (!a.by || (a.by->party == b.by->party
            && a.by->role == b.by->role && a.by->property == b.by->property && a.by->context == b.by->context));
}

static bool compatible(const detail::Ticket& t, const Query& q, const Read& read,
                       const detail::Engine& engine) {
    return t.attachment == engine.attachment && t.prepared_at == engine.state.header.cut
        && q.max_candidates <= t.query.max_candidates && q.max_tokens <= t.query.max_tokens
        && q.max_lexical_bytes <= t.query.max_lexical_bytes
        && t.audience == read.access.audience
        && t.conversation_gate == static_cast<bool>(read.access.allows_conversation)
        && t.generation == read.access.generation && t.valid_at == read.valid_at
        && t.known_at == read.known_at && same_query(t.query, q);
}

Page RevisionStore::search(const Query& q, const Read& read, const Cursor& cursor) const {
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
    page = view.select(q, previous ? previous->offset : 0, next);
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
    Page page;
    if (!prepared.m_ticket) {
        page.status = prepared.m_status;
        return page;
    }
    Cursor cursor;
    cursor.m_ticket = prepared.m_ticket;
    const auto& t = *cursor.m_ticket;
    page = search(t.query, {access, t.valid_at, t.known_at, t.max_visits}, cursor);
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
    auto page = deliver(prepared, access);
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
        context.text.append(text).push_back('\n');
        context.included.push_back(hit.finding.record.version);
        context.citations.push_back(hit.finding.record.version);
        context.citations.insert(context.citations.end(), hit.finding.grounds.begin(), hit.finding.grounds.end());
        context.citations.insert(context.citations.end(), hit.via.begin(), hit.via.end());
    }
    return context;
}

} // namespace agent_memory::revision
