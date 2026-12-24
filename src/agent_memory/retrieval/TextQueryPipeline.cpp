#include "TextQueryPipeline.hpp"

#include <algorithm>
#include <cmath>
#include <new>
#include <stdexcept>
#include <utility>

namespace agent_memory {

    PlanningStatus QueryRun::check() const noexcept {
        if(cancel && cancel->load()) return PlanningStatus::Cancelled;
        if(deadline && std::chrono::steady_clock::now() >= *deadline) return PlanningStatus::Deadline;
        return PlanningStatus::Ok;
    }

    namespace {

        bool compatible(const EmbeddingModelInfo& a, const EmbeddingModelInfo& b) {
            return a.model_id == b.model_id && a.dimension == b.dimension
                && a.max_tokens == b.max_tokens && a.pooling_mode == b.pooling_mode
                && a.similarity_metric == b.similarity_metric && a.normalized == b.normalized;
        }

        bool conforming(const Embedding& embedding, const EmbeddingModelInfo& expected) {
            if(embedding.dimension() != expected.dimension) return false;
            double norm = 0;
            for(float value : embedding.values) norm += static_cast<double>(value) * value;
            return std::isfinite(norm) && norm > 0 && (!expected.normalized || std::abs(norm - 1) <= 0.0001);
        }

    } // namespace

    TextPlan TextQueryPipeline::plan(const std::string& text, bool dense,
                                     const QueryRun& run, bool allow_metadata) const {
        TextPlan result;
        auto& trace = result.trace;
        const auto refuse = [&](PlanningStatus status) {
            TextPlan empty;
            empty.trace = trace;
            empty.trace.status = status;
            return empty;
        };
        const auto charge = [&](std::size_t n) {
            if(n > run.max_bytes - trace.bytes) return false;
            trace.bytes += n;
            return true;
        };
        const auto before_call = [&] {
            if(auto s = run.check(); s != PlanningStatus::Ok) return s;
            if(run.permit_provider && !run.permit_provider()) return PlanningStatus::Refused;
            return run.check();
        };
        if(auto s = run.check(); s != PlanningStatus::Ok) return refuse(s);
        if(text.empty() || (analyzer && analysis_id.empty()) || analysis_id.size() > 1024
           || (run.reuse && !dense)) return refuse(PlanningStatus::Invalid);
        if(!charge(text.size())) return refuse(PlanningStatus::Exhausted);
        QueryAnalysis analysis;
        if(analyzer) {
            if(trace.calls == run.max_calls) return refuse(PlanningStatus::Exhausted);
            if(auto s = before_call(); s != PlanningStatus::Ok) return refuse(s);
            ++trace.calls;
            try {
                analysis = analyzer->analyze(text);
            } catch(const std::bad_alloc&) {
                throw;
            } catch(...) {
                const auto s = run.check();
                return refuse(s != PlanningStatus::Ok ? s : PlanningStatus::AnalysisFailed);
            }
            if(auto s = run.check(); s != PlanningStatus::Ok) return refuse(s);
            if(analysis.original != text) return refuse(PlanningStatus::Invalid);
            if((!allow_metadata && !analysis.required_filters.empty())
               || analysis.mode != RetrievalMode::HybridSearch
               || (analysis.plan != AnalysisPlan::SinglePass && analysis.plan != AnalysisPlan::None))
                return refuse(PlanningStatus::Unsupported);
            if(!charge(analysis.original.size()) || !charge(analysis.rewritten.size()))
                return refuse(PlanningStatus::Exhausted);
            for(const auto* fields : {&analysis.keywords, &analysis.aliases, &analysis.include_terms,
                                      &analysis.exclude_terms, &analysis.entities}) {
                for(const auto& term : *fields) {
                    if(term.empty()) return refuse(PlanningStatus::Invalid);
                    if(trace.terms == run.max_terms || !charge(term.size()))
                        return refuse(PlanningStatus::Exhausted);
                    ++trace.terms;
                }
            }
            for(const auto& filter : analysis.required_filters) {
                if(filter.key.empty()) return refuse(PlanningStatus::Invalid);
                if(trace.terms == run.max_terms || !charge(filter.key.size()) || !charge(filter.value.size()))
                    return refuse(PlanningStatus::Exhausted);
                ++trace.terms;
            }
        }
        const auto& input = analysis.rewritten.empty() ? text : analysis.rewritten;
        auto& query = result.query;
        if(analysis.keywords.empty()) query.text = input;
        for(const auto* fields : {&analysis.keywords, &analysis.aliases}) {
            for(const auto& term : *fields) {
                if(!query.text.empty()) query.text.push_back(' ');
                query.text += term;
            }
        }
        query.metadata_filters = std::move(analysis.required_filters);
        result.include_terms = std::move(analysis.include_terms);
        result.exclude_terms = std::move(analysis.exclude_terms);
        if(dense) {
            if(auto s = run.check(); s != PlanningStatus::Ok) return refuse(s);
            if(!embedder && !run.reuse) {
                if(!allow_lexical_fallback) return refuse(PlanningStatus::ModelFailed);
                trace.lexical_fallback = true;
            } else {
                if(recipe.empty() || recipe.size() > 256 || expected.model_id.empty()
                   || !expected.dimension || expected.dimension > 4096
                   || expected.similarity_metric != SimilarityMetric::Cosine
                   || (embedder && !compatible(expected, embedder->info())))
                    return refuse(PlanningStatus::Incompatible);
                if(!charge(input.size())) return refuse(PlanningStatus::Exhausted);
                if(run.reuse) {
                    const auto& saved = *run.reuse;
                    if(saved.input != input || saved.recipe != recipe
                       || saved.purpose != EmbeddingPurpose::Query || !conforming(saved.embedding, expected))
                        return refuse(PlanningStatus::Incompatible);
                    query.embedding = saved.embedding;
                    trace.reused = true;
                } else {
                    if(trace.calls == run.max_calls) return refuse(PlanningStatus::Exhausted);
                    if(auto s = before_call(); s != PlanningStatus::Ok) return refuse(s);
                    ++trace.calls;
                    try {
                        query.embedding = embedder->embed({input, EmbeddingPurpose::Query});
                    } catch(const std::bad_alloc&) {
                        throw;
                    } catch(const std::runtime_error&) {
                        if(auto s = run.check(); s != PlanningStatus::Ok) return refuse(s);
                        if(!allow_lexical_fallback) return refuse(PlanningStatus::ModelFailed);
                        trace.lexical_fallback = true;
                    } catch(...) {
                        const auto s = run.check();
                        return refuse(s != PlanningStatus::Ok ? s : PlanningStatus::ModelFailed);
                    }
                    if(auto s = run.check(); s != PlanningStatus::Ok) return refuse(s);
                    if(!compatible(expected, embedder->info())
                       || (query.embedding && !conforming(*query.embedding, expected)))
                        return refuse(PlanningStatus::Incompatible);
                }
                if(query.embedding) result.model_input = input;
            }
        }
        if(auto s = run.check(); s != PlanningStatus::Ok) return refuse(s);
        trace.status = PlanningStatus::Ok;
        return result;
    }

} // namespace agent_memory
