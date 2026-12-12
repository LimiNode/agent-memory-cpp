#include <agent_memory/domain/ByteView.hpp>
#include <agent_memory/index/VectorIndex.hpp>
#include <agent_memory/retrieval/RevisionBoundRetrieval.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

// Review-only value shapes. No index, persistence, host authority, or fake results.
namespace {

namespace am = agent_memory;

struct GenerationId { std::uint64_t value; };
struct UnitOrdinal { std::uint32_t value; };
struct PrototypeId { std::uint32_t value; };
struct RoutingAddress { std::uint32_t value; };
struct LocalCandidate { GenerationId generation; UnitOrdinal ordinal; };

enum class Route { Bm25, Exact, PrIvf, ModernR4, ThqAdc, Hybrid };
enum class Metric { Dot, Cosine, OrdinalL1, IntervalSquaredAdc, ReconstructedCosine };
enum class Normalization { None, L2 };
enum class Coverage { Exhaustive, Approximate, Incomplete, Unknown };
enum class Completion { Finished, BudgetExceeded, Refused };

struct RemainingWork {
    std::size_t visited_postings;  // Lexical and routed membership reads.
    std::size_t routing_probes;
    std::size_t unique_candidates;
    std::size_t scored_rows;
    std::size_t reranked_rows;
    std::size_t decoded_bytes;
};

struct VectorProfile {
    const char* model;
    const char* recipe;
    std::uint32_t dimensions;
    Metric metric;
    Normalization normalization;
    const char* layout_version;
    std::size_t code_bytes;
    std::size_t row_stride;
    const char* trained_artifact_id;  // Immutable codebook or threshold artifact identity.
};

struct CanonicalObservation {
    am::ScopeId scope;
    am::KnowledgeUnitId unit;
    std::uint64_t unit_revision;
    am::ProjectionKind projection;
    am::ProjectionVersionRef projection_version;
    am::ResourceRevisionRef source_revision;  // Raw Markdown example, not a universal source DTO.
};

struct CandidateObservation {
    LocalCandidate key;
    CanonicalObservation binding;
    double score;  // Finite route-specific score, oriented so higher is better.
};

struct RouteEvidence {
    Coverage coverage = Coverage::Unknown;
    Completion completion = Completion::Refused;
    bool exact_visit_scores = false;
};

struct SafeReplyShape {
    am::ByteBuffer verified_bytes;
    std::optional<double> disclosed_score;
    std::optional<std::size_t> disclosed_work;
};

struct Request {
    Route route;
    am::RetrievalQuery query;
};

struct Operation {
    const am::ScopeId& scope;
    RemainingWork remaining;
};

constexpr VectorProfile raw_dot{"fixture-model", "original-fp32", 384, Metric::Dot,
                                 Normalization::None, "fp32-le-v1", 1536, 1536, nullptr};
constexpr VectorProfile explicit_cosine{"fixture-model", "original-fp32", 384, Metric::Cosine,
                                        Normalization::None, "fp32-le-v1", 1536, 1536, nullptr};
constexpr VectorProfile thq{"fixture-model", "thq4-384", 384, Metric::IntervalSquaredAdc,
                             Normalization::L2, "packed-ordinal-draft", 96, 96, "threshold-fixture"};
constexpr VectorProfile int8{"fixture-model", "int8-384", 384, Metric::ReconstructedCosine,
                              Normalization::L2, "int8-reconstructed-control", 392, 392, "int8-fixture"};

Request bm25(am::RetrievalQuery query) { return {Route::Bm25, std::move(query)}; }

struct ExactControl {
    const VectorProfile& profile;
    am::VectorSearchQuery query;
};

ExactControl exact_control(const Request& request, const VectorProfile& profile, const Operation& operation) {
    if(request.route != Route::Exact || !request.query.embedding ||
       request.query.embedding->values.size() != profile.dimensions ||
       (profile.metric != Metric::Dot && profile.metric != Metric::Cosine)) {
        throw std::invalid_argument("fixture requires a matched exact query");
    }
    // The control index is selected by profile; its argument does not carry
    // metric or generation identity. Its limit is not final product K.
    return {profile, {*request.query.embedding, operation.remaining.scored_rows, {}}};
}

struct PrIvfStage { const Request& request; const VectorProfile& rerank; };
struct R4Stages {
    const Request& request;
    std::optional<VectorProfile> prefilter;
    const VectorProfile& final_scorer;
};

// The backend selects prototype IDs and routing addresses itself.
PrIvfStage pr_ivf(const Request& request) { return {request, explicit_cosine}; }
R4Stages modern_r4(const Request& request, bool use_thq) {
    return {request, use_thq ? std::optional<VectorProfile>{thq} : std::nullopt, int8};
}

am::ByteView thq_document_code(am::ByteView block, UnitOrdinal ordinal, const VectorProfile& profile) {
    const auto index = static_cast<std::size_t>(ordinal.value);
    if(!block.data || profile.dimensions == 0 || profile.dimensions % 4 != 0 ||
       profile.code_bytes != profile.dimensions / 4 || profile.code_bytes > profile.row_stride ||
       index > (std::numeric_limits<std::size_t>::max)() / profile.row_stride) {
        return {};
    }
    const auto offset = index * profile.row_stride;
    if(offset > block.size || profile.code_bytes > block.size - offset) return {};
    return {block.data + offset, profile.code_bytes};
}

struct PreparedThqQuery {
    const Request& request;
    const VectorProfile& profile;
    am::ByteView bounded_adc_table;
};

std::optional<PreparedThqQuery> thq_adc(const Request& request, am::ByteView table) {
    // Fixture-only byte shape: four binary32 costs per coordinate. Not a wire format.
    if(request.route != Route::ThqAdc || !table.data || table.size != thq.dimensions * 4U * 4U)
        return std::nullopt;
    return PreparedThqQuery{request, thq, table};
}

struct HybridInputs {
    Operation& operation;
    const Request& envelope;
    const Request& text;
    const Request& dense;
};
HybridInputs hybrid(Operation& operation, const Request& envelope, const Request& text, const Request& dense) {
    // Only the coordinator admits and releases. Both arms share one scope
    // and one remaining envelope, not independent copyable budgets.
    return {operation, envelope, text, dense};
}

constexpr bool route_completed_exhaustively(RouteEvidence evidence) {
    return evidence.completion == Completion::Finished && evidence.coverage == Coverage::Exhaustive;
}

constexpr bool ordered_before(double left_score, am::KnowledgeUnitId left_id,
                              double right_score, am::KnowledgeUnitId right_id) {
    return left_score != right_score ? left_score > right_score : left_id.value() < right_id.value();
}

static_assert(!std::is_convertible<UnitOrdinal, am::KnowledgeUnitId>::value);
static_assert(!std::is_convertible<RoutingAddress, PrototypeId>::value);
static_assert(!route_completed_exhaustively({Coverage::Approximate, Completion::Finished, true}));
static_assert(!route_completed_exhaustively({Coverage::Exhaustive, Completion::BudgetExceeded, true}));
static_assert(ordered_before(1, am::KnowledgeUnitId{2}, 1, am::KnowledgeUnitId{3}));

} // namespace

int main() {
    const RemainingWork work{4096, 32, 5000, 5000, 128, 1048576};
    const am::ScopeId scope;  // A shape-only placeholder, not a valid host grant.
    Operation operation{scope, work};
    const auto lexical = bm25({"bounded search", std::nullopt, 10, {}});
    Request exact{Route::Exact, {"", am::Embedding{std::vector<float>(384)}, 10, {}}};
    const auto dot = exact_control(exact, raw_dot, operation);
    const auto cosine = exact_control(exact, explicit_cosine, operation);
    const Request ivf_request{Route::PrIvf, exact.query};
    const Request r4_request{Route::ModernR4, exact.query};
    const Request thq_request{Route::ThqAdc, exact.query};
    const Request hybrid_request{Route::Hybrid, lexical.query};
    const auto ivf = pr_ivf(ivf_request);
    const auto r4 = modern_r4(r4_request, true);
    const auto direct = modern_r4(r4_request, false);
    const auto fused = hybrid(operation, hybrid_request, lexical, r4_request);

    const am::ByteBuffer codes(192, 0);
    const am::ByteBuffer adc_table(384 * 4 * 4, 0);
    const auto adc = thq_adc(thq_request, {adc_table.data(), adc_table.size()});
    if(!adc || thq_adc(thq_request, {adc_table.data(), adc_table.size() - 1}) ||
       thq_adc(exact, {adc_table.data(), adc_table.size()})) return 1;
    const am::ByteView packed{codes.data(), codes.size()};
    const auto code = thq_document_code(packed, UnitOrdinal{1}, adc->profile);
    const auto absent = thq_document_code(packed, UnitOrdinal{2}, adc->profile);
    const auto short_block = thq_document_code({codes.data(), 191}, UnitOrdinal{1}, adc->profile);
    const auto invalid = thq_document_code({nullptr, 192}, UnitOrdinal{0}, adc->profile);
    auto invalid_stride = adc->profile;
    invalid_stride.row_stride = (std::numeric_limits<std::size_t>::max)();
    const auto overflow = thq_document_code(packed, UnitOrdinal{2}, invalid_stride);
    const CandidateObservation observation{{GenerationId{1}, UnitOrdinal{7}},
        {am::ScopeId{}, am::KnowledgeUnitId{2}, 1, am::ProjectionKind::Original,
         {1, 1, 1, "fixture"}, {}}, 1.0};
    auto other = observation;
    other.key.ordinal = UnitOrdinal{1};
    other.binding.unit = am::KnowledgeUnitId{3};
    const SafeReplyShape undisclosed{};
    if(&fused.operation != &operation || fused.envelope.route != Route::Hybrid || fused.text.route != Route::Bm25 ||
       fused.dense.route != Route::ModernR4 || dot.profile.metric != Metric::Dot || dot.query.limit != work.scored_rows ||
       cosine.profile.metric != Metric::Cosine || cosine.query.embedding.values.size() != 384 ||
       ivf.request.route != Route::PrIvf || ivf.rerank.metric != Metric::Cosine ||
       !r4.prefilter || r4.prefilter->metric != Metric::IntervalSquaredAdc || direct.prefilter ||
       r4.final_scorer.metric != Metric::ReconstructedCosine || direct.final_scorer.metric != r4.final_scorer.metric ||
       code.size != 96 || code.data != codes.data() + 96 || absent.data || short_block.data || invalid.data ||
       overflow.data || adc->bounded_adc_table.size != adc_table.size() ||
       observation.key.ordinal.value <= other.key.ordinal.value ||
       !ordered_before(observation.score, observation.binding.unit, other.score, other.binding.unit) ||
       undisclosed.disclosed_score || undisclosed.disclosed_work) {
        return 1;
    }
    std::cout << "six review-only C++17 consumer shapes passed; no search backend executed\n";
}
