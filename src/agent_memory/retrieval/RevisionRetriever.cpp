#include "RevisionRetriever.hpp"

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
    case PlanningStatus::Cancelled:
        return Status::Unavailable;
    default:
        return Status::Invalid;
    }
}

template<class Output, class Execute>
Output RevisionRetriever::execute(const std::string& text, const QueryRun& run,
                                  QueryTrace* trace, Execute call) const {
    auto q = m_options;
    if (q.mode == Retrieval::All) q.mode = (m_pipeline.embedder || run.reuse)
        ? Retrieval::Hybrid : Retrieval::Lexical;
    const bool hybrid = q.mode == Retrieval::Hybrid;
    const bool dense = q.mode == Retrieval::Vector || (hybrid && q.fusion.vector > 0);
    auto plan = m_pipeline.plan(text, dense, run);
    if (trace) *trace = plan.trace;
    auto fail = [&](PlanningStatus reason) {
        if (trace) trace->status = reason;
        Output output;
        if constexpr (std::is_same_v<Output, Page>) output.status = refusal(reason);
        else output.m_status = refusal(reason);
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
    const auto read = m_read();
    if (auto stop = run.check(); stop != PlanningStatus::Ok) return fail(stop);
    auto output = call(q, read);
    if (auto stop = run.check(); stop != PlanningStatus::Ok) return fail(stop);
    return output;
}

Page RevisionRetriever::search(const std::string& text, const QueryRun& run,
                               const Cursor& cursor, QueryTrace* trace) const {
    return execute<Page>(text, run, trace, [&](const Query& q, const Read& read) {
        return m_store->search(q, read, cursor);
    });
}

Prepared RevisionRetriever::prepare(const std::string& text, const QueryRun& run,
                                    const Cursor& cursor, QueryTrace* trace) const {
    return execute<Prepared>(text, run, trace, [&](const Query& q, const Read& read) {
        return m_store->prepare(q, read, cursor);
    });
}

} // namespace agent_memory::revision
