#include "RevisionRetriever.hpp"

#include <algorithm>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace agent_memory::revision {

RevisionRetriever::RevisionRetriever(const RevisionStore& store, std::function<Read()> read,
                                     TextQueryPipeline pipeline, Query options)
    : m_store(&store), m_read(std::move(read)), m_pipeline(std::move(pipeline)),
      m_options(std::move(options)) {
    if (!m_options.analysis_id.empty() && !m_pipeline.analysis_id.empty()
        && m_options.analysis_id != m_pipeline.analysis_id)
        throw std::invalid_argument("Query and tokenizer require a common analysis version");
    if (m_options.analysis_id.empty()) m_options.analysis_id = m_pipeline.analysis_id;
    if (!m_read || !m_options.text.empty() || !m_options.embedding.empty() || !m_options.embedding_recipe.empty()
        || !m_options.page_size || m_options.mode > Retrieval::Hybrid
        || (m_options.tokenizer && m_options.analysis_id.empty()))
        throw std::invalid_argument("Expected a read provider and an unbound query profile");
}

static Status refusal(PlanningStatus reason) {
    switch (reason) {
    case PlanningStatus::Exhausted:
    case PlanningStatus::Deadline:
        return Status::Exhausted;
    case PlanningStatus::AnalysisFailed:
    case PlanningStatus::ModelFailed:
    case PlanningStatus::Refused:
    case PlanningStatus::Cancelled:
        return Status::Unavailable;
    default:
        return Status::Invalid;
    }
}

template<class Output>
Output RevisionRetriever::execute(const std::string& text, const QueryRun& run,
                                  const Cursor& cursor, QueryTrace* trace) const {
    auto q = m_options;
    if (q.mode == Retrieval::All) q.mode = (m_pipeline.embedder || run.reuse)
        ? Retrieval::Hybrid : Retrieval::Lexical;
    const bool hybrid = q.mode == Retrieval::Hybrid;
    const bool dense = q.mode == Retrieval::Vector || (hybrid && q.fusion.vector > 0);
    Status admission = Status::Ok;
    std::size_t charged = 0;
    std::optional<Read> read;
    auto refresh = [&] {
        auto next = m_read();
        if (read) {
            if (read->access.audience != next.access.audience
                || read->access.generation != next.access.generation
                || bool(read->access.allows_conversation) != bool(next.access.allows_conversation)
                || read->valid_at != next.valid_at || !(read->known_at == next.known_at)) {
                admission = cursor ? Status::Stale : Status::Unavailable;
                return false;
            }
            next.max_visits = std::min(next.max_visits, read->max_visits);
        }
        read = std::move(next);
        return true;
    };
    auto guarded = run;
    if (!q.planner_inputs.empty()) {
        guarded.permit_provider = [&] {
            if (run.permit_provider && !run.permit_provider()) return false;
            if (!refresh()) return false;
            admission = m_store->check_inputs(q, *read, cursor, charged);
            return admission == Status::Ok;
        };
    }
    auto plan = m_pipeline.plan(text, dense, guarded);
    if (trace) *trace = plan.trace;
    auto fail = [&](PlanningStatus reason) {
        if (trace) trace->status = reason;
        Output output;
        const auto status = admission != Status::Ok ? admission : refusal(reason);
        if constexpr (std::is_same_v<Output, Page>) output.status = status;
        else output.m_status = status;
        return output;
    };
    if (plan.trace.status != PlanningStatus::Ok) return fail(plan.trace.status);
    if (plan.trace.lexical_fallback) {
        if (!hybrid || q.fusion.lexical <= 0) return fail(PlanningStatus::ModelFailed);
        q.mode = Retrieval::Lexical;
    }
    q.text = std::move(plan.query.text);
    if (plan.query.embedding) {
        q.embedding = std::move(plan.query.embedding->values);
        q.embedding_recipe = m_pipeline.recipe;
    }
    q.include_terms.insert(q.include_terms.end(), plan.include_terms.begin(), plan.include_terms.end());
    q.exclude_terms.insert(q.exclude_terms.end(), plan.exclude_terms.begin(), plan.exclude_terms.end());
    if (!refresh()) return fail(PlanningStatus::Refused);
    if (auto stop = run.check(); stop != PlanningStatus::Ok) return fail(stop);
    Output output;
    if constexpr (std::is_same_v<Output, Page>)
        output = m_store->search_planned(q, *read, cursor, charged);
    else
        output = m_store->prepare_planned(q, *read, cursor, charged);
    if (auto stop = run.check(); stop != PlanningStatus::Ok) return fail(stop);
    return output;
}

Page RevisionRetriever::search(const std::string& text, const QueryRun& run,
                               const Cursor& cursor, QueryTrace* trace) const {
    return execute<Page>(text, run, cursor, trace);
}

Prepared RevisionRetriever::prepare(const std::string& text, const QueryRun& run,
                                    const Cursor& cursor, QueryTrace* trace) const {
    return execute<Prepared>(text, run, cursor, trace);
}

} // namespace agent_memory::revision
