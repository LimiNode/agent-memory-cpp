#include <agent_memory/retrieval/RevisionRetriever.hpp>

#include <cmath>
#include <future>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <utility>

using namespace agent_memory;
using namespace agent_memory::revision;

namespace {

#define REQUIRE(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__) + ": " #x); } while (false)

struct Analyzer final : IQueryAnalyzer {
    QueryAnalysis analyze(const std::string& text) const override {
        QueryAnalysis a;
        a.original = text;
        if (text == "espresso") {
            a.rewritten = "coffee";
            a.keywords = {"coffee"};
            a.aliases = {"tea"};
            a.include_terms = {"drink"};
            a.exclude_terms = {"cold"};
        } else if (text == "private") a.required_filters.push_back({"topic", "books"});
        else if (text == "unsupported") a.plan = AnalysisPlan::RetrieveAndRerank;
        else if (text == "invalid") a.original = "another request";
        else if (text == "error") throw std::runtime_error("analyzer unavailable");
        return a;
    }
};

struct Provider final : IEmbedder {
    EmbeddingModelInfo model{"paired", 2, 128, SimilarityMetric::Cosine, PoolingMode::Mean, true};
    std::function<void()> during;
    std::vector<EmbeddingRequest> requests;
    Embedding output{{1,0}};
    const EmbeddingModelInfo& info() const noexcept override { return model; }
    Embedding embed(const EmbeddingRequest& r) override {
        requests.push_back(r);
        if (during) during();
        return output;
    }
};

TextQueryPipeline profile(const std::shared_ptr<Provider>& provider) {
    TextQueryPipeline p;
    p.analyzer = std::make_shared<Analyzer>();
    p.analysis_id = "drink:names/v1";
    p.embedder = provider;
    p.recipe = "paired/v1";
    p.expected = provider->model;
    return p;
}

void planning() {
    auto provider = std::make_shared<Provider>();
    auto p = profile(provider);
    const auto plan = p.plan("espresso", true);
    REQUIRE(plan.trace.status == PlanningStatus::Ok && plan.trace.calls == 2);
    REQUIRE(plan.trace.terms == 4 && plan.model_input == "coffee" && plan.query.text == "coffee tea");
    REQUIRE(provider->requests.size() == 1 && provider->requests.front().text == plan.model_input);
    REQUIRE(provider->requests.front().purpose == EmbeddingPurpose::Query);
    REQUIRE(plan.query.embedding && plan.query.embedding->dimension() == 2);
    REQUIRE(plan.include_terms[0] == "drink" && plan.exclude_terms[0] == "cold");
    QueryRun run;
    run.max_calls = 2;
    run.max_bytes = plan.trace.bytes;
    run.max_terms = 4;
    REQUIRE(p.plan("espresso", true, run).trace.status == PlanningStatus::Ok);
    auto fail = [&](const std::string& input, PlanningStatus status) {
        auto result = p.plan(input, true, run);
        REQUIRE(result.trace.status == status && !result.query.has_text() && !result.query.has_embedding());
        REQUIRE(result.model_input.empty() && result.include_terms.empty() && result.exclude_terms.empty());
    };
    --run.max_bytes;
    fail("espresso", PlanningStatus::Exhausted);
    ++run.max_bytes;
    --run.max_terms;
    fail("espresso", PlanningStatus::Exhausted);
    run = {};
    run.max_calls = 1;
    fail("espresso", PlanningStatus::Exhausted);
    run.max_calls = 0;
    fail("espresso", PlanningStatus::Exhausted);
    run = {};
    fail("private", PlanningStatus::Unsupported);
    REQUIRE(p.plan("private", false, {}, true).query.metadata_filters.front().key == "topic");
    fail("unsupported", PlanningStatus::Unsupported);
    fail("invalid", PlanningStatus::Invalid);
    fail("error", PlanningStatus::AnalysisFailed);
    REQUIRE(provider->requests.size() == 2);

    run.max_calls = 1;
    auto vector = std::make_shared<QueryVector>(QueryVector{
        plan.model_input, p.recipe, EmbeddingPurpose::Query, *plan.query.embedding});
    run.reuse = vector;
    p.allow_lexical_fallback = true;
    const auto reused = p.plan("espresso", true, run);
    REQUIRE(reused.trace.reused && reused.trace.calls == 1 && provider->requests.size() == 2);
    vector->purpose = EmbeddingPurpose::Document;
    fail("espresso", PlanningStatus::Incompatible);
    vector->purpose = EmbeddingPurpose::Query;
    fail("tomato", PlanningStatus::Incompatible);
    vector->recipe = "paired/v2";
    fail("espresso", PlanningStatus::Incompatible);
    vector->recipe = p.recipe;
    provider->model.model_id = "same size but different";
    fail("espresso", PlanningStatus::Incompatible);
    provider->model = p.expected;
    provider->output = {{0, 0}};
    run = {};
    for (auto v : {Embedding{{0,0}}, Embedding{{1}}, Embedding{{1,1}},
                   Embedding{{0, std::numeric_limits<float>::quiet_NaN()}}}) {
        provider->output = v;
        fail("espresso", PlanningStatus::Incompatible);
    }
    provider->output = {{1,0}};
    provider->during = [&] { provider->model.dimension = 3; };
    fail("espresso", PlanningStatus::Incompatible);
    provider->model = p.expected;
    provider->during = [] { throw std::runtime_error("model offline"); };
    REQUIRE(p.plan("espresso", true).trace.lexical_fallback);
    p.allow_lexical_fallback = false;
    fail("espresso", PlanningStatus::ModelFailed);
    p.embedder.reset();
    fail("espresso", PlanningStatus::ModelFailed);
    p.allow_lexical_fallback = true;
    REQUIRE(p.plan("espresso", true).trace.lexical_fallback);
}

void handoff() {
    const Space space{"site", ScopeId{"scope"}};
    RevisionStore store(space);
    std::uint64_t token = 0;
    auto put = [&](const std::string& text, std::uint64_t conversation) {
        Edit edit;
        edit.expected = store.next();
        edit.operation = ++token;
        edit.audit = {ActorRef{"author", ActorId{std::uint64_t{1}}}, 1, 4};
        Content c;
        c.kind = Kind::Observation;
        c.access = "local";
        c.target = EntryRef{{"demo", ConversationId{conversation}}, EntryId{token},
                            EventRevision{std::uint64_t{1}}};
        c.text = text;
        c.embedding = {1,0};
        c.embedding_recipe = "paired/v1";
        edit.content = c;
        auto created = store.apply(edit);
        REQUIRE(created.status == Status::Ok);
        return created.version;
    };
    auto coffee = put("Coffee drink", 1);
    auto tea = put("Tea drink", 2);
    put("Cold tea drink", 1);
    put("Coffee bean", 1);
    auto provider = std::make_shared<Provider>();
    auto p = profile(provider);
    bool allow_second = true;
    std::uint64_t generation = 1;
    auto authority = [&] {
        Read read;
        read.access = {"demo", generation, [](const Version&, std::string_view s) { return s == "local"; }};
        read.access.allows_conversation = [allow_second](const ConversationRef& ref) {
            return allow_second || ref.id == ConversationId{std::uint64_t{1}};
        };
        return read;
    };
    Query scope;
    scope.kind = Kind::Observation;
    scope.planner_inputs = {tea};
    RevisionRetriever service(store, authority, p, scope);
    const auto both = service.search("espresso");
    REQUIRE(both.status == Status::Ok && both.hits.size() == 2);
    REQUIRE(both.hits.front().finding.record.version == coffee);
    REQUIRE(both.hits.back().finding.record.version == tea);
    auto prepared = service.prepare("espresso");
    REQUIRE(prepared.status() == Status::Ok);
    REQUIRE(store.context(prepared, authority().access, 100).text == "Coffee drink\nTea drink\n");

    // Reentrant read is deliberate: external inference is outside the store.
    provider->during = [&] {
        REQUIRE(store.cut().sequence == 4);
        allow_second = false;
        ++generation;
    };
    auto blocked = service.search("espresso");
    REQUIRE(blocked.status == Status::Unavailable && blocked.hits.empty());
    REQUIRE(store.deliver(prepared, authority().access).status == Status::Stale);
    REQUIRE(store.context(prepared, authority().access, 100).text.empty());
    provider->during = {};
    auto local = RevisionRetriever(store, authority, p);
    auto later = std::async(std::launch::async, [&] { return local.search("espresso"); });
    REQUIRE(later.get().hits.size() == 1);
    REQUIRE(RevisionRetriever(store, authority).search("bean").hits.size() == 1);
    auto cancellation = std::make_shared<std::atomic<bool>>(true);
    QueryRun run;
    run.cancel = cancellation;
    QueryTrace trace;
    auto stopped = local.prepare("espresso", run, {}, &trace);
    REQUIRE(trace.status == PlanningStatus::Cancelled && trace.calls == 0);
    REQUIRE(stopped.status() == Status::Unavailable);
    REQUIRE(store.context(stopped, authority().access, 128).text.empty());
    cancellation->store(false);
    provider->during = [&] { cancellation->store(true); };
    auto late = local.search("espresso", run, {}, &trace);
    REQUIRE(trace.calls == 2 && trace.status == PlanningStatus::Cancelled);
    REQUIRE(late.status == Status::Unavailable && late.hits.empty() && !late.next);
    run = {};
    run.deadline = std::chrono::steady_clock::now();
    REQUIRE(local.prepare("espresso", run, {}, &trace).status() == Status::Exhausted);
    REQUIRE(trace.calls == 0 && trace.status == PlanningStatus::Deadline);
    provider->during = [] { throw std::runtime_error("transport"); };
    p.allow_lexical_fallback = true;
    RevisionRetriever fallback(store, authority, p);
    auto lexical = fallback.search("espresso", {}, {}, &trace);
    REQUIRE(lexical.status == Status::Ok && lexical.hits.size() == 1 && trace.lexical_fallback);
    Query dense;
    dense.mode = Retrieval::Vector;
    RevisionRetriever strict(store, authority, p, dense);
    REQUIRE(strict.search("espresso").status == Status::Unavailable);
    REQUIRE(strict.prepare("private", {}, {}, &trace).status() == Status::Invalid);
    REQUIRE(trace.status == PlanningStatus::Unsupported && trace.calls == 1);
}

} // namespace

int main() try {
    planning();
    handoff();
    std::cout << "PASS query pipeline and revision access handoff\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
