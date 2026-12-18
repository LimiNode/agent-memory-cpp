#include <agent_memory/retrieval/BoundedDiscoveryInternal.hpp>

#include <agent_memory/domain/ByteView.hpp>
#include <agent_memory/domain/ExternalObjectRef.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/lexical/ExactLexicalIndex.hpp>
#include <agent_memory/lexical/StandardTokenizer.hpp>
#include <agent_memory/storage/IDerivedPublicationStore.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <type_traits>

// Review-only consumer. The result sketches below are not installed.
namespace agent_memory::bounded_discovery {
namespace {

namespace am = agent_memory;

struct DocumentOrdinal { std::uint32_t value; };
struct PrototypeId { std::uint32_t value; };

am::BlobDigest fixture_digest(std::uint8_t marker) {
    am::BlobDigest digest;
    digest.value[0] = marker;
    return digest;
}

// Keep ordinals local; resolve canonical/versioned identity before fusion.
template<class Score>
struct RankedRow { DocumentOrdinal ordinal; Score score; };
template<class Score>
struct CandidateBatch {
    Generation generation;
    Scorer scorer;
    Coverage coverage;
    std::vector<RankedRow<Score>> rows;
};

// The derived alternative models an exact dependency set, not a claim that
// durable storage alone proves episode admission or that a DTO is approved.
using Provenance = std::variant<am::ResourceRevisionRef, std::vector<am::ExternalObjectRef>, am::DerivedPublication>;
struct VerifiedHit {
    am::KnowledgeUnitId unit;
    am::ProjectionVersionRef projection;
    Provenance provenance;
    am::ByteBuffer bytes;
    std::optional<double> disclosed_score;
};
struct Success { Coverage coverage; std::vector<VerifiedHit> hits; };
struct Refused { Failure reason; };
using Response = std::variant<Success, Refused>;

static_assert(!std::is_convertible_v<DocumentOrdinal, am::KnowledgeUnitId>);
static_assert(!std::is_convertible_v<DocumentOrdinal, PrototypeId>);
static_assert(!std::is_constructible_v<Response, Refused, std::vector<VerifiedHit>>);

int run_controls() {
    const auto d = fixture_digest;
    const Space a{{"model", 384}, "query/document", d(1), d(2)};
    Space b = a;
    b.model_digest = d(3);
    const ThqRecipe recipe{d(4), d(5), d(6), 1};
    constexpr LayerId fp{1}, thq{2}, tq{3}, pq{4}, i8{5}, lsq{6}, fp_b{7};
    const FilterStage filter{Prefilter::IntervalAdcThq4, thq, 128, d(19)};
    const Arm bm25{"q", "lex", Route::Postings, {}, {}, {}, Scorer::Bm25};
    const Arm dot{"q", "dense-a", Route::Flat, a, {}, fp, Scorer::Dot};
    const Arm cosine{"q", "dense-a", Route::Flat, a, {}, fp, Scorer::Cosine};
    const Arm ivf{"q", "ivf", Route::PrIvf, a, filter, tq, Scorer::Tq1Cosine};
    const Arm r4{"q", "r4", Route::ModernR4, a, filter, pq, Scorer::Tq1Pq8};
    const Arm direct{"q", "r4", Route::ModernR4, a, {}, i8, Scorer::Int8Direct};
    const Arm flat{"q", "lsq", Route::Flat, a, {}, lsq, Scorer::Lsq32};
    const EncodedLayer shared{thq, Codec::Thq4, a, 96, d(4), recipe, {}};
    const EncodedLayer residual{pq, Codec::Tq1Pq8, a, 64, d(7), recipe, thq};
    const EncodedLayer additive{lsq, Codec::Lsq32, a, 36, d(8), recipe, thq};
    const EncodedLayer plain{fp, Codec::Fp32, a, 1536, d(9), {}, {}};
    const auto profile = [](std::vector<Arm> arms, std::vector<EncodedLayer> layers) {
        const auto fusion = arms.size() > 1 ? Fusion::Rrf60 : Fusion::None;
        for(auto& arm : arms) {
            arm.parameters = fixture_digest(static_cast<std::uint8_t>(100 + int(arm.final_scorer)));
            if(arm.final_scorer == Scorer::Bm25 || arm.final_scorer == Scorer::Bm25Plus ||
               arm.final_scorer == Scorer::Bm25L) arm.bm25 = am::Bm25Options{};
            if(arm.final_scorer == Scorer::Bm25Plus || arm.final_scorer == Scorer::Bm25L)
                arm.delta = 0.5;
            if(arm.route == Route::ModernR4)
                arm.routing = RoutingScores{fixture_digest(46), fixture_digest(47),
                    Coarse::ThqInterval, Fine::SharedInt8Dot, fixture_digest(48)};
            if(arm.route == Route::PrIvf)
                arm.routing = RoutingScores{fixture_digest(49), fixture_digest(50),
                    Coarse::Fp32Dot, {}, {}};
            if(arm.prefilter) arm.candidates = arm.prefilter->shortlist;
        }
        ConfiguredProfile p{std::move(arms), fusion, {std::move(layers), {}}, 64, 32};
        for(const auto& l : p.build.layers) p.build.storage.push_back({l.id, Layout::RowKv, 1, 1});
        return p;
    };
    const auto input = [](const Space& space, std::string branch, std::string text, float marker) {
        return QualifiedEmbedding{"id", std::move(branch), std::move(text), space, {std::vector<float>(space.model.dimension, marker)}};
    };
    SearchRequest request{"id", {"search", {}, 10, {}}, {{{"q", "search", Derivation::Original, "", 5000}}, 8, 5300},
                          {input(a, "q", "search", 1)}};
    const auto resolve = [&](const ConfiguredProfile& p) {
        ResolvedRetrievalPlan plan{23, 15, "id", "scope", {}, p, request};
        for(const auto& arm : p.arms) {
            if(std::none_of(plan.indexes.begin(), plan.indexes.end(),
                            [&](const Generation& g) { return g.index == arm.index; })) {
                const auto n = static_cast<std::uint8_t>(plan.indexes.size() + 1);
                const auto ids = needed(p, arm.index);
                plan.indexes.push_back({arm.index, arm.index + "-incarnation", n, d(20 + n), d(50 + n),
                                        d(82), {ids.begin(), ids.end()}});
                if(arm.routing) plan.indexes.back().topology = arm.routing->topology;
            }
        }
        return plan;
    };
    for(const auto& p : {
            profile({bm25}, {}), profile({dot}, {plain}), profile({cosine}, {plain}),
            profile({ivf}, {shared, {tq, Codec::Tq1, a, 60, d(10), recipe, thq}}),
            profile({r4}, {shared, residual}),
            profile({direct}, {{i8, Codec::Int8Direct, a, 384, d(11), {}, {}}}),
            profile({flat}, {shared, additive}), profile({bm25, r4}, {shared, residual})}) {
        const auto plan = resolve(p);
        SelectionEvidence selection(plan);
        if(check_shape(p, request, plan, selection) ||
           check_shape(p, request, plan, selection) != Failure::AuthorityUnavailable) return 1;
    }
    for(auto method : {Scorer::Bm25Plus, Scorer::Bm25L, Scorer::Bm25F}) {
        auto arm = bm25;
        arm.final_scorer = method;
        const bool fields = method == Scorer::Bm25F;
        if(valid_layer_map(profile({arm}, {})) == fields) return 34;
        arm.field_schema = d(99);
        if(valid_layer_map(profile({arm}, {})) != fields) return 35;
    }
    auto normalized = direct;
    normalized.final_scorer = Scorer::Int8Cosine;
    const auto unscaled = profile({normalized}, {{i8, Codec::Int8Direct, a, 384, d(11), {}, {}}});
    const auto scaled = profile({normalized}, {{i8, Codec::Int8WithNorm, a, 392, d(12), {}, {}}});
    if(valid_layer_map(unscaled) || !valid_layer_map(scaled)) return 36;
    struct Side { Codec codec; Scorer scorer; std::uint32_t width; };
    for(const auto side : {Side{Codec::Lsq48, Scorer::Lsq48, 52}, Side{Codec::Plsq4, Scorer::Plsq4, 36},
                           Side{Codec::Plsq6, Scorer::Plsq6, 52}, Side{Codec::Rslm1, Scorer::Rslm1ScaledDot, 52}}) {
        auto arm = flat;
        arm.final_scorer = side.scorer;
        auto p = profile({arm}, {shared, {lsq, side.codec, a, side.width, d(42), recipe, thq}});
        const auto bound = resolve(p);
        SelectionEvidence selection(bound);
        if(check_shape(p, request, bound, selection)) return 37;
        p.build.layers.back().base.reset();
        if(valid_layer_map(p)) return 38;
    }
    const auto compact = profile({r4, flat}, {shared, residual, additive});
    // Sharing a final representation does not entitle IVF to search
    // an R4 generation, or let two models address the same dense index.
    auto other_route = r4;
    other_route.route = Route::PrIvf;
    if(valid_layer_map(profile({r4, other_route}, {shared, residual}))) return 61;
    auto other_space = dot;
    other_space.input_space = b;
    other_space.final_layer = fp_b;
    if(valid_layer_map(profile({dot, other_space},
            {plain, {fp_b, Codec::Fp32, b, 1536, d(12), {}, {}}}))) return 62;
    auto alternative = compact;
    auto& route = *alternative.arms.front().routing;
    route.coarse = Coarse::Tq1Pq8RawDot;
    route.coarse_parameters = d(210);
    route.fine = Fine::SharedFp16Dot;
    route.fine_parameters = d(211);
    const auto alternate = resolve(alternative);
    SelectionEvidence fresh_route(alternate), stale_route(resolve(compact));
    if(check_shape(alternative, request, alternate, fresh_route) ||
       check_shape(alternative, request, alternate, stale_route) != Failure::InconsistentSnapshot) return 63;
    auto mismatch = alternate;
    mismatch.indexes.front().topology = d(187);
    SelectionEvidence foreign_route(mismatch);
    if(check_shape(alternative, request, mismatch, foreign_route) != Failure::InconsistentSnapshot)
        return 64;
    route.fine_parameters.reset();
    if(valid_layer_map(alternative)) return 65;
    for(std::size_t i : {1, 2}) {
        auto wrong = compact;
        wrong.build.layers[i].base.reset();
        if(valid_layer_map(wrong)) return 2;
        wrong = compact;
        wrong.build.layers[i].thq->transform = d(71);
        if(valid_layer_map(wrong)) return 3;
        wrong = compact;
        wrong.build.layers[i].thq->thresholds = d(72);
        if(valid_layer_map(wrong)) return 4;
        wrong = compact;
        wrong.build.layers[i].thq->producer = d(73);
        if(valid_layer_map(wrong)) return 5;
        wrong = compact;
        wrong.build.layers[i].space = b;
        if(valid_layer_map(wrong)) return 6;
        wrong = compact;
        wrong.build.layers[i].base = wrong.build.layers[i].id;
        if(valid_layer_map(wrong)) return 7;
    }
    auto invalid = compact;
    std::swap(invalid.build.layers[0], invalid.build.layers[1]);
    if(valid_layer_map(invalid)) return 8;
    invalid = compact;
    invalid.build.storage.back().rows_per_value = 32;
    if(valid_layer_map(invalid)) return 9;
    invalid = compact;
    invalid.arms.front().final_layer = thq;
    if(valid_layer_map(invalid)) return 10;

    // Unknown selectors must not be interpreted as a known route or layout.
    invalid = compact;
    invalid.arms.back().route = static_cast<Route>(99);
    if(valid_layer_map(invalid)) return 148;
    invalid = compact;
    invalid.build.storage.front().layout = static_cast<Layout>(99);
    if(valid_layer_map(invalid)) return 149;
    invalid = compact;
    invalid.arms.front().routing->coarse = static_cast<Coarse>(99);
    if(valid_layer_map(invalid)) return 150;
    invalid = compact;
    invalid.arms.front().routing->fine = static_cast<Fine>(99);
    if(valid_layer_map(invalid)) return 151;
    invalid = compact;
    invalid.arms.front().prefilter->scorer = static_cast<Prefilter>(99);
    if(valid_layer_map(invalid)) return 152;
    for(bool metric : {false, true}) {
        auto space = a;
        if(metric) space.model.similarity_metric = static_cast<am::SimilarityMetric>(99);
        else space.model.pooling_mode = static_cast<am::PoolingMode>(99);
        auto malformed = profile({cosine}, {plain});
        malformed.arms.front().input_space = malformed.build.layers.front().space = space;
        if(valid_layer_map(malformed)) return metric ? 155 : 154;
    }
    // The branch can select postings alone, leaving a supplied dense
    // embedding unused. Matching copies are not validation of the input.
    const auto check_unused = [&](QualifiedEmbedding extra) {
        auto lexical = profile({bm25}, {});
        auto selected = resolve(lexical);
        selected.bound_request.external_embeddings = {std::move(extra)};
        SelectionEvidence once(selected);
        return check_shape(lexical, selected.bound_request, selected, once);
    };
    auto surplus = input(a, "q", "search", 1);
    surplus.space.model.dimension = 65537;
    surplus.value.values.resize(65537);
    if(check_unused(surplus) != Failure::UnsupportedInput) return 156;
    surplus.space.model.dimension = 65536;
    surplus.value.values.resize(65536);
    if(check_unused(surplus)) return 160;
    surplus.space.model.dimension = 0;
    surplus.value.values.clear();
    if(check_unused(surplus) != Failure::UnsupportedInput) return 161;
    if(check_unused(input(a, "orphan", "search", 1)) != Failure::UnsupportedInput) return 157;
    if(check_unused(input(a, "q", "replacement", 1)) != Failure::UnsupportedInput) return 158;
    surplus = input(a, "q", "search", 1);
    surplus.space.model_digest = {};
    if(check_unused(surplus) != Failure::UnsupportedInput) return 159;
    surplus = input(a, "q", "search", 1);
    surplus.space.model.pooling_mode = static_cast<am::PoolingMode>(99);
    if(check_unused(surplus) != Failure::UnsupportedInput) return 162;

    auto reused = resolve(compact);
    reused.indexes.back().ordinal_map = d(83);
    SelectionEvidence reuse_proof(reused);
    if(check_shape(compact, request, reused, reuse_proof) != Failure::InconsistentSnapshot) return 51;
    request.plan.branches.insert(request.plan.branches.end(), {
        {"r", "rewrite", Derivation::Rewrite, "q", 100},
        {"h", "hypothesis", Derivation::Hyde, "q", 50},
        {"d", "aspect", Derivation::Decomposition, "q", 100},
        {"g", "entity", Derivation::GraphDerived, "d", 50}});
    request.external_embeddings.push_back(input(a, "r", "rewrite", 2));
    request.external_embeddings.push_back(input(b, "h", "hypothesis", 3));
    const auto hybrid = profile({bm25, dot,
        {"r", "dense-a", Route::Flat, a, {}, fp, Scorer::Dot},
        {"h", "dense-b", Route::Flat, b, {}, fp_b, Scorer::Dot},
        {"d", "lex", Route::Postings, {}, {}, {}, Scorer::Bm25},
        {"g", "typed", Route::TypedReferences, {}, {}, {}, Scorer::RoleMatch}},
        {plain, {fp_b, Codec::Fp32, b, 1536, d(12), {}, {}}});
    const auto plan = resolve(hybrid);
    const auto check = [&](const SearchRequest& req, const ResolvedRetrievalPlan& live) {
        SelectionEvidence selection(plan);
        return check_shape(hybrid, req, live, selection);
    };
    if(plan.indexes.size() != 4 || check(request, plan)) return 11;
    {
        const auto method = request.plan.branches.back().derivation;
        request.plan.branches.back().derivation = static_cast<Derivation>(99);
        const auto unknown = resolve(hybrid);
        SelectionEvidence once(unknown);
        if(check_shape(hybrid, request, unknown, once) != Failure::UnsupportedInput) return 153;
        request.plan.branches.back().derivation = method;
    }
    auto wrong_input = request;
    std::swap(wrong_input.external_embeddings[0].value, wrong_input.external_embeddings[1].value);
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 12;
    wrong_input = request;
    wrong_input.external_embeddings[0].request_id = "another";
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 13;
    wrong_input = request;
    wrong_input.external_embeddings[2].space = a;
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 14;
    wrong_input = request;
    wrong_input.external_embeddings[0].space.preprocessing_digest = d(70);
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 15;
    wrong_input = request;
    wrong_input.plan.branches.back().parent = "g";
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 16;
    wrong_input = request;
    wrong_input.plan.branches[1].candidates++;
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 17;
    wrong_input = request;
    wrong_input.query.metadata_filters.push_back({"revision", "other"});
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 27;
    wrong_input = request;
    wrong_input.plan.branches.back().text = "different entity";
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 28;
    wrong_input = request;
    wrong_input.external_embeddings.pop_back();
    if(check(wrong_input, plan) != Failure::UnsupportedInput) return 29;
    auto changed = plan;
    changed.indexes[1].incarnation = "replacement";
    if(check(request, changed) != Failure::InconsistentSnapshot) return 18;
    changed = plan;
    changed.indexes[2].manifest = d(80);
    if(check(request, changed) != Failure::InconsistentSnapshot) return 19;
    changed = plan;
    ++changed.indexes[3].number;
    if(check(request, changed) != Failure::InconsistentSnapshot) return 20;
    changed = plan;
    ++changed.operation;
    if(check(request, changed) != Failure::InconsistentSnapshot) return 21;
    changed = plan;
    changed.profile.build.storage.front().layout = Layout::Blocks;
    if(check(request, changed) != Failure::InconsistentSnapshot) return 22;

    const auto rejects_profile_change = [&](const ConfiguredProfile& candidate) {
        SelectionEvidence selection(plan);
        return check_shape(candidate, request, plan, selection) == Failure::InconsistentSnapshot;
    };
    auto changed_profile = hybrid;
    changed_profile.build.layers.front().producer = d(91);
    if(!rejects_profile_change(changed_profile)) return 30;
    changed_profile = hybrid;
    changed_profile.arms[1].final_scorer = Scorer::Cosine;
    if(!rejects_profile_change(changed_profile)) return 31;
    changed_profile = hybrid;
    changed_profile.external_reranker_limit.reset();
    if(!rejects_profile_change(changed_profile)) return 32;
    if(valid_layer_map(profile({ivf}, {shared, {tq, Codec::Tq1, a, 52, d(10), recipe, thq}}))) return 33;

    OperationBudget shared_budget{{}, 1024};
    shared_budget.remaining[MetadataBytes] = 300;
    WorkVector stage{};
    stage[MetadataBytes] = 100;
    for(int branch = 0; branch != 3; ++branch)
        if(!shared_budget.charge(stage, 768, 256)) return 23;
    if(shared_budget.charge(stage, 1, 0) || shared_budget.peak != 1024 ||
       shared_budget.charge({}, 769, 256) || shared_budget.charge({}, 1, std::size_t(-1))) return 24;
    stage = {};
    stage[CodeBytes] = 1;
    shared_budget.remaining[CodeBytes] = 1;
    if(shared_budget.charge(stage, 1024, 1) || shared_budget.remaining[CodeBytes] != 1) return 25;

    const Response denied = Refused{Failure::BudgetExceeded};
    const Response approximate_empty = Success{Coverage::Approximate, {}};
    const VerifiedHit derived_shape{{}, {}, am::DerivedPublication{}, {1, 2}, {}};
    const am::ByteView borrowed{derived_shape.bytes.data(), derived_shape.bytes.size()};
    if(!std::holds_alternative<Refused>(denied) || borrowed.size != 2 ||
       std::get<Success>(approximate_empty).coverage == Coverage::Exhaustive ||
       derived_shape.disclosed_score ||
       !std::holds_alternative<am::DerivedPublication>(derived_shape.provenance)) return 26;
    // Lexical 2 > 3. Dense-A 3 > 2. A rank tie resolves by numeric unit ID.
    // Dense-B globally prefers 4, which must not enter the fused window.
    const Space small_a{{"model-a", 2, 0, am::SimilarityMetric::DotProduct}, "raw", d(1), d(2)};
    const Space small_b{{"model-b", 3, 0, am::SimilarityMetric::Cosine}, "raw", d(3), d(2)};
    request = {"id", {"search", {}, 1, {}}, {{{"q", "search", Derivation::Original, "", 6}}, 1, 6},
               {input(small_a, "q", "search", 1), input(small_b, "q", "search", 1)}};
    auto slice = profile({bm25, {"q", "dense-a", Route::Flat, small_a, {}, fp, Scorer::Dot},
                          {"q", "dense-b", Route::Flat, small_b, {}, fp_b, Scorer::Cosine}},
                         {{fp, Codec::Fp32, small_a, 8, d(9), {}, {}},
                          {fp_b, Codec::Fp32, small_b, 12, d(10), {}, {}}});
    for(auto& arm : slice.arms) arm.candidates = 2;
    slice.arms.front().bm25 = am::Bm25Options{1.5F, 0.75F};
    slice.rerank_window = 2;
    const auto selected = resolve(slice);
    const auto bind_source = [](am::KnowledgeUnitEnvelope& unit) {
        am::SourceRefSummary source;
        source.resource_id = am::ResourceId("article:" + std::to_string(unit.id.value()));
        am::ResourceBodyDigest body;
        body.bytes = am::sha256(unit.primary_text);
        source.resource_revision = am::ResourceRevisionRef{source.resource_id, 1, body};
        source.uri = "https://example.test/" + std::to_string(unit.id.value());
        source.preview = unit.primary_text;
        source.excerpt = am::TextRange{0, unit.primary_text.size()};
        source.quote_hash = am::compute_quote_hash(source.preview);
        unit.sources = {source};
        unit.content_hash_recipe_version = 2;
        unit.content_hash = am::compute_chunk_content_hash(unit.scope_id, unit.primary_text, unit.sources, 2);
    };
    const auto row = [&](unsigned id, std::string text, float x, std::vector<float> z) {
        am::SearchProjection projection;
        projection.scope_id = am::ScopeId("scope");
        projection.unit_id = am::KnowledgeUnitId(id);
        projection.version = {3, 1, 7, "original"};
        projection.body = std::move(text);
        am::KnowledgeUnitEnvelope unit;
        unit.id = projection.unit_id;
        unit.scope_id = projection.scope_id;
        unit.revision = projection.version.unit_revision_at_build;
        unit.primary_text = projection.body;
        bind_source(unit);
        return InputRow{unit, projection, {{fp, {{x, 0}}}, {fp_b, {std::move(z)}}}};
    };
    Population population{15, selected.indexes,
        {row(4, "other", -3, {1,1,1}), row(3, "search other", 2, {1,1,0}),
         row(2, "search search", 1, {1,0,0}), row(1, "search search search", 99, {1,1,1})}, {}, {}};
    // Freeze the publisher's evidence once per generation, before mutating the read window.
    const auto publish = [&](const ConfiguredProfile& p) {
        population.bindings.clear();
        for(const auto& layer : p.build.layers) {
            LayerBindings expected{layer.producer, {}, {}};
            for(const auto& owner : population.indexes)
                if(std::find(owner.installed.begin(), owner.installed.end(), layer.id) != owner.installed.end())
                    expected.owners.push_back(owner);
            for(const auto& item : population.rows) {
                const auto& v = item.vectors.at(layer.id).values;
                BlobDigest digest;
                digest.value = am::sha256({reinterpret_cast<const char*>(v.data()), v.size() * sizeof(float)});
                expected.rows.emplace(item.unit.id.value(), VectorBinding{
                    item.projection.version, item.unit.content_hash, digest});
            }
            population.bindings.emplace(layer.id, std::move(expected));
        }
    };
    // Independent vote fixture: one lexical arm and two identical dense rankings.
    {
        const auto old_window = population;
        const auto old_request = request;
        request.plan.total_candidates = request.plan.branches.front().candidates = 9;
        request.external_embeddings = {input(small_a, "q", "search", 1)};
        for (const bool twice : {false, true}) {
            auto p = profile({bm25, {"q", "channel-a", Route::Flat, small_a, {}, fp, Scorer::Dot}},
                             {{fp, Codec::Fp32, small_a, 8, d(9), {}, {}}});
            if (twice) {
                auto other = p.arms.back();
                other.index = "channel-b";
                other.final_layer = fp_b;
                p.arms.push_back(other);
                p.build.layers.push_back({fp_b, Codec::Fp32, small_a, 8, d(10), {}, {}});
                p.build.storage.push_back({fp_b, Layout::RowKv, 1, 1});
            }
            for (auto& arm : p.arms) arm.candidates = 3;
            if (!valid_layer_map(p)) return 201;
            const auto live = resolve(p);
            population = {15, live.indexes,
                {row(1, "search x x", 3, {3,0}), row(2, "search search search", 2, {2,0}),
                 row(3, "search search x", 1, {1,0})}, {}, {}};
            for (auto& item : population.rows) {
                if (!twice) item.vectors.erase(fp_b);
                population.grants.emplace(item.unit.id.value(),
                    Grant{item.projection.version, item.unit.content_hash, true});
            }
            publish(p);
            SelectionEvidence once(live);
            OperationBudget limit{{},65536};
            limit.remaining.fill(65536);
            const auto result = discover(request, live, once, population, limit);
            const auto* hits = std::get_if<Discovery>(&result);
            if(!hits || hits->coverage != Coverage::Exhaustive ||
               hits->order != (twice ? Order{1,2,3} : Order{2,1,3})) return 203;
            if(limit.remaining[FusionVotes] != 65536 - 3 * p.arms.size()) return 223;

            // A duplicate among disagreeing inputs is not neutral under additive RRF.
            // BestRank must be idempotent even before a group's truncation.
            auto mixed = p;
            mixed.fusion = Fusion::None;
            mixed.groups = {{{0, 1}, Fusion::BestRank, 2}};
            if(twice) mixed.groups.front().arms.push_back(2);
            mixed.fused_limit = 1;
            if(!valid_layer_map(mixed)) return 226;
            auto active = resolve(mixed);
            SelectionEvidence evidence(active);
            OperationBudget mixed_budget{{}, 65536};
            mixed_budget.remaining.fill(65536);
            mixed_budget.remaining[FusionVotes] = 3 * p.arms.size() + 2;
            auto mixed_result = discover(request, active, evidence, population, mixed_budget);
            const auto* stable = std::get_if<Discovery>(&mixed_result);
            if(!stable || stable->groups != std::vector<Order>{{1,2}} ||
               stable->order != Order{1} || stable->coverage != Coverage::Approximate ||
               mixed_budget.remaining[FusionVotes] != 0) return 227;

            p.groups = {{{0}, Fusion::None, 3}, {{1}, Fusion::None, 3}};
            if(twice) p.groups.back() = {{2, 1}, Fusion::Rrf60, 3};
            p.fused_limit = 3;
            const auto group_plan = resolve(p);
            const auto grouped = [&](const ConfiguredProfile& current, OperationBudget& budget) {
                SelectionEvidence chosen(group_plan);
                return discover(request, resolve(current), chosen, population, budget);
            };
            const auto allowance = [&] {
                OperationBudget budget{{}, (p.arms.size() * 3 + 9) * sizeof(Unit)};
                budget.remaining.fill(65536);
                budget.remaining[FusionVotes] = p.arms.size() * 3 + 6;
                budget.remaining[OutputBytes] = p.arms.size() * 3 * 16 + 9 * sizeof(Unit);
                return budget;
            };
            auto exact = allowance();
            const auto attempt = grouped(p, exact);
            const auto* family = std::get_if<Discovery>(&attempt);
            if(!family || family->order != Order{2,1,3} || family->coverage != Coverage::Exhaustive ||
               family->groups != std::vector<Order>{{2,3,1}, {1,2,3}} || !family->before_rerank.empty() ||
               family->ranks.size() != p.arms.size() || exact.remaining[OutputBytes] ||
               exact.remaining[FusionVotes] || exact.peak != exact.capacity) return 204;
            for(std::size_t i = 0; i != family->ranks.size(); ++i) {
                const auto& ranks = family->ranks[i];
                if(ranks.size() != 3) return 205;
                for(std::size_t r = 0; r != 3; ++r)
                    if(ranks[r].id != family->groups[i != 0][r] || ranks[r].rank != r + 1 ||
                       ranks[r].score != hits->ranks[i][r].score) return 206;
            }
            for(auto axis : {FusionVotes, OutputBytes, ScoredRows, WorkCount}) {
                auto short_by_one = allowance();
                if(axis == WorkCount) --short_by_one.capacity;
                else if(axis == ScoredRows) short_by_one.remaining[axis] = p.arms.size() * 3 - 1;
                else --short_by_one.remaining[axis];
                const auto refused = grouped(p, short_by_one);
                const auto* failure = std::get_if<Failure>(&refused);
                if(!failure || *failure != Failure::BudgetExceeded) return 207;
            }
            std::cout << "dense arms=" << 1 + twice << " flat winner=" << hits->order.front()
                      << " grouped order=2,1,3\n";
            if(!twice) continue;
            // Even another valid partition of the same installed layers needs new evidence.
            const auto stale = [&](ConfiguredProfile probe_profile) {
                auto budget = allowance();
                auto before = budget.remaining;
                const auto attempt = grouped(probe_profile, budget);
                const auto* error = std::get_if<Failure>(&attempt);
                return error && *error == Failure::InconsistentSnapshot && budget.remaining == before;
            };
            auto probe_profile = p;
            std::swap(probe_profile.groups.front().arms.front(), probe_profile.groups.back().arms.front());
            if(!stale(probe_profile)) return 208;
            probe_profile = p;
            --probe_profile.groups.back().candidates;
            if(!stale(probe_profile)) return 209;
            probe_profile = p;
            --probe_profile.fused_limit;
            if(!stale(probe_profile)) return 210;
            probe_profile = p;
            probe_profile.build.storage.front().exact_source = d(77);
            if(!stale(probe_profile)) return 211;
            probe_profile = p;
            for(const auto& bad : std::vector<FusionGroup>{
                    {{}, Fusion::None, 1}, {{1}, Fusion::None, 1}, {{0,2}, Fusion::Rrf60, 1},
                    {{1,1}, Fusion::Rrf60, 1}, {{2,3}, Fusion::Rrf60, 1}, {{1,2}, Fusion::None, 1},
                    {{1,2}, Fusion::Rrf60, 0}, {{1,2}, Fusion::Rrf60, 257}}) {
                probe_profile.groups.back() = bad;
                if(valid_layer_map(probe_profile)) return 212;
            }
            probe_profile = p;
            probe_profile.fused_limit = 0;
            if(valid_layer_map(probe_profile)) return 213;
            const auto execute = [&](const ConfiguredProfile& current) {
                const auto active = resolve(current);
                SelectionEvidence chosen(active);
                OperationBudget budget{{}, 65536};
                budget.remaining.fill(65536);
                return discover(request, active, chosen, population, budget);
            };
            // Policies are selected and bound independently at each level.
            probe_profile = p;
            probe_profile.groups.back().fusion = Fusion::BestRank;
            if(!stale(probe_profile) ||
               std::get<Discovery>(execute(probe_profile)).order != family->order) return 228;
            probe_profile = p;
            probe_profile.fusion = Fusion::BestRank;
            if(!stale(probe_profile) ||
               std::get<Discovery>(execute(probe_profile)).order != Order{1,2,3}) return 229;
            probe_profile.groups.back().fusion = Fusion::BestRank;
            probe_profile.groups.back().candidates = 1;
            const auto one_dense = std::get<Discovery>(execute(probe_profile));
            if(one_dense.coverage != Coverage::Approximate ||
               one_dense.groups != std::vector<Order>{{2,3,1}, {1}} ||
               one_dense.order != Order{1,2,3}) return 230;
            // Group quotas discard the second and third ranks. The remaining
            // two rank-one votes tie. Break the tie before the outer cutoff.
            probe_profile = p;
            for(auto& g : probe_profile.groups) g.candidates = 1;
            probe_profile.fused_limit = 1;
            const auto clipped = std::get<Discovery>(execute(probe_profile));
            if(clipped.coverage != Coverage::Approximate || clipped.order != Order{1} ||
               clipped.groups != std::vector<Order>{{2}, {1}}) return 214;
            probe_profile = p;
            probe_profile.groups = {{{2, 0, 1}, Fusion::Rrf60, 3}};
            probe_profile.fusion = Fusion::None;
            if(std::get<Discovery>(execute(probe_profile)).order != hits->order) return 215;
            // Keep the entire outer order for the trace. Dot only sees [2,1].
            request.plan.total_candidates = request.plan.branches.front().candidates = 11;
            probe_profile = p;
            probe_profile.arms.push_back(p.arms[1]);
            probe_profile.rerank_window = probe_profile.arms.back().candidates = 2;
            auto bad_partition = probe_profile;
            bad_partition.groups.back().arms.push_back(3);
            if(valid_layer_map(bad_partition)) return 216;
            bad_partition = probe_profile;
            bad_partition.fused_limit = 1;
            if(valid_layer_map(bad_partition)) return 217;
            const auto reranked = std::get<Discovery>(execute(probe_profile));
            if(reranked.before_rerank != Order{2,1,3} || reranked.order != Order{1,2} ||
               reranked.coverage != Coverage::Approximate || reranked.ranks.size() != 4 ||
               reranked.ranks.back().size() != 2 || reranked.groups != family->groups) return 218;
            population.grants.at(1).allowed = false;
            const auto admitted = std::get<Discovery>(execute(probe_profile));
            if(admitted.before_rerank != Order{2,3} || admitted.order != Order{2,3} ||
               admitted.coverage != Coverage::Exhaustive ||
               admitted.groups != std::vector<Order>{{2,3},{2,3}}) return 224;
            population.grants.at(1).allowed = true;
            request.query.limit = 0;
            const auto empty = resolve(probe_profile);
            SelectionEvidence none(empty);
            OperationBudget zero{{}, 0};
            const auto skipped = std::get<Discovery>(discover(request, empty, none, {}, zero));
            if(skipped.coverage != Coverage::Unknown || !skipped.ranks.empty() ||
               !skipped.groups.empty() || !skipped.before_rerank.empty() || !skipped.order.empty()) return 225;
            request.query.limit = 1;
            // Hold the model, representation and index fixed. An unrelated
            // resident row must not satisfy the selected detached source.
            probe_profile = p;
            probe_profile.build.storage.front().exact_source = d(77);
            if(std::get<Failure>(execute(probe_profile)) != Failure::InconsistentSnapshot) return 219;
            population.bindings.at(fp).exact_source = d(77);
            if(std::get<Failure>(execute(probe_profile)) != Failure::SourceUnavailable) return 220;
            for(auto& item : population.rows) {
                population.detached[fp].emplace(item.unit.id.value(), item.vectors.at(fp));
                item.vectors.erase(fp);
            }
            if(std::get<Discovery>(execute(probe_profile)).order != family->order) return 221;
            population.detached.at(fp).at(2).values.front() = 4;
            if(std::get<Failure>(execute(probe_profile)) != Failure::InconsistentSnapshot) return 222;
        }
        request = old_request;
        population = old_window;
    }
    publish(slice);
    for(const auto& item : population.rows) {
        const auto& p = item.projection;
        population.grants.emplace(p.unit_id.value(),
            Grant{p.version, item.unit.content_hash, p.unit_id.value() != 1});
    }
    const auto run = [&](const ResolvedRetrievalPlan& live, std::size_t rows) {
        SelectionEvidence proof(selected);
        OperationBudget budget{{}, 65536};
        budget.remaining.fill(65536);
        budget.remaining[ScoredRows] = rows;
        return discover(request, live, proof, population, budget);
    };
    const auto discovery = std::get<Discovery>(run(selected, 8));
    if(discovery.order != std::vector<Unit>{3, 2} || discovery.coverage != Coverage::Approximate ||
       discovery.ranks.size() != 3) return 39;
    const std::vector<Order> expected_ids{{2,3}, {3,2}, {3,2}};
    for(std::size_t i = 0; i != discovery.ranks.size(); ++i) {
        const auto& arm = discovery.ranks[i];
        if(arm.size() != 2 || !(arm[0].score > arm[1].score)) return 97;
        for(std::size_t j = 0; j != arm.size(); ++j)
            if(arm[j].id != expected_ids[i][j] || arm[j].rank != j + 1) return 98;
    }
    if(discovery.ranks[1][0].score != 2 || discovery.ranks[1][1].score != 1 ||
       std::abs(discovery.ranks[2][0].score - std::sqrt(2.0 / 3)) > 1e-6 ||
       std::abs(discovery.ranks[2][1].score - std::sqrt(1.0 / 3)) > 1e-6) return 99;
    // Eligible corpus: N=3, DF=2, 5 tokens. Both matching rows have
    // length 2. Accidentally counting denied ID 1 changes both scores.
    const auto idf = std::log(1.6);
    if(std::abs(discovery.ranks[0][0].score - idf * 5 / 3.725) > 1e-6 ||
       std::abs(discovery.ranks[0][1].score - idf * 2.5 / 2.725) > 1e-6) return 100;
    if(std::get<Failure>(run(selected, 7)) != Failure::BudgetExceeded) return 40;
    // Fresh approved descriptors, same producer and ordinal map. This
    // window still holds the old reader's independent vector evidence.
    const auto rejects_old_vectors = [&](auto change) {
        auto renewed = selected;
        change(renewed.indexes.back());
        auto previous = population;
        previous.indexes = renewed.indexes;
        SelectionEvidence once(renewed);
        OperationBudget limit{{}, 65536};
        limit.remaining.fill(65536);
        const auto attempt = discover(request, renewed, once, previous, limit);
        const auto* error = std::get_if<Failure>(&attempt);
        return error && *error == Failure::InconsistentSnapshot && limit.remaining[ScoredRows] == 65536;
    };
    if(!rejects_old_vectors([](Generation& g) { ++g.number; })) return 110;
    if(!rejects_old_vectors([](Generation& g) { g.incarnation += "-new"; })) return 111;
    if(!rejects_old_vectors([&](Generation& g) { g.manifest = d(96); })) return 112;
    if(!rejects_old_vectors([&](Generation& g) { g.profile = d(97); })) return 113;
    {
        const auto original = population;
        auto pair = profile({slice.arms[1], slice.arms[1]}, {slice.build.layers.front()});
        pair.arms.back().index = "also-uses-a";
        const auto live = resolve(pair);
        population.indexes = live.indexes;
        publish(pair);
        auto& owners = population.bindings.at(fp).owners;
        const auto shared_result = [&](std::size_t scores = 6) {
            SelectionEvidence once(live);
            OperationBudget limit{{}, 65536};
            limit.remaining.fill(65536);
            limit.remaining[ScoredRows] = scores;
            return discover(request, live, once, population, limit);
        };
        std::reverse(owners.begin(), owners.end());
        const auto hits = std::get<Discovery>(shared_result());
        if(hits.order != Order{3, 2} || hits.ranks.size() != 2 || owners.size() != 2) return 114;
        if(std::get<Failure>(shared_result(5)) != Failure::BudgetExceeded) return 118;
        const auto both = owners;
        owners[1] = owners[0];
        if(std::get<Failure>(shared_result()) != Failure::InconsistentSnapshot) return 115;
        owners.pop_back();
        if(std::get<Failure>(shared_result()) != Failure::InconsistentSnapshot) return 116;
        owners = both;
        owners.push_back(both.front());
        if(std::get<Failure>(shared_result()) != Failure::InconsistentSnapshot) return 117;
        population = original;
    }
    // Six (unit, score, rank) entries and two final IDs. A failure at
    // the last byte must not return any of the earlier rankings.
    for(std::size_t bytes : {111, 112}) {
        SelectionEvidence once(selected);
        OperationBudget limit{{}, 65536};
        limit.remaining.fill(65536);
        limit.remaining[OutputBytes] = bytes;
        const auto attempt = discover(request, selected, once, population, limit);
        if(bytes == 111) {
            const auto* error = std::get_if<Failure>(&attempt);
            if(!error || *error != Failure::BudgetExceeded) return 95;
        } else if(!std::holds_alternative<Discovery>(attempt) || limit.remaining[OutputBytes]) return 96;
    }
    {
        request.query.limit = 0;
        const auto empty = resolve(slice);
        SelectionEvidence once(empty);
        OperationBudget limit{{}, 0};
        const auto attempt = discover(request, empty, once, population, limit);
        const auto* skipped = std::get_if<Discovery>(&attempt);
        if(!skipped || !skipped->order.empty() || !skipped->ranks.empty() ||
           skipped->coverage != Coverage::Unknown || limit.peak) return 84;
        if(std::get<Failure>(discover(request, empty, once, population, limit)) !=
           Failure::AuthorityUnavailable) return 85;
        request.query.limit = 1;
    }
    {
        // Check the reverse mismatch in a first-stage arm, before
        // inspecting even the first missing grant.
        auto wrong = slice;
        wrong.arms[1].final_scorer = Scorer::Cosine;
        const auto live = resolve(wrong);
        auto unavailable = population;
        unavailable.grants.clear();
        SelectionEvidence once(live);
        OperationBudget limit{{}, 0};
        const auto attempt = discover(request, live, once, unavailable, limit);
        const auto* error = std::get_if<Failure>(&attempt);
        if(!error || *error != Failure::UnsupportedProfile) return 166;
    }
    {
        // A self-consistent envelope and a matching grant do not turn
        // the unassigned generation into a revision of a real resource.
        auto unresolved = population;
        auto& winner = unresolved.rows[1].unit;
        winner.sources.front().resource_revision->generation = 0;
        winner.content_hash = am::compute_chunk_content_hash(
            winner.scope_id, winner.primary_text, winner.sources, 2);
        unresolved.grants.at(winner.id.value()).content = winner.content_hash;
        SelectionEvidence once(selected);
        OperationBudget limit{{}, 65536};
        limit.remaining.fill(65536);
        const auto attempt = discover(request, selected, once, unresolved, limit);
        const auto* refused = std::get_if<Failure>(&attempt);
        if(!refused || *refused != Failure::InconsistentSnapshot ||
           limit.remaining[ScoredRows] != 65536) return 83;
    }
    {
        // Same exact RRF, but binary64 addition favors 10 over 2 in
        // this arm order. Both totals are 1/61 + 1/62 + 1/67.
        const auto save = request;
        const auto original_window = population;
        request.plan.total_candidates = request.plan.branches.front().candidates = 21;
        request.external_embeddings = {input(small_a, "q", "search", 1)};
        auto tied = profile({}, {});
        tied.fusion = Fusion::Rrf60;
        for(unsigned i = 0; i != 3; ++i) {
            const auto layer = LayerId(20+i);
            Arm arm{"q", "flat-" + std::to_string(i), Route::Flat, small_a, {}, layer, Scorer::Dot};
            arm.candidates = 7;
            arm.parameters = d(91);
            tied.arms.push_back(arm);
            tied.build.layers.push_back({layer, Codec::Fp32, small_a, 8,
                                         d(static_cast<std::uint8_t>(21+i)), {}, {}});
            tied.build.storage.push_back({layer, Layout::RowKv, 1, 1});
        }
        population = {15, {}, {}, {}, {}};
        const std::vector<Order> pools{{2,10,3,4,5,6,7}, {10,7,6,5,4,3,2}, {7,2,4,3,6,5,10}};
        for(const auto id : pools.front()) {
            auto item = row(unsigned(id), "body", 1, {});
            item.vectors.clear();
            for(unsigned i = 0; i != 3; ++i) {
                const auto& pool = pools[i];
                const auto position = std::find(pool.begin(), pool.end(), id);
                item.vectors.emplace(LayerId(20+i), am::Embedding{{float(pool.end()-position), 0}});
            }
            population.grants.emplace(id, Grant{item.projection.version, item.unit.content_hash, true});
            population.rows.push_back(std::move(item));
        }
        const auto arm_order = [](const Arm& x, const Arm& y) { return x.index < y.index; };
        do {
            const auto live = resolve(tied);
            population.indexes = live.indexes;
            publish(tied);
            SelectionEvidence once(live);
            OperationBudget limit{{}, 65536};
            limit.remaining.fill(65536);
            limit.remaining[OutputBytes] = 3 * 7 * 16 + 7 * 8;
            const auto result = std::get<Discovery>(discover(request, live, once, population, limit));
            if(result.order != Order{2,7,10,4,3,6,5} || result.coverage != Coverage::Exhaustive)
                return 79;
            if(limit.remaining[OutputBytes]) return 101;
            SelectionEvidence second(live);
            limit.remaining[OutputBytes] = 391;
            const auto short_result = discover(request, live, second, population, limit);
            const auto* error = std::get_if<Failure>(&short_result);
            if(!error || *error != Failure::BudgetExceeded || limit.remaining[OutputBytes] != 55)
                return 102;
        } while(std::next_permutation(tied.arms.begin(), tied.arms.end(), arm_order));
        request = save;
        population = original_window;
    }
    // Three serial stages keep all prior ranks. Dot has two retained IDs
    // and up to three input plus three output IDs. Cosine finishes with
    // six rank IDs and a two-ID output. A per-stage-only cap admits 63.
    for(std::size_t capacity : {63, 64}) {
        SelectionEvidence once(selected);
        OperationBudget limit{{}, capacity};
        limit.remaining.fill(65536);
        const auto attempt = discover(request, selected, once, population, limit);
        if(capacity == 63) {
            const auto* refused = std::get_if<Failure>(&attempt);
            if(!refused || *refused != Failure::BudgetExceeded ||
               limit.remaining[ScoredRows] != 65533) return 74;
        } else if(!std::holds_alternative<Discovery>(attempt) || limit.peak != 64) return 75;
    }
    // One query term is probed on all three admitted bodies, including
    // the miss. Repeating the same lexical arm spends those probes again.
    for(std::size_t probes : {2, 3}) {
        SelectionEvidence once(selected);
        OperationBudget limit{{}, 65536};
        limit.remaining.fill(65536);
        limit.remaining[Postings] = probes;
        const auto attempt = discover(request, selected, once, population, limit);
        if(probes == 2) {
            const auto* refused = std::get_if<Failure>(&attempt);
            if(!refused || *refused != Failure::BudgetExceeded ||
               limit.remaining[ScoredRows] != 65536) return 76;
        } else if(!std::holds_alternative<Discovery>(attempt) || limit.remaining[Postings]) return 77;
    }
    // The local reader validates each owner binding, including denied rows.
    // Four "scope", four "article:N", four "original" and both text
    // and preview of the 5, 12, 13 and 20 byte bodies: 188 logical bytes.
    const auto metadata_boundary = [&](std::size_t bytes, bool enough) {
        SelectionEvidence once(selected);
        OperationBudget limit{{}, 65536};
        limit.remaining.fill(65536);
        limit.remaining[MetadataBytes] = bytes;
        const auto attempt = discover(request, selected, once, population, limit);
        if(enough) return std::holds_alternative<Discovery>(attempt) &&
                          limit.remaining[MetadataBytes] == 0;
        const auto* refused = std::get_if<Failure>(&attempt);
        return refused && *refused == Failure::BudgetExceeded && limit.remaining[ScoredRows] == 65536;
    };
    if(!metadata_boundary(187, false)) return 72;
    if(!metadata_boundary(188, true)) return 73;
    // Denied owner 1 still pays for validating its supersession list.
    auto& history = population.rows.back().unit.supersedes;
    history.emplace_back(5);
    if(!metadata_boundary(195, false) || !metadata_boundary(196, true)) return 80;
    while(history.size() < 1024) history.emplace_back(history.size() + 5);
    if(!metadata_boundary(8380, true)) return 81;
    history.emplace_back(1029);
    if(!metadata_boundary(8388, false)) return 82;
    history.clear();
    auto stale = population;
    // Both rows are valid D=3 embeddings. A denied document must not
    // supply the final Cosine vector for an admitted document.
    std::swap(population.rows[2].vectors.at(fp_b), population.rows[3].vectors.at(fp_b));
    const auto crossed = run(selected, 8);
    if(!std::holds_alternative<Failure>(crossed) ||
       std::get<Failure>(crossed) != Failure::InconsistentSnapshot) return 86;
    const auto rejects_binding = [&](const auto& change) {
        population = stale;
        change(population.bindings.at(fp_b));
        const auto attempt = run(selected, 8);
        const auto* error = std::get_if<Failure>(&attempt);
        return error && *error == Failure::InconsistentSnapshot;
    };
    if(!rejects_binding([&](auto& b) { b.producer = d(9); })) return 87;
    if(!rejects_binding([&](auto& b) { b.owners.front().ordinal_map = d(83); })) return 88;
    if(!rejects_binding([](auto& b) { ++b.rows.at(2).version.projection_revision; })) return 89;
    if(!rejects_binding([](auto& b) { b.rows.at(2).content = b.rows.at(3).content; })) return 90;
    if(!rejects_binding([](auto& b) { b.rows.erase(2); })) return 91;
    if(!rejects_binding([](auto& b) { b.rows.at(2).bytes.value[0] ^= 1; })) return 92;
    population = stale;
    // Permission and the fused window precede this physical read. The
    // denied row and the unselected Cosine leader need no final bytes.
    population.rows[0].vectors.erase(fp_b);
    population.rows[3].vectors.clear();
    for(std::size_t bytes : {95, 96}) {
        SelectionEvidence once(selected);
        OperationBudget limit{{}, 65536};
        limit.remaining.fill(65536);
        // Two passes over 3 * D2 Dot and 2 * D3 Cosine FP32 rows.
        limit.remaining[CodeBytes] = bytes;
        const auto attempt = discover(request, selected, once, population, limit);
        if(bytes == 95) {
            const auto* error = std::get_if<Failure>(&attempt);
            if(!error || *error != Failure::BudgetExceeded || limit.remaining[CodeBytes] != 47)
                return 93;
        } else if(std::get<Discovery>(attempt).order != discovery.order || limit.remaining[CodeBytes])
            return 94;
    }
    population = stale;
    ++population.rows.front().projection.version.projection_revision;
    if(std::get<Failure>(run(selected, 8)) != Failure::InconsistentSnapshot) return 41;
    population = stale;
    population.grants.erase(1);
    if(std::get<Failure>(run(selected, 8)) != Failure::AuthorityUnavailable) return 42;
    population = stale;
    ++population.indexes.back().number;
    if(std::get<Failure>(run(selected, 8)) != Failure::InconsistentSnapshot) return 43;
    population = stale;
    auto altered = selected;
    altered.profile.arms.front().bm25->b = 0.1F;
    if(std::get<Failure>(run(altered, 8)) != Failure::InconsistentSnapshot) return 44;
    altered = selected;
    altered.profile.arms.front().parameters = d(211);
    if(std::get<Failure>(run(altered, 8)) != Failure::InconsistentSnapshot) return 45;
    const auto rejected = [&](const ConfiguredProfile& p, Failure why) {
        const auto chosen = resolve(p);
        SelectionEvidence proof(chosen);
        return check_shape(p, request, chosen, proof) == why;
    };
    auto unfunded = slice;
    ++unfunded.arms[1].candidates;
    if(!rejected(unfunded, Failure::BudgetExceeded)) return 46;
    auto stale_map = selected;
    stale_map.indexes[1].installed = {fp_b};
    SelectionEvidence map_proof(stale_map);
    if(check_shape(slice, request, stale_map, map_proof) != Failure::InconsistentSnapshot) return 47;
    population = stale;
    population.rows[1].vectors.at(fp_b).values.pop_back();
    if(std::get<Failure>(run(selected, 8)) != Failure::UnsupportedInput) return 49;
    // Neither an Original label nor a matching single grant certifies a
    // Conversation, Runtime Summary or mixed-source recipe.
    for(auto kind : {am::KnowledgeUnitKind::ConversationEpisode, am::KnowledgeUnitKind::Summary,
                     am::KnowledgeUnitKind::Relation}) {
        population = stale;
        population.rows.front().unit.kind = kind;
        const auto attempt = run(selected, 8);
        if(!std::holds_alternative<Failure>(attempt) ||
           std::get<Failure>(attempt) != Failure::UnsupportedProfile) return 51;
    }
    population = stale;
    population.rows[1].projection.kind = am::ProjectionKind::Summary;
    if(std::get<Failure>(run(selected, 8)) != Failure::UnsupportedProfile) return 52;
    population = stale;
    population.rows[1].unit.derived_from = am::KnowledgeUnitId(9);
    if(std::get<Failure>(run(selected, 8)) != Failure::UnsupportedProfile) return 53;
    population = stale;
    ++population.rows.back().unit.revision;
    if(std::get<Failure>(run(selected, 8)) != Failure::InconsistentSnapshot) return 54;
    population = stale;
    population.rows[1].unit.lifecycle_state = am::KnowledgeUnitLifecycleState::Erased;
    if(std::get<Failure>(run(selected, 8)) != Failure::InconsistentSnapshot) return 55;
    population = stale;
    population.rows[1].unit.scope_id = am::ScopeId("other");
    if(std::get<Failure>(run(selected, 8)) != Failure::InconsistentSnapshot) return 56;
    population = stale;
    population.rows[1].unit.primary_text += " changed";
    if(std::get<Failure>(run(selected, 8)) != Failure::InconsistentSnapshot) return 57;
    population = stale;
    population.grants[3].allowed = false;
    const auto revised = std::get<Discovery>(run(selected, 6));
    if(revised.order != Order{4, 2} || revised.coverage != Coverage::Exhaustive) return 50;
    // Absence of both row and grant is not equivalent to a denial.
    // The independently selected flat generation still names unit 3.
    population.rows.erase(population.rows.begin() + 1);
    population.grants.erase(3);
    const auto omitted = run(selected, 0); // refuse before the first score reservation
    if(!std::holds_alternative<Failure>(omitted) ||
       std::get<Failure>(omitted) != Failure::InconsistentSnapshot) return 104;
    // Even a denied or downstream-unselected key needs its manifest
    // identity, without having to read the corresponding vector.
    if(!rejects_binding([](auto& b) {
        b.rows.emplace(5, b.rows.at(1));
        b.rows.erase(1);
    })) return 105;
    if(!rejects_binding([](auto& b) { ++b.rows.at(4).version.projection_revision; })) return 106;
    if(!rejects_binding([](auto& b) { b.rows.at(1).bytes = {}; })) return 107;
    population = stale;
    request.plan.total_candidates += 4;
    ++request.plan.max_branches;
    request.plan.branches.push_back({"r", "rewrite", Derivation::Rewrite, "q", 4});
    request.external_embeddings.push_back(input(small_a, "r", "rewrite", 1));
    auto missing_original = slice;
    missing_original.arms[0].branch = missing_original.arms[1].branch = "r";
    if(!rejected(missing_original, Failure::UnsupportedProfile)) return 48;
    // Both branches admit the same positive match. No list is truncated,
    // yet the non-matching global Cosine winner never reaches stage two.
    population = stale;
    request.plan.branches.back().text = "search";
    request.external_embeddings.pop_back();
    auto narrowed = slice;
    narrowed.arms[1] = narrowed.arms[0];
    narrowed.arms[1].branch = "r";
    narrowed.build.layers.erase(narrowed.build.layers.begin());
    narrowed.build.storage.erase(narrowed.build.storage.begin());
    const auto rerank = resolve(narrowed);
    population.indexes = rerank.indexes;
    publish(narrowed);
    SelectionEvidence proof(rerank);
    OperationBudget budget{{}, 65536};
    budget.remaining.fill(65536);
    budget.remaining[ScoredRows] = 8;
    const auto reduced = std::get<Discovery>(discover(request, rerank, proof, population, budget));
    if(reduced.coverage != Coverage::Approximate || reduced.order != Order{3, 2} ||
       budget.remaining[ScoredRows] != 0 || budget.remaining[Postings] != 65530) return 58;
    SelectionEvidence repeated(rerank);
    budget.remaining[Postings] = 5;
    budget.remaining[ScoredRows] = 8;
    if(std::get<Failure>(discover(request, rerank, repeated, population, budget)) !=
       Failure::BudgetExceeded || budget.remaining[Postings] != 2 ||
       budget.remaining[ScoredRows] != 5) return 78;
    budget.remaining[Postings] = 65536;
    SelectionEvidence overdrawn(rerank);
    budget.remaining[ScoredRows] = 7;
    if(std::get<Failure>(discover(request, rerank, overdrawn, population, budget)) !=
       Failure::BudgetExceeded || budget.remaining[ScoredRows] != 1) return 59;
    for(auto& item : population.rows) {
        item.unit.primary_text = "other";
        item.projection.body = item.unit.primary_text;
        bind_source(item.unit);
        population.grants.at(item.unit.id.value()).content = item.unit.content_hash;
    }
    publish(narrowed);
    SelectionEvidence no_hits(rerank);
    budget.remaining[ScoredRows] = 6;
    const auto none = std::get<Discovery>(discover(request, rerank, no_hits, population, budget));
    if(none.coverage != Coverage::Approximate || !none.order.empty()) return 60;
    if(none.ranks.size() != 3 || !std::all_of(none.ranks.begin(), none.ranks.end(),
       [](const auto& arm) { return arm.empty(); })) return 103;
    // Neither an empty candidate window nor a matching unit revision can
    // authorize a different scoring operation or an extra source.
    auto incompatible = narrowed;
    incompatible.arms.back().final_scorer = Scorer::Dot;
    for(const std::size_t allowance : {0U, 65536U}) {
        const auto live = resolve(incompatible);
        SelectionEvidence once(live);
        OperationBudget untouched{{}, allowance};
        untouched.remaining.fill(allowance);
        const auto before = untouched.remaining;
        const auto result = discover(request, live, once, population, untouched);
        const auto* error = std::get_if<Failure>(&result);
        if(!error || *error != Failure::UnsupportedProfile) return 163;
        if(untouched.remaining != before || untouched.peak) return 164;
        if(std::get<Failure>(discover(request, live, once, population, untouched)) !=
           Failure::AuthorityUnavailable) return 165;
    }
    const auto refuses = [&](const ConfiguredProfile& p, Failure expected) {
        const auto live = resolve(p);
        SelectionEvidence one(live);
        budget.remaining.fill(65536);
        const auto attempt = discover(request, live, one, population, budget);
        const auto* failure = std::get_if<Failure>(&attempt);
        return failure && *failure == expected;
    };
    auto& owner = population.rows[1].unit;
    owner.sources.front().text_origin = am::SourceTextOrigin::DerivedExtraction;
    if(!refuses(narrowed, Failure::UnsupportedProfile)) return 70;
    bind_source(owner);
    ++owner.sources.front().resource_revision->generation;
    if(!refuses(narrowed, Failure::InconsistentSnapshot)) return 71;
    owner.content_hash = am::compute_chunk_content_hash(owner.scope_id, owner.primary_text, owner.sources, 2);
    if(!refuses(narrowed, Failure::InconsistentSnapshot)) return 69;
    bind_source(owner);
    if(!refuses(incompatible, Failure::UnsupportedProfile)) return 68;
    population.rows[1].unit.sources.push_back(population.rows[0].unit.sources.front());
    if(!am::is_valid_knowledge_unit_envelope(population.rows[1].unit)) return 66;
    if(!refuses(narrowed, Failure::UnsupportedProfile)) return 67;
    // Same three documents as #833. This in-memory profile is granted-only:
    // it has no authority for denied documents to influence N, DF or lengths.
    request = {"id", {"alpha alpha beta", {}, 1, {}},
               {{{"q", "alpha alpha beta", Derivation::Original, "", 3}}, 1, 3}, {}};
    auto postings = profile({bm25}, {});
    postings.arms[0].candidates = 3;
    postings.arms[0].bm25 = am::Bm25Options{1.2F, 0.75F};
    const auto full = resolve(postings);
    population = {15, full.indexes,
        {row(1, "alpha alpha alpha", 0, {}), row(2, "alpha", 0, {}), row(3, "beta", 0, {})}, {}, {}};
    for(auto& item : population.rows) {
        item.vectors.clear();
        population.grants.emplace(item.unit.id.value(),
            Grant{item.projection.version, item.unit.content_hash, true});
    }
    PostingMembers members{full.indexes, {}};
    for(const auto& item : population.rows)
        members.rows.emplace(item.unit.id.value(), PostingBinding{item.projection.version, item.unit.content_hash});
    const auto rank_window = [&] {
        SelectionEvidence once(full, members);
        OperationBudget allowance{{}, 65536};
        allowance.remaining.fill(65536);
        return std::get<Discovery>(discover(request, full, once, population, allowance));
    };
    if(rank_window().order != Order{1, 3, 2}) return 108;
    {
        auto newer = full;
        ++newer.indexes.front().number;
        auto updated = population;
        updated.indexes = newer.indexes;
        SelectionEvidence once(newer, members);
        OperationBudget allowance{{}, 65536};
        allowance.remaining.fill(65536);
        const auto attempt = discover(request, newer, once, updated, allowance);
        const auto* failure = std::get_if<Failure>(&attempt);
        if(!failure || *failure != Failure::InconsistentSnapshot ||
           allowance.remaining[ScoredRows] != 65536) return 125;
    }
    const auto rejects_window = [&](std::optional<PostingMembers> published) {
        SelectionEvidence once(full, std::move(published));
        OperationBudget allowance{{}, 65536};
        allowance.remaining.fill(65536);
        const auto attempt = discover(request, full, once, population, allowance);
        const auto* failure = std::get_if<Failure>(&attempt);
        return failure && *failure == Failure::InconsistentSnapshot && allowance.remaining[ScoredRows] == 65536;
    };
    const auto complete = population;
    population.rows.erase(population.rows.begin());
    population.grants.erase(1);
    if(!rejects_window(members)) return 119;
    auto other = row(4, "alpha alpha alpha", 0, {});
    population.grants.emplace(4, Grant{other.projection.version, other.unit.content_hash, true});
    population.rows.push_back(std::move(other));
    if(!rejects_window(members)) return 120;
    population.rows.clear();
    population.grants.clear();
    if(!rejects_window(std::nullopt) || !rejects_window(members)) return 121;
    {
        SelectionEvidence empty(full, PostingMembers{full.indexes, {}});
        OperationBudget allowance{{}, 65536};
        allowance.remaining.fill(65536);
        const auto result = std::get<Discovery>(discover(request, full, empty, population, allowance));
        if(!result.order.empty() || result.coverage != Coverage::Exhaustive ||
           result.ranks.size() != 1 || !result.ranks.front().empty()) return 122;
    }
    population = complete;
    population.grants.at(1).allowed = false;
    auto stale_member = members;
    ++stale_member.rows.at(1).version.projection_revision;
    if(!rejects_window(stale_member)) return 123;
    stale_member = members;
    stale_member.rows.at(1).content = members.rows.at(2).content;
    if(!rejects_window(stale_member) || !rejects_window(std::nullopt)) return 124;
    const auto subset = rank_window();
    if(subset.order != Order{2, 3} || subset.coverage != Coverage::Exhaustive ||
       subset.ranks.size() != 1 || subset.ranks[0].size() != 2 ||
       std::abs(subset.ranks[0][0].score - 2 * std::log(2.0)) > 2e-6 ||
       std::abs(subset.ranks[0][1].score - std::log(2.0)) > 2e-6) return 109;
    for(auto scorer : {Scorer::Bm25Plus, Scorer::Bm25L}) {
        auto variant = full;
        auto& arm = variant.profile.arms.front();
        arm.final_scorer = scorer;
        arm.parameters = d(170);
        arm.bm25.reset();
        if(valid_layer_map(variant.profile)) return 126;
        arm.bm25 = am::Bm25Options{1.2F, 0.75F};
        if(valid_layer_map(variant.profile)) return 127;
        arm.delta = 0.5;
        if(!valid_layer_map(variant.profile)) return 128;
        SelectionEvidence once(variant, members);
        OperationBudget allowance{{}, 65536};
        allowance.remaining.fill(65536);
        const auto attempt = discover(request, variant, once, population, allowance);
        const auto* hits = std::get_if<Discovery>(&attempt);
        if(!hits || hits->order != Order{2, 3} || hits->coverage != Coverage::Exhaustive) return 129;
        const double k = arm.bm25->k1;
        const auto expected = std::log(2.) * (scorer == Scorer::Bm25Plus ? 1.5 : 1.5*(k+1)/(k+1.5));
        if(std::abs(hits->ranks.at(0).at(0).score - 2*expected) > 2e-6 ||
           std::abs(hits->ranks.at(0).at(1).score - expected) > 2e-6) return 130;
        for(double bad_delta : {-1., std::numeric_limits<double>::quiet_NaN(),
                                std::numeric_limits<double>::infinity()}) {
            arm.delta = bad_delta;
            if(valid_layer_map(variant.profile)) return 131;
        }
        arm.delta = 0.;
        SelectionEvidence unshifted(variant, members);
        arm.delta = 1.;
        if(check_shape(variant.profile, request, variant, unshifted) != Failure::InconsistentSnapshot)
            return 132;
    }
    // All three arms share one publication. A missed term consumes
    // budget but never earns a delta. L switches the top two at delta=2.
    population = complete;
    request.query.text = request.plan.branches.front().text = "alpha absent alpha beta";
    request.plan.total_candidates = request.plan.branches.front().candidates = 9;
    auto family = postings;
    for(const auto scorer : {Scorer::Bm25Plus, Scorer::Bm25L}) {
        auto shifted = postings.arms[0];
        shifted.final_scorer = scorer;
        shifted.parameters = d(scorer == Scorer::Bm25L ? 181 : 182);
        shifted.delta = 2.;
        family.arms.push_back(shifted);
    }
    family.fusion = Fusion::Rrf60;
    const auto flat_attempt = [&](const ConfiguredProfile& config, std::size_t visits) {
        const auto live = resolve(config);
        SelectionEvidence once(live, members);
        OperationBudget allowance{{}, 65536};
        allowance.remaining.fill(65536);
        allowance.remaining[Postings] = visits;
        auto result = discover(request, live, once, population, allowance);
        return std::make_pair(std::move(result), allowance);
    };
    const auto shortfall = flat_attempt(family, 35);
    if(std::get<Failure>(shortfall.first) != Failure::BudgetExceeded ||
       shortfall.second.remaining[Postings] != 11 ||
       shortfall.second.remaining[ScoredRows] != 65536-6) return 133;
    const auto enough = flat_attempt(family, 36);
    const auto& combined = std::get<Discovery>(enough.first);
    if(enough.second.remaining[Postings] || enough.second.remaining[ScoredRows] != 65536-9 ||
       combined.order != Order{1,3,2} || combined.coverage != Coverage::Exhaustive ||
       combined.ranks.size() != 3) return 134;
    const auto exact_classic = [&] {
        am::ExactLexicalIndex exact;
        am::StandardTokenizer tokenizer;
        for(const auto& item : population.rows) {
            const auto& doc = item.unit;
            if(!population.grants.at(doc.id.value()).allowed) continue;
            const auto& source = *doc.sources.front().resource_revision;
            am::ResourceRevision revision;
            revision.resource_id = source.resource_id;
            revision.generation = source.generation;
            revision.body_digest = source.body_digest;
            exact.upsert({am::ChunkId(std::to_string(doc.id.value())), revision,
                          tokenizer.tokenize(doc.primary_text).tokens, {}});
        }
        am::LexicalSearchQuery query{{}, population.rows.size(), {}, postings.arms[0].bm25};
        for(const auto& term : tokenizer.tokenize(request.query.text).tokens)
            query.terms.push_back(term.text);
        return exact.search(query);
    };
    const auto oracle = exact_classic();
    if(oracle.size() != 3) return 135;
    for(std::size_t p = 0; p < 3; ++p) {
        const auto& ranks = combined.ranks[p];
        const Order expected = p == 2 ? Order{3,1,2} : Order{1,3,2};
        if(ranks.size() != expected.size()) return 136;
        for(std::size_t j = 0; j < ranks.size(); ++j) {
            const auto& hit = ranks[j];
            if(hit.id != expected[j] || hit.rank != j+1) return 137;
            if(!p && (oracle[j].chunk_id.value() != std::to_string(hit.id) ||
                      oracle[j].score != hit.score)) return 138;
            const double weight = std::log(4. / (hit.id == 3 ? 1.5 : 2.5));
            const double tf = hit.id == 1 ? 3 : 1;
            const double shifted_tf = tf / (.25 + .75 * tf * 3 / 5) + (p == 2 ? 2 : 0);
            const double value = 2.2 * shifted_tf / (1.2 + shifted_tf) + (p == 1 ? 2 : 0);
            if(std::abs(hit.score - (hit.id == 3 ? 1 : 2) * weight * value) > 2e-6) return 139;
        }
    }
    auto bad_shift = family;
    bad_shift.arms.front().delta = 0.;
    if(valid_layer_map(bad_shift)) return 140;
    bad_shift = family;
    bad_shift.arms[1].delta = std::numeric_limits<double>::max();
    if(std::get<Failure>(flat_attempt(bad_shift, 36).first) != Failure::UnsupportedInput) return 141;
    auto fields = bm25;
    fields.final_scorer = Scorer::Bm25F;
    fields.field_schema = d(99);
    fields.candidates = 3;
    if(std::get<Failure>(flat_attempt(profile({fields}, {}), 36).first) != Failure::UnsupportedProfile)
        return 142;
    const auto empty_lists = [&](std::size_t visits) {
        const auto result = flat_attempt(family, visits);
        const auto& lists = std::get<Discovery>(result.first);
        return lists.order.empty() && lists.coverage == Coverage::Exhaustive &&
            lists.ranks.size() == 3 && !result.second.remaining[Postings] &&
            std::all_of(lists.ranks.begin(), lists.ranks.end(), [](const auto& arm) { return arm.empty(); });
    };
    for(auto& item : population.grants) item.second.allowed = false;
    if(!empty_lists(0)) return 143;
    population = complete;
    request.query.text = request.plan.branches.front().text = "absent";
    if(!empty_lists(9)) return 144;
    request.query.text = request.plan.branches.front().text =
        "alpha beta alpha beta alpha beta alpha beta alpha beta";
    population.rows = {row(10, "alpha beta beta", 0, {}), row(2, "alpha beta beta", 0, {}),
                       row(1, "alpha", 0, {})};
    members.rows.clear();
    population.grants.clear();
    for(auto& item : population.rows) {
        item.vectors.clear();
        const auto& u = item.unit;
        members.rows.emplace(u.id.value(), PostingBinding{item.projection.version, u.content_hash});
        population.grants.emplace(u.id.value(), Grant{item.projection.version, u.content_hash, true});
    }
    const auto reference = exact_classic();
    const auto replay = std::get<Discovery>(flat_attempt(family, 90).first);
    if(reference.size() != 3 || replay.order != Order{2,10,1} ||
       replay.ranks[0][0].score != reference[0].score) return 145;
    for(const auto& list : replay.ranks)
        if(list.size() != 3 || list[0].id != 2 || list[1].id != 10 ||
           list[0].score != list[1].score) return 146;
    for(auto& arm : family.arms) arm.candidates = 1;
    const auto clipped = std::get<Discovery>(flat_attempt(family, 90).first);
    if(clipped.coverage != Coverage::Approximate || clipped.order != Order{2}) return 147;
    std::cout << "C++17 profile controls + BM25 / Dot RRF -> constrained Cosine, 2 spaces, 8 scored rows\n"
              << "Classic / Plus / L: one admitted posting view, three arms, 36 logical probes\n";
    return 0;
}

} // namespace
} // namespace agent_memory::bounded_discovery

int main() {
    return agent_memory::bounded_discovery::run_controls();
}
