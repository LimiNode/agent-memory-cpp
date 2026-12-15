#include "MdbxPersistentLexicalCandidateAdapter.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include "MdbxPersistentLexicalReadInternal.hpp"

#include <agent_memory/lexical/Bm25PreparedInternal.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace agent_memory {
namespace {

struct AccumulatedCandidate final {
    PersistentLexicalCandidate candidate;
    float score = 0.0F;
};

using mdbx_detail::same_projection_version;

bool same_candidate_observation(
    const PersistentLexicalCandidate& left,
    const PersistentLexicalCandidate& right
) {
    return left.scope_id == right.scope_id &&
           left.resource_id == right.resource_id &&
           left.resource_generation == right.resource_generation &&
           left.identity.unit_revision == right.identity.unit_revision &&
           left.identity.projection_kind == right.identity.projection_kind &&
           same_projection_version(left.projection_version, right.projection_version);
}

bool matches_current_projection_observation(
    const PersistentLexicalCandidate& candidate,
    const RevisionBoundRetrievalResult& admitted,
    IProjectionStore& projection_store
) {
    if(candidate.scope_id != admitted.scope_id ||
       candidate.identity.projection_kind != ProjectionKind::Original ||
       !is_valid_projection_version(candidate.projection_version)) {
        return false;
    }
    const auto projections = projection_store.list(
        admitted.scope_id,
        candidate.identity.knowledge_unit_id,
        ProjectionKind::Original
    );
    for(const auto& projection : projections) {
        if(projection.scope_id != admitted.scope_id ||
           projection.unit_id != candidate.identity.knowledge_unit_id ||
           projection.kind != ProjectionKind::Original ||
           !is_valid_search_projection(projection) ||
           projection.body != admitted.text ||
           projection.version.unit_revision_at_build != admitted.unit_revision ||
           !same_projection_version(
                projection.version, candidate.projection_version)) {
            continue;
        }
        return true;
    }
    return false;
}

void validate_options(const PersistentLexicalCandidateOptions& options) {
    if(options.max_candidates == 0 ||
       options.max_postings_per_term == 0 ||
       options.max_query_terms == 0) {
        throw std::invalid_argument("persistent candidate limits must be non-zero");
    }
    if(options.scoring != PersistentLexicalScoring::TermFrequency &&
       options.scoring != PersistentLexicalScoring::Bm25) {
        throw std::invalid_argument("unknown persistent lexical scoring policy");
    }
    if(options.scoring == PersistentLexicalScoring::Bm25 && !is_valid(options.bm25)) {
        throw std::invalid_argument("invalid persistent lexical BM25 options");
    }
}

std::vector<Token> query_tokens(
    const RetrievalQuery& query,
    ITokenizer& tokenizer,
    std::size_t max_query_terms,
    PersistentLexicalCandidateResponse& response,
    std::size_t max_query_bytes = std::numeric_limits<std::size_t>::max()
) {
    if(query.text.size() > max_query_bytes) {
        response.completeness = PersistentLexicalCandidateCompleteness::Truncated;
        response.diagnostic = "persistent lexical raw query budget exceeded";
        return {};
    }
    if(query.limit == 0 || !query.has_text() || !query.metadata_filters.empty()) {
        response.completeness = PersistentLexicalCandidateCompleteness::UnsupportedQuery;
        response.diagnostic = query.metadata_filters.empty()
            ? "empty persistent lexical query"
            : "persistent lexical candidate generation does not support metadata filters";
        return {};
    }

    auto tokens = tokenizer.tokenize(query.text);
    if(tokens.tokens.empty() || tokens.tokens.size() > max_query_terms) {
        response.completeness = PersistentLexicalCandidateCompleteness::UnsupportedQuery;
        response.diagnostic = tokens.tokens.empty()
            ? "query produced no normalized terms"
            : "query term count exceeds persistent candidate budget";
        return {};
    }
    return std::move(tokens.tokens);
}

using mdbx_detail::SelectedBm25;
using mdbx_detail::SelectedBm25Policy;
using mdbx_detail::SelectedPersistentLexicalView;

const SelectedPersistentLexicalView::Term* checked_term(
    const SelectedPersistentLexicalView& view, TokenId token
) {
    const auto at = view.terms.find(token);
    if(token.empty() || at == view.terms.end()) return nullptr;
    const auto& term = at->second;
    // A retired dictionary ID still has a selected entry, but no DF or rows.
    if(!term.statistics) return term.postings.empty() ? &term : nullptr;
    if(term.postings.empty() || term.statistics->token_id != token ||
       !is_consistent_flat_lexical_posting_count(term.statistics->document_frequency, term.postings.size()) ||
       term.statistics->document_frequency > view.collection.unit_count) return nullptr;
    return &term;
}

bool valid_posting(const FlatLexicalPosting& posting, TokenId token) {
    return posting.token_id == token && !posting.unit_id.empty() && posting.term_frequency != 0;
}

void validate_policy(SelectedBm25Policy policy) {
    const auto kind = policy.formula;
    const bool scalar_delta = kind == SelectedBm25::Plus || kind == SelectedBm25::PlusLogN ||
                              kind == SelectedBm25::L;
    if((!scalar_delta && kind != SelectedBm25::Classic && kind != SelectedBm25::Fields) ||
       (kind == SelectedBm25::Fields) != (policy.fields != nullptr) ||
       (!policy.fields && !policy.structured_recipe.empty()) ||
       !std::isfinite(policy.delta) || policy.delta < 0 ||
       (!scalar_delta && policy.delta != 0)) {
        throw std::invalid_argument("invalid selected BM25 policy");
    }
}

bool consistent_fields(
    const mdbx_detail::SelectedPersistentLexicalView& view,
    const mdbx_detail::ProjectionFieldSplit& fields,
    std::string_view expected_recipe
) {
    using Split = mdbx_detail::ProjectionFieldSplit;
    const auto& ref = view.frontier.index_descriptor.ref;
    if(ref.projection_kind != ProjectionKind::Original || !(fields.descriptor == ref) ||
       fields.sequence.value() != view.frontier.publication_sequence.value() ||
       fields.units.size() != view.collection.unit_count ||
       fields.structured_recipe != expected_recipe ||
       (fields.totals[Split::Structured] == 0) != expected_recipe.empty()) return false;

    auto remaining = fields.totals;
    auto body = view.collection.total_token_count;
    for(const auto total : remaining) {
        if(total > body) return false;
        body -= total;
    }
    // A selected view can omit nonmatching units. Validate even denied
    // retained revisions; never consult a role without its own binding.
    auto retained = view.units.begin();
    for(const auto& entry : fields.units) {
        const auto& row = entry.second;
        if(entry.first.empty() || row.parts.size() > Split::Body || !is_valid_projection_version(row.version) ||
           row.resource_id.empty() || !row.resource_generation) return false;
        // Both maps are ordered. A missing retained ID is invalid even
        // if the replacement has the same length and never gets scored.
        if(retained != view.units.end() && retained->first < entry.first) return false;
        const auto* u = retained != view.units.end() && retained->first == entry.first
            ? &retained->second : nullptr;
        if(u) ++retained;
        if(u && (row.resource_id != u->resource_id || row.resource_generation != u->resource_generation ||
                 !same_projection_version(row.version, u->projection_version))) return false;
        unsigned mask = 0;
        std::uint64_t used = 0;
        for(const auto& part : row.parts) {
            const auto r = part.role;
            if(r >= Split::Body || (mask & (1U << r)) || !part.length ||
               part.length > remaining[r]) return false;
            mask |= 1U << r;
            used += part.length;
            remaining[r] -= part.length;
            auto left = part.length;
            for(const auto& tf : part.frequencies) {
                if(tf.first.empty() || !tf.second || tf.second > left) return false;
                left -= tf.second;
            }
            if(left) return false;
        }
        if(u && used > u->token_count) return false;
    }
    return retained == view.units.end() && remaining == decltype(remaining){};
}

double variant_idf(SelectedBm25 formula, std::uint64_t n, std::uint64_t df) {
    return formula == SelectedBm25::PlusLogN
        ? std::log((static_cast<double>(n) + 1.0) / static_cast<double>(df))
        : std::log1p((static_cast<double>(n - df) + 0.5) / (static_cast<double>(df) + 0.5));
}

float selected_score(
    const FlatLexicalPosting& posting,
    std::uint64_t df,
    std::uint64_t length,
    const FlatLexicalCollectionStats& collection,
    const Bm25Options& options,
    SelectedBm25Policy policy,
    std::optional<double> prepared_idf = {}
) {
    const auto tf = posting.term_frequency;
    const auto n = collection.unit_count;
    const auto total = collection.total_token_count;
    if(policy.formula == SelectedBm25::Classic) {
        return bm25_term_score(tf, df, length, n, total, options);
    }
    if(!n || !length || df > n || !df || !tf || tf > length || length > total || total < n) {
        throw std::invalid_argument("inconsistent selected statistics");
    }
    const double count = static_cast<double>(n);
    const double idf = prepared_idf ? *prepared_idf : variant_idf(policy.formula, n, df);
    const double k1 = options.k1;
    const double b = options.b;
    const auto normalize = [=](std::uint64_t freq, std::uint64_t size, std::uint64_t sum) {
        if(freq > size || size > sum) throw std::invalid_argument("invalid field length");
        if(freq == 0) return 0.0;
        const double avg = static_cast<double>(sum) / count;
        return static_cast<double>(freq) / (1.0 - b + b * static_cast<double>(size) / avg);
    };
    double frequency;
    if(policy.fields) {
        const auto& fields = *policy.fields;
        const auto found = fields.units.find(posting.unit_id);
        if(found == fields.units.end()) {
            throw std::invalid_argument("missing field statistics");
        }
        const auto& row = found->second;
        if(row.resource_id != posting.resource_id ||
           row.resource_generation != posting.resource_generation ||
           !same_projection_version(row.version, posting.projection_version)) {
            throw std::invalid_argument("field projection does not match posting");
        }
        using Split = mdbx_detail::ProjectionFieldSplit;
        // Private field-v1 fixture: title, heading, code, symbol, tag, role.
        constexpr std::array<double, Split::Body> gain{2., 1.5, 1.25, 1.75, 1.125, 1.375};
        auto body_tf = tf;
        auto body_size = length;
        auto body_sum = total;
        for(auto sum : fields.totals) body_sum -= sum;
        frequency = 0;
        for(const auto& part : row.parts) {
            const auto term = part.frequencies.find(posting.token_id);
            const auto value = term == part.frequencies.end() ? 0U : term->second;
            if(part.length > body_size || value > body_tf)
                throw std::invalid_argument("overlapping role TF or length");
            frequency += gain[part.role] * normalize(value, part.length, fields.totals[part.role]);
            body_size -= part.length;
            body_tf -= value;
        }
        frequency += normalize(body_tf, body_size, body_sum);
    } else {
        frequency = normalize(tf, length, total);
        if(policy.formula == SelectedBm25::L) frequency += policy.delta;
    }
    const double factor = (k1 + 1.0) * frequency / (k1 + frequency);
    const bool plus = policy.formula == SelectedBm25::Plus || policy.formula == SelectedBm25::PlusLogN;
    const double value = idf * (factor + (plus ? policy.delta : 0));
    if(!std::isfinite(value) || value > std::numeric_limits<float>::max()) {
        throw std::invalid_argument("invalid selected contribution");
    }
    return static_cast<float>(value);
}

template<bool StrictSelected = false, typename View>
PersistentLexicalCandidateResponse score_terms(
    const View& view,
    const LexicalReadFrontier& frontier,
    const std::vector<Token>& tokens,
    const PersistentLexicalCandidateOptions& options,
    const std::set<KnowledgeUnitId>* eligible = nullptr,
    std::size_t posting_budget = std::numeric_limits<std::size_t>::max(),
    SelectedBm25Policy policy = {},
    std::size_t retained_limit = std::numeric_limits<std::size_t>::max()
) {
    PersistentLexicalCandidateResponse response;
    response.frontier = frontier;
    const auto collection = view.collection_stats();
    if(options.scoring == PersistentLexicalScoring::Bm25 &&
       (collection.unit_count != view.size() ||
        collection.total_token_count < collection.unit_count ||
        (StrictSelected && !collection.unit_count && collection.total_token_count))) {
        response.completeness = PersistentLexicalCandidateCompleteness::InconsistentSnapshot;
        response.diagnostic = "persistent lexical collection statistics are inconsistent";
        return response;
    }

    std::map<KnowledgeUnitId, AccumulatedCandidate> accumulated;
    for(const auto& token : tokens) {
        const auto token_id = view.find_token_id(token.text);
        if(!token_id) continue;
        if constexpr(StrictSelected) {
            if(!checked_term(view, *token_id)) {
                response.completeness = PersistentLexicalCandidateCompleteness::InconsistentSnapshot;
                response.diagnostic = "invalid selected term";
                return response;
            }
        }
        const auto token_stats = view.find_token_stats(*token_id);
        const auto physical_posting_count = view.posting_count(*token_id);
        if(!token_stats) {
            // The dictionary retains retired IDs. Only independent posting
            // membership can distinguish retirement from lost statistics.
            if(physical_posting_count == 0) continue;
            response.completeness =
                PersistentLexicalCandidateCompleteness::InconsistentSnapshot;
            response.diagnostic =
                "persistent lexical token is missing collection statistics";
            return response;
        }
        const auto posting_count = token_stats->document_frequency;
        if(!is_consistent_flat_lexical_posting_count(
                posting_count, physical_posting_count)) {
            response.completeness =
                PersistentLexicalCandidateCompleteness::InconsistentSnapshot;
            response.diagnostic =
                "persistent lexical posting/statistics counts disagree";
            return response;
        }
        const auto posting_limit = posting_count > options.max_postings_per_term
            ? options.max_postings_per_term
            : static_cast<std::size_t>(posting_count);
        if(eligible) {
            if(posting_limit > posting_budget) {
                response.completeness = PersistentLexicalCandidateCompleteness::Truncated;
                response.diagnostic = "persistent lexical total posting budget exceeded";
                return response;
            }
            posting_budget -= posting_limit;
        }
        if(posting_count > options.max_postings_per_term) {
            response.completeness = PersistentLexicalCandidateCompleteness::Truncated;
        }
        const auto postings = view.postings_prefix(
            *token_id, posting_limit);
        const auto window_completeness =
            persistent_lexical_candidate_detail::classify_posting_window(
                posting_limit, postings.size(),
                posting_count > options.max_postings_per_term);
        if(window_completeness ==
           PersistentLexicalCandidateCompleteness::InconsistentSnapshot) {
            // The flat snapshot normally keeps DF and physical membership in
            // lockstep. If a future reader observes a torn/corrupt pair, do
            // not index past the returned vector or claim completeness.
            response.candidates.clear();
            response.completeness =
                PersistentLexicalCandidateCompleteness::InconsistentSnapshot;
            response.diagnostic =
                "persistent lexical posting/statistics counts disagree";
            return response;
        }
        if(window_completeness == PersistentLexicalCandidateCompleteness::Truncated) {
            response.completeness = window_completeness;
        }
        for(std::size_t index = 0; index < postings.size(); ++index) {
            ++response.examined_postings;
            const auto& posting = postings[index];
            if(StrictSelected && (!valid_posting(posting, *token_id) ||
               (index && !(postings[index - 1].unit_id < posting.unit_id)))) {
                response.completeness = PersistentLexicalCandidateCompleteness::InconsistentSnapshot;
                response.diagnostic = "invalid or unordered selected posting";
                return response;
            }
            if(eligible && eligible->find(posting.unit_id) == eligible->end()) continue;
            auto found = accumulated.find(posting.unit_id);
            if(found == accumulated.end()) {
                if(accumulated.size() >= options.max_candidates) {
                    response.completeness = PersistentLexicalCandidateCompleteness::Truncated;
                    continue;
                }
                PersistentLexicalCandidate candidate;
                candidate.identity.knowledge_unit_id = posting.unit_id;
                candidate.identity.unit_revision =
                    posting.projection_version.unit_revision_at_build;
                candidate.identity.projection_kind =
                    frontier.index_descriptor.ref.projection_kind;
                candidate.scope_id = frontier.index_descriptor.ref.scope_id;
                candidate.resource_id = posting.resource_id;
                candidate.resource_generation = posting.resource_generation;
                candidate.projection_version = posting.projection_version;
                found = accumulated.emplace(
                    posting.unit_id,
                    AccumulatedCandidate{std::move(candidate), 0.0F}
                ).first;
            } else if(!same_candidate_observation(
                          found->second.candidate, PersistentLexicalCandidate{
                              found->second.candidate.identity,
                              frontier.index_descriptor.ref.scope_id,
                              posting.resource_id,
                              posting.resource_generation,
                              posting.projection_version
                          })) {
                response.candidates.clear();
                response.completeness =
                    PersistentLexicalCandidateCompleteness::InconsistentSnapshot;
                response.diagnostic =
                    "persistent lexical postings disagree for one knowledge unit";
                return response;
            }
            float contribution = static_cast<float>(posting.term_frequency);
            if(options.scoring == PersistentLexicalScoring::Bm25) {
                const auto stats = view.find_unit_stats(posting.unit_id);
                if(!stats || stats->resource_id != posting.resource_id ||
                   stats->resource_generation != posting.resource_generation ||
                   stats->unit_revision != posting.projection_version.unit_revision_at_build ||
                   !same_projection_version(stats->projection_version, posting.projection_version)) {
                    response.completeness = PersistentLexicalCandidateCompleteness::InconsistentSnapshot;
                    response.diagnostic = "persistent lexical posting/unit statistics disagree";
                    return response;
                }
                try {
                    contribution = selected_score(posting, posting_count, stats->token_count,
                                                  collection, options.bm25, policy);
                } catch(const std::invalid_argument&) {
                    response.completeness = PersistentLexicalCandidateCompleteness::InconsistentSnapshot;
                    response.diagnostic = "persistent lexical BM25 statistics are inconsistent";
                    return response;
                }
            }
            found->second.score += contribution;
            if(!std::isfinite(found->second.score)) {
                throw std::overflow_error("persistent lexical score accumulation overflow");
            }
        }
    }

    response.candidates.reserve(std::min(retained_limit, accumulated.size()));
    for(auto& entry : accumulated) {
        if(entry.second.score <= 0.0F) continue;
        if(response.candidates.size() == retained_limit) {
            response.completeness = PersistentLexicalCandidateCompleteness::Truncated;
            response.diagnostic = "persistent TAAT retained candidate budget exceeded";
            response.candidates.clear();
            return response;
        }
        entry.second.candidate.identity.score = entry.second.score;
        response.candidates.push_back(std::move(entry.second.candidate));
    }
    std::stable_sort(
        response.candidates.begin(), response.candidates.end(),
        [](const auto& lhs, const auto& rhs) {
            if(lhs.identity.score != rhs.identity.score) {
                return lhs.identity.score > rhs.identity.score;
            }
            return lhs.identity.knowledge_unit_id.value() <
                rhs.identity.knowledge_unit_id.value();
        }
    );
    return response;
}

} // namespace

MdbxPersistentLexicalCandidateAdapter::MdbxPersistentLexicalCandidateAdapter(
    MdbxPersistentLexicalIndex& index,
    ITokenizer& tokenizer,
    PersistentLexicalCandidateOptions options
) : m_index(&index), m_tokenizer(&tokenizer), m_options(std::move(options)) {
    validate_options(m_options);
}

PersistentLexicalCandidateResponse
MdbxPersistentLexicalCandidateAdapter::generate(const RetrievalQuery& query) const {
    return generate_impl(query, true);
}

PersistentLexicalCandidateResponse
MdbxPersistentLexicalCandidateAdapter::generate_window(const RetrievalQuery& query) const {
    return generate_impl(query, false);
}

PersistentLexicalCandidateResponse
MdbxPersistentLexicalCandidateAdapter::generate_impl(
    const RetrievalQuery& query, const bool apply_query_limit
) const {
    PersistentLexicalCandidateResponse response;
    const auto terms = query_tokens(query, *m_tokenizer, m_options.max_query_terms, response);
    if(terms.empty()) return response;
    const auto snapshot = m_index->read_snapshot();
    response = score_terms(snapshot.index, snapshot.frontier, terms, m_options);
    if(apply_query_limit && response.candidates.size() > query.limit) {
        response.candidates.resize(query.limit);
    }
    return response;
}

PersistentLexicalCandidateResponse mdbx_detail::score_persistent_lexical_window(
    const OwnedPersistentLexicalView& view,
    const RetrievalQuery& query,
    ITokenizer& tokenizer,
    const PersistentLexicalCandidateOptions& options
) {
    validate_options(options);
    PersistentLexicalCandidateResponse response;
    const auto terms = query_tokens(query, tokenizer, options.max_query_terms, response);
    if(terms.empty()) return response;
    return score_terms(view.index, view.frontier, terms, options);
}

PersistentLexicalCandidateResponse mdbx_detail::score_authorized_reference_lexical_window(
    const OwnedPersistentLexicalView& view,
    const RetrievalQuery& query,
    ITokenizer& tokenizer,
    const PersistentLexicalCandidateOptions& options,
    const std::set<KnowledgeUnitId>& eligible_ids,
    ReferenceLexicalScoringLimits limits
) {
    validate_options(options);
    PersistentLexicalCandidateResponse response;
    const auto terms = query_tokens(query, tokenizer, options.max_query_terms, response,
                                    limits.max_query_bytes);
    if(terms.empty()) return response;
    auto scored = score_terms(view.index, view.frontier, terms, options,
                              &eligible_ids, limits.max_posting_visits);
    if(scored.completeness != PersistentLexicalCandidateCompleteness::Complete)
        scored.candidates.clear();
    return scored;
}

PersistentLexicalCandidateResponse mdbx_detail::score_authorized_selected_reference_window(
    const MdbxPersistentLexicalIndex& source,
    const mdbxc::Transaction& transaction,
    const std::map<KnowledgeUnitId, FlatLexicalUnitInput>& expected_publication,
    std::size_t max_lexical_payload_bytes,
    const RetrievalQuery& query,
    ITokenizer& tokenizer,
    const PersistentLexicalCandidateOptions& options,
    const std::set<KnowledgeUnitId>& eligible_ids,
    ReferenceLexicalScoringLimits limits
) {
    validate_options(options);
    PersistentLexicalCandidateResponse response;
    const auto terms = query_tokens(query, tokenizer, options.max_query_terms, response,
                                    limits.max_query_bytes);
    if(terms.empty()) return response;
    return score_authorized_selected_reference_terms(source, transaction,
        expected_publication, max_lexical_payload_bytes, terms, options, eligible_ids, limits);
}

PersistentLexicalCandidateResponse mdbx_detail::score_authorized_selected_reference_terms(
    const MdbxPersistentLexicalIndex& source,
    const mdbxc::Transaction& transaction,
    const std::map<KnowledgeUnitId, FlatLexicalUnitInput>& expected_publication,
    std::size_t max_lexical_payload_bytes,
    const std::vector<Token>& terms,
    const PersistentLexicalCandidateOptions& options,
    const std::set<KnowledgeUnitId>& eligible_ids,
    ReferenceLexicalScoringLimits limits,
    ProductBm25Execution* execution
) {
    validate_options(options);
    PersistentLexicalCandidateResponse response;
    const auto view = PersistentLexicalReadAccess::capture_matching_selected_publication(
        source, transaction, expected_publication, terms, max_lexical_payload_bytes,
        std::min<std::uint64_t>(limits.max_postings_constructed, limits.max_posting_visits));
    if(!view) {
        response.completeness = PersistentLexicalCandidateCompleteness::InconsistentSnapshot;
        response.diagnostic = "persistent lexical publication does not match the reference population";
        return response;
    }
    if(execution) {
        if(options.scoring != PersistentLexicalScoring::Bm25)
            throw std::invalid_argument("selected execution requires BM25");
        const SelectedDaatScoringLimits envelope{options.max_query_terms, options.max_postings_per_term,
            limits.max_posting_visits, options.max_candidates, options.max_candidates};
        const auto policy = execution->policy;
        if(execution->walk == SelectedWalk::ReferenceTaat)
            response = score_authorized_selected_taat(*view, terms, options.bm25,
                                                       eligible_ids, envelope, policy);
        else if(execution->walk == SelectedWalk::ReferenceDaat)
            response = score_authorized_selected_daat(*view, terms, options.bm25,
                                                       eligible_ids, envelope, policy).response;
        else
            response = score_prepared_selected(*view, terms, options.bm25, eligible_ids,
                                               envelope, policy, execution->walk).response;
        execution->visits = response.examined_postings;
        return response;
    }
    response = score_terms(*view, view->frontier, terms, options,
                           &eligible_ids, limits.max_posting_visits);
    if(response.completeness != PersistentLexicalCandidateCompleteness::Complete)
        response.candidates.clear();
    return response;
}

PersistentLexicalCandidateResponse mdbx_detail::score_authorized_selected_taat(
    const SelectedPersistentLexicalView& view,
    const std::vector<Token>& terms,
    const Bm25Options& options,
    const std::set<KnowledgeUnitId>& eligible_ids,
    SelectedDaatScoringLimits limits,
    SelectedBm25Policy policy
) {
    using Completeness = PersistentLexicalCandidateCompleteness;
    validate_policy(policy);
    if(!is_valid(options)) throw std::invalid_argument("invalid persistent lexical BM25 options");
    if(terms.empty() || terms.size() > limits.max_query_terms) {
        PersistentLexicalCandidateResponse refusal;
        refusal.completeness = Completeness::UnsupportedQuery;
        return refusal;
    }
    if(policy.fields && !consistent_fields(view, *policy.fields, policy.structured_recipe)) {
        PersistentLexicalCandidateResponse refusal;
        refusal.frontier = view.frontier;
        refusal.completeness = Completeness::InconsistentSnapshot;
        refusal.diagnostic = "inconsistent BM25F field statistics";
        return refusal;
    }
    const PersistentLexicalCandidateOptions selected{
        limits.max_scored_units, limits.max_postings_per_term, limits.max_query_terms,
        PersistentLexicalScoring::Bm25, options};
    PersistentLexicalCandidateResponse response;
    try {
        response = score_terms<true>(view, view.frontier, terms, selected, &eligible_ids,
                                     limits.max_posting_visits, policy, limits.max_retained_candidates);
    } catch(const std::overflow_error&) {
        response.frontier = view.frontier;
        response.completeness = Completeness::InconsistentSnapshot;
        response.diagnostic = "persistent TAAT score accumulation overflowed";
        return response;
    }
    if(response.completeness != Completeness::Complete) response.candidates.clear();
    return response;
}

mdbx_detail::SelectedDaatScoringResult mdbx_detail::score_authorized_selected_daat(
    const SelectedPersistentLexicalView& view,
    const std::vector<Token>& terms,
    const Bm25Options& options,
    const std::set<KnowledgeUnitId>& eligible_ids,
    SelectedDaatScoringLimits limits,
    SelectedBm25Policy policy
) {
    validate_policy(policy);
    using Completeness = PersistentLexicalCandidateCompleteness;
    SelectedDaatScoringResult result;
    auto& response = result.response;
    response.frontier = view.frontier;
    const auto refuse = [&](Completeness reason, const char* diagnostic) {
        response.completeness = reason;
        response.diagnostic = diagnostic;
        response.candidates.clear();
        return std::move(result);
    };
    if(!is_valid(options)) throw std::invalid_argument("invalid persistent lexical BM25 options");
    if(terms.empty() || terms.size() > limits.max_query_terms) {
        return refuse(Completeness::UnsupportedQuery, "persistent DAAT query term count is out of bounds");
    }
    if(policy.fields && !consistent_fields(view, *policy.fields, policy.structured_recipe))
        return refuse(Completeness::InconsistentSnapshot, "inconsistent BM25F field statistics");
    const auto collection = view.collection_stats();
    if(collection.total_token_count < collection.unit_count ||
       (collection.unit_count == 0 && collection.total_token_count != 0)) {
        return refuse(Completeness::InconsistentSnapshot, "persistent DAAT collection statistics are inconsistent");
    }

    struct Cursor final {
        TokenId token;
        const std::vector<FlatLexicalPosting>& postings;
        std::size_t index = 0;
        const FlatLexicalPosting* head() const noexcept {
            return index < postings.size() ? &postings[index] : nullptr;
        }
    };
    // One cursor per occurrence, in the original order; no posting copies or
    // per-unit accumulation map. Repeated terms revisit the same owned rows.
    std::vector<Cursor> cursors;
    cursors.reserve(terms.size());
    for(const auto& token : terms) {
        const auto token_id = view.find_token_id(token.text);
        if(!token_id) continue;
        const auto* term = checked_term(view, *token_id);
        if(!term) return refuse(Completeness::InconsistentSnapshot, "invalid selected term");
        if(!term->statistics) continue;
        if(term->postings.size() > limits.max_postings_per_term) {
            return refuse(Completeness::Truncated, "persistent DAAT per-term posting budget exceeded");
        }
        cursors.push_back(Cursor{*token_id, term->postings});
    }

    for(;;) {
        std::optional<KnowledgeUnitId> next;
        for(const auto& cursor : cursors) {
            if(const auto* head = cursor.head(); head && (!next || head->unit_id < *next))
                next = head->unit_id;
        }
        if(!next) break;
        const bool eligible = eligible_ids.count(*next) != 0;
        if(eligible && result.scored_units == limits.max_scored_units) {
            return refuse(Completeness::Truncated, "persistent DAAT scored-unit budget exceeded");
        }
        const auto* unit = eligible ? view.find_unit_stats(*next) : nullptr;
        if(eligible && !unit) {
            return refuse(Completeness::InconsistentSnapshot, "persistent DAAT is missing eligible unit statistics");
        }
        float score = 0.0F;
        for(auto& cursor : cursors) {
            const auto* posting = cursor.head();
            if(!posting || posting->unit_id != *next) continue;
            if(response.examined_postings == limits.max_posting_visits) {
                return refuse(Completeness::Truncated, "persistent DAAT total posting budget exceeded");
            }
            ++response.examined_postings;
            ++cursor.index;
            if(!valid_posting(*posting, cursor.token)) {
                return refuse(Completeness::InconsistentSnapshot, "invalid selected posting");
            }
            if(const auto* head = cursor.head(); head && !(*next < head->unit_id)) {
                return refuse(Completeness::InconsistentSnapshot, "persistent DAAT postings are not strictly ID-ordered");
            }
            if(!eligible) continue;
            if(unit->resource_id != posting->resource_id ||
               unit->resource_generation != posting->resource_generation ||
               unit->unit_revision != posting->projection_version.unit_revision_at_build ||
               !same_projection_version(unit->projection_version, posting->projection_version)) {
                return refuse(Completeness::InconsistentSnapshot, "persistent DAAT posting/unit statistics disagree");
            }
            try {
                score += selected_score(*posting, cursor.postings.size(), unit->token_count,
                                        collection, options, policy);
            } catch(const std::invalid_argument&) {
                return refuse(Completeness::InconsistentSnapshot, "persistent DAAT BM25 statistics are inconsistent");
            } catch(const std::overflow_error&) {
                return refuse(Completeness::InconsistentSnapshot, "persistent DAAT BM25 term arithmetic overflowed");
            }
            if(!std::isfinite(score)) {
                return refuse(Completeness::InconsistentSnapshot, "persistent DAAT score accumulation overflowed");
            }
        }
        if(!eligible) continue;
        ++result.scored_units;
        if(score <= 0.0F) continue;
        if(response.candidates.size() == limits.max_retained_candidates) {
            return refuse(Completeness::Truncated, "persistent DAAT retained candidate budget exceeded");
        }
        const auto& ref = view.frontier.index_descriptor.ref;
        response.candidates.push_back({{*next, unit->unit_revision, ref.projection_kind, score},
            ref.scope_id, unit->resource_id, unit->resource_generation, unit->projection_version});
        result.retained_peak = response.candidates.size();
    }
    std::sort(response.candidates.begin(), response.candidates.end(), [](const auto& lhs, const auto& rhs) {
        return lhs.identity.score != rhs.identity.score ? lhs.identity.score > rhs.identity.score
            : lhs.identity.knowledge_unit_id < rhs.identity.knowledge_unit_id;
    });
    return result;
}

mdbx_detail::SelectedDaatScoringResult mdbx_detail::score_prepared_selected(
    const SelectedPersistentLexicalView& view,
    const std::vector<Token>& terms,
    const Bm25Options& options,
    const std::set<KnowledgeUnitId>& eligible_ids,
    SelectedDaatScoringLimits limits,
    SelectedBm25Policy policy,
    SelectedWalk walk
) {
    using Completeness = PersistentLexicalCandidateCompleteness;
    using Unit = SelectedPersistentLexicalView::Unit;
    validate_policy(policy);
    if(!is_valid(options) || (walk != SelectedWalk::Linear && walk != SelectedWalk::Heap &&
                             walk != SelectedWalk::Dense))
        throw std::invalid_argument("invalid selected traversal");
    SelectedDaatScoringResult result;
    auto& out = result.response;
    out.frontier = view.frontier;
    auto refuse = [&](Completeness reason, const char* message) {
        out.completeness = reason;
        out.candidates.clear();
        out.diagnostic = message;
        return std::move(result);
    };
    if(terms.empty() || terms.size() > limits.max_query_terms)
        return refuse(Completeness::UnsupportedQuery, "prepared query out of bounds");
    const auto& collection = view.collection;
    const auto n = collection.unit_count;
    const auto total = collection.total_token_count;
    if(total < n || (!n && total) || (policy.fields && !consistent_fields(view, *policy.fields, policy.structured_recipe)))
        return refuse(Completeness::InconsistentSnapshot, "inconsistent prepared statistics");

    struct Cursor {
        TokenId token;
        const std::vector<FlatLexicalPosting>* list;
        double idf;
        std::size_t visits = 0, pos = 0;
        float contribution = 0;
        bool matched = false;
        const FlatLexicalPosting& head() const { return list->at(pos); }
    };
    // Group occurrences in contiguous storage, then restore the query
    // order by position before adding FP32 contributions. Sorting distinct
    // terms alone would change scores for interleaved repetitions.
    using Slot = std::pair<TokenId, std::size_t>;
    std::vector<Slot> slots;
    slots.reserve(terms.size());
    for(const auto& term : terms)
        if(const auto token = view.find_token_id(term.text)) slots.emplace_back(*token, slots.size());
    if(slots.empty()) return result;
    std::sort(slots.begin(), slots.end());
    constexpr auto retired = std::numeric_limits<std::size_t>::max();
    std::vector<std::size_t> occurrences(slots.size(), retired);
    std::vector<Cursor> cursors;
    cursors.reserve(std::min(slots.size(), view.terms.size()));
    auto remaining = limits.max_posting_visits;
    std::size_t physical = 0;
    const bool classic = policy.formula == SelectedBm25::Classic;
    for(std::size_t i = 0; i < slots.size();) {
        const auto first = i;
        const auto token = slots[i].first;
        do { ++i; } while(i < slots.size() && slots[i].first == token);
        const auto* entry = checked_term(view, token);
        if(!entry) return refuse(Completeness::InconsistentSnapshot, "invalid term");
        if(!entry->statistics) continue;
        const auto df = entry->postings.size();
        const auto repeats = i - first;
        if(df > limits.max_postings_per_term || df > remaining / repeats)
            return refuse(Completeness::Truncated, "posting or visit budget");
        remaining -= df * repeats;
        for(auto j = first; j < i; ++j) occurrences[slots[j].second] = cursors.size();
        const auto idf = classic ? lexical_detail::bm25_idf(n, df) : variant_idf(policy.formula, n, df);
        cursors.push_back({token, &entry->postings, idf, repeats});
        physical += df;
    }
    occurrences.erase(std::remove(occurrences.begin(), occurrences.end(), retired), occurrences.end());
    result.distinct_terms = cursors.size();
    result.scratch_bytes = slots.capacity()*sizeof(Slot) + cursors.capacity()*sizeof(Cursor) +
                           occurrences.capacity()*sizeof(std::size_t);
    if(cursors.empty()) return result;
    if(walk == SelectedWalk::Dense && physical > 4'000'000)
        return refuse(Completeness::Truncated, "dense scratch limit");
    out.candidates.reserve(std::min({eligible_ids.size(), limits.max_scored_units,
                                     limits.max_retained_candidates, physical}));

    struct State {
        KnowledgeUnitId id;
        const Unit* unit;
        float coefficient;
        float score = 0;
    };
    const auto bind = [&](KnowledgeUnitId id) -> State {
        if(!eligible_ids.count(id)) return {id, nullptr, 0};
        const auto* u = view.find_unit_stats(id);
        if(!u) throw std::invalid_argument("missing selected unit");
        return {id, u, classic ? lexical_detail::bm25_coefficient(n, total, u->token_count, options) : 0};
    };
    const auto consume = [&](Cursor& c, const State& s) {
        const auto& p = c.head();
        ++c.pos;
        ++result.physical_postings;
        out.examined_postings += c.visits;
        if(!valid_posting(p, c.token) || (c.pos < c.list->size() && !(p.unit_id < c.head().unit_id)))
            throw std::invalid_argument("invalid selected posting");
        if(!s.unit) return 0.0F;
        const auto& u = *s.unit;
        if(u.resource_id != p.resource_id || u.resource_generation != p.resource_generation ||
           u.unit_revision != p.projection_version.unit_revision_at_build ||
           !same_projection_version(u.projection_version, p.projection_version) ||
           p.term_frequency > u.token_count || u.token_count > total)
            throw std::invalid_argument("inconsistent prepared posting");
        return classic ? lexical_detail::bm25_contribution(p.term_frequency, s.coefficient,
                                                          static_cast<float>(c.idf), options)
                       : selected_score(p, c.list->size(), u.token_count, collection, options, policy, c.idf);
    };
    const auto emit = [&](const State& s) {
        if(!s.unit) return true;
        if(!std::isfinite(s.score)) throw std::overflow_error("score overflow");
        if(result.scored_units == limits.max_scored_units) return false;
        ++result.scored_units;
        if(s.score <= 0) return true;
        if(out.candidates.size() == limits.max_retained_candidates) return false;
        const auto& ref = view.frontier.index_descriptor.ref;
        const auto& u = *s.unit;
        out.candidates.push_back({{s.id, u.unit_revision, ref.projection_kind, s.score},
            ref.scope_id, u.resource_id, u.resource_generation, u.projection_version});
        result.retained_peak = out.candidates.size();
        return true;
    };
    try {
        if(walk == SelectedWalk::Dense) {
            // Compress sparse 64-bit IDs, never size an array by max ID.
            struct Contribution { std::size_t row; float value; };
            std::vector<State> states;
            std::size_t allowed = 0;
            std::unordered_map<std::uint64_t, std::size_t> index;
            std::vector<std::vector<Contribution>> lists(cursors.size());
            result.scratch_bytes += lists.capacity()*sizeof(std::vector<Contribution>);
            for(std::size_t i = 0; i != cursors.size(); ++i) {
                auto& c = cursors[i];
                auto& list = lists[i];
                for(; c.pos != c.list->size();) {
                    const auto id = c.head().unit_id;
                    const auto slot = index.try_emplace(id.value(), states.size());
                    if(slot.second) {
                        auto state = bind(id);
                        if(state.unit && allowed++ == limits.max_scored_units)
                            return refuse(Completeness::Truncated, "dense score budget");
                        states.push_back(state);
                    }
                    const auto ord = slot.first->second;
                    const auto value = consume(c, states[ord]);
                    if(states[ord].unit) list.push_back({ord, value});
                }
                result.scratch_bytes += list.capacity()*sizeof(Contribution);
            }
            result.scratch_bytes += states.capacity()*sizeof(State);
            for(auto i : occurrences)
                for(const auto& part : lists[i]) states[part.row].score += part.value;
            for(const auto& state : states)
                if(!emit(state)) return refuse(Completeness::Truncated, "dense window budget");
        } else {
            const auto later = [&](std::size_t a, std::size_t b) {
                return cursors[b].head().unit_id < cursors[a].head().unit_id;
            };
            std::vector<std::size_t> heap;
            const bool ordered = walk == SelectedWalk::Heap;
            if(ordered) {
                heap.reserve(cursors.size());
                for(std::size_t i = 0; i != cursors.size(); ++i) heap.push_back(i);
                std::make_heap(heap.begin(), heap.end(), later);
                result.scratch_bytes += heap.capacity()*sizeof(std::size_t);
            }
            for(;;) {
                std::optional<KnowledgeUnitId> next;
                if(ordered) {
                    if(heap.empty()) break;
                    next = cursors[heap.front()].head().unit_id;
                } else {
                    for(const auto& c : cursors)
                        if(c.pos < c.list->size() && (!next || c.head().unit_id < *next)) next = c.head().unit_id;
                    if(!next) break;
                }
                auto state = bind(*next);
                if(state.unit && result.scored_units == limits.max_scored_units)
                    return refuse(Completeness::Truncated, "prepared score budget");
                const auto take = [&](Cursor& c) {
                    c.matched = true;
                    c.contribution = consume(c, state);
                };
                if(ordered) {
                    while(!heap.empty() && cursors[heap.front()].head().unit_id == *next) {
                        std::pop_heap(heap.begin(), heap.end(), later);
                        auto& c = cursors[heap.back()];
                        take(c);
                        if(c.pos == c.list->size()) heap.pop_back();
                        else std::push_heap(heap.begin(), heap.end(), later);
                    }
                } else {
                    for(auto& c : cursors)
                        if(c.pos < c.list->size() && c.head().unit_id == *next) take(c);
                }
                for(auto i : occurrences)
                    if(cursors[i].matched) state.score += cursors[i].contribution;
                for(auto& c : cursors) c.matched = false;
                if(!emit(state)) return refuse(Completeness::Truncated, "prepared window budget");
            }
        }
    } catch(const std::invalid_argument&) {
        return refuse(Completeness::InconsistentSnapshot, "invalid selected input");
    } catch(const std::overflow_error&) {
        return refuse(Completeness::InconsistentSnapshot, "prepared arithmetic overflow");
    }
    std::sort(out.candidates.begin(), out.candidates.end(), [](const auto& a, const auto& b) {
        return a.identity.score != b.identity.score ? a.identity.score > b.identity.score
            : a.identity.knowledge_unit_id < b.identity.knowledge_unit_id;
    });
    return result;
}

std::optional<TokenId> mdbx_detail::SelectedPersistentLexicalView::find_token_id(
    const std::string& text
) const {
    const auto found = token_ids.find(text);
    if(found == token_ids.end()) return std::nullopt;
    return found->second;
}

const FlatLexicalTokenStats* mdbx_detail::SelectedPersistentLexicalView::find_token_stats(
    TokenId token_id
) const {
    const auto found = terms.find(token_id);
    if(found == terms.end() || !found->second.statistics) return nullptr;
    return &*found->second.statistics;
}

const mdbx_detail::SelectedPersistentLexicalView::Unit*
mdbx_detail::SelectedPersistentLexicalView::find_unit_stats(KnowledgeUnitId unit_id) const {
    const auto found = units.find(unit_id);
    return found == units.end() ? nullptr : &found->second;
}

std::size_t mdbx_detail::SelectedPersistentLexicalView::posting_count(TokenId token_id) const {
    const auto found = terms.find(token_id);
    return found == terms.end() ? 0U : found->second.postings.size();
}

std::vector<FlatLexicalPosting> mdbx_detail::SelectedPersistentLexicalView::postings_prefix(
    TokenId token_id, std::size_t limit
) const {
    const auto found = terms.find(token_id);
    if(found == terms.end()) return {};
    const auto& postings = found->second.postings;
    return {postings.begin(), postings.begin() + std::min(limit, postings.size())};
}

PersistentLexicalCandidateResponse mdbx_detail::score_selected_persistent_lexical_window(
    const MdbxPersistentLexicalIndex& source,
    const mdbxc::Transaction& transaction,
    const RetrievalQuery& query,
    ITokenizer& tokenizer,
    const PersistentLexicalCandidateOptions& options,
    SelectiveLexicalReadWork* work
) {
    validate_options(options);
    if(work) *work = {};
    PersistentLexicalCandidateResponse response;
    const auto terms = query_tokens(query, tokenizer, options.max_query_terms, response);
    if(terms.empty()) return response;
    const auto view = PersistentLexicalReadAccess::capture_selected(source, transaction, terms);
    if(work) *work = view.work;
    return score_terms(view, view.frontier, terms, options);
}

RevisionBoundRetrievalResponse admit_persistent_lexical_candidates(
    const ScopeId& scope_id,
    const PersistentLexicalCandidateResponse& candidates,
    IKnowledgeUnitStore& unit_store,
    IProjectionStore& projection_store,
    IResourceManifestStorage& manifest_store,
    ITokenizer& tokenizer,
    ProjectionAwareLexicalRetrieverOptions options
) {
    if(candidates.completeness ==
           PersistentLexicalCandidateCompleteness::InconsistentSnapshot) {
        RevisionBoundRetrievalResponse result;
        result.completeness = RevisionBoundCompleteness::InconsistentSnapshot;
        result.diagnostic = candidates.diagnostic;
        return result;
    }
    if(candidates.completeness ==
           PersistentLexicalCandidateCompleteness::UnsupportedQuery &&
       !candidates.candidates.empty()) {
        RevisionBoundRetrievalResponse result;
        result.completeness = RevisionBoundCompleteness::InconsistentSnapshot;
        result.diagnostic =
            "unsupported persistent lexical response carried candidates";
        return result;
    }
    std::map<KnowledgeUnitId, PersistentLexicalCandidate> observations;
    for(const auto& candidate : candidates.candidates) {
        const auto found = observations.find(candidate.identity.knowledge_unit_id);
        if(found == observations.end()) {
            observations.emplace(candidate.identity.knowledge_unit_id, candidate);
        } else {
            RevisionBoundRetrievalResponse result;
            result.completeness = RevisionBoundCompleteness::InconsistentSnapshot;
            result.diagnostic =
                same_candidate_observation(found->second, candidate)
                    ? "persistent lexical response contains duplicate unit observations"
                    : "persistent lexical response has conflicting unit observations";
            return result;
        }
    }
    RevisionBoundLexicalRetriever admission(
        unit_store, projection_store, manifest_store, scope_id, tokenizer,
        std::move(options));
    std::vector<ProjectionAwareLexicalCandidate> identities;
    std::vector<float> scores;
    identities.reserve(candidates.candidates.size());
    scores.reserve(candidates.candidates.size());
    for(const auto& candidate : candidates.candidates) {
        identities.push_back(candidate.identity);
        scores.push_back(candidate.identity.score);
    }
    auto result = admission.admit_candidates(identities, scores);
    // The canonical admission owns freshness. The persistent observations are
    // additionally checked here so an old resource-generation observation
    // cannot be mistaken for the admitted source revision.
    for(std::size_t index = 0; index < candidates.candidates.size() &&
                                index < result.results.size(); ++index) {
        const auto& candidate = candidates.candidates[index];
        auto& admitted = result.results[index];
        if(admitted.freshness == RevisionBoundFreshness::Current &&
           (admitted.root_resource_id != candidate.resource_id ||
            admitted.root_generation != candidate.resource_generation ||
            !matches_current_projection_observation(
                candidate, admitted, projection_store))) {
            admitted.freshness = RevisionBoundFreshness::Stale;
            admitted.materialization = RevisionBoundMaterialization::Unavailable;
            admitted.text.clear();
            if(result.admitted_count != 0) --result.admitted_count;
            ++result.stale_count;
        }
    }
    if(candidates.completeness == PersistentLexicalCandidateCompleteness::Truncated) {
        result.completeness = RevisionBoundCompleteness::BudgetExceeded;
        result.diagnostic = "persistent lexical candidate window was truncated";
    } else if(candidates.completeness ==
              PersistentLexicalCandidateCompleteness::UnsupportedQuery) {
        result.completeness = RevisionBoundCompleteness::UnsupportedQuery;
        result.diagnostic = candidates.diagnostic;
    }
    return result;
}

} // namespace agent_memory

#endif // AGENT_MEMORY_HAS_MDBX
