#include <agent_memory/index/ExactVectorIndex.hpp>

#include <algorithm>
#include <array>
#include <cfenv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
#error The numeric control requires strict floating-point arithmetic.
#endif

namespace {

using Values = std::vector<float>;
constexpr std::size_t max_dimensions = 4096;
constexpr std::size_t max_candidates = 1024;
const float tiny = std::numeric_limits<float>::denorm_min();
const float huge = std::numeric_limits<float>::max();

struct Candidate {
    std::uint64_t id;
    Values values;
};

struct Fixture {
    const char* name;
    Values query;
    std::vector<Candidate> rows;
};

struct Hit {
    std::uint64_t id;
    std::array<double, 3> scores;
};

void validate(const Values& query, const std::vector<Candidate>& rows) {
    if(query.empty() || query.size() > max_dimensions || rows.empty() || rows.size() > max_candidates) {
        throw std::invalid_argument("dimension or cardinality out of bounds");
    }
    const auto validate_values = [&](const Values& values) {
        if(values.size() != query.size() || !std::all_of(values.begin(), values.end(), [](float value) {
            return std::isfinite(value);
        })) {
            throw std::invalid_argument("incompatible or nonfinite vector");
        }
    };
    validate_values(query);
    for(const auto& row : rows) {
        validate_values(row.values);
    }
}

double scaled_norm(const Values& values) {
    double scale = 0.0;
    for(float value : values) {
        scale = std::max(scale, std::abs(static_cast<double>(value)));
    }
    if(scale == 0.0) {
        return 0.0;
    }
    double squares = 0.0;
    for(float value : values) {
        const double ratio = static_cast<double>(value) / scale;
        squares += ratio * ratio;
    }
    return scale * std::sqrt(squares);
}

Values normalize_fp32(const Values& values, double norm) {
    Values normalized(values.size(), 0.0F);
    if(norm != 0.0) {
        std::transform(values.begin(), values.end(), normalized.begin(), [norm](float value) {
            return static_cast<float>(static_cast<double>(value) / norm);
        });
    }
    return normalized;
}

double raw_dot(const Values& left, const Values& right) {
    double sum = 0.0;
    for(std::size_t i = 0; i < left.size(); ++i) {
        sum += static_cast<double>(left[i]) * static_cast<double>(right[i]);
    }
    return sum;
}

double compensated_dot(const Values& left, const Values& right) {
    double sum = 0.0;
    double correction = 0.0;
    for(std::size_t i = 0; i < left.size(); ++i) {
        const double product = static_cast<double>(left[i]) * static_cast<double>(right[i]);
        const double next = sum + product;
        correction += std::abs(sum) >= std::abs(product) ? (sum - next) + product : (product - next) + sum;
        sum = next;
    }
    return sum + correction;
}

std::vector<Hit> rank(std::vector<Hit> hits, std::size_t arm, std::size_t limit) {
    const auto better = [arm](const Hit& lhs, const Hit& rhs) {
        return lhs.scores[arm] != rhs.scores[arm] ? lhs.scores[arm] > rhs.scores[arm] : lhs.id < rhs.id;
    };
    std::partial_sort(hits.begin(), hits.begin() + static_cast<std::ptrdiff_t>(limit), hits.end(), better);
    hits.resize(limit);
    return hits;
}

std::string chunk_key(std::uint64_t id) {
    const auto text = std::to_string(id);
    return std::string(20 - text.size(), '0') + text;
}

void print_vector(const char* fixture, std::uint64_t id, const Values& original, const Values& normalized) {
    std::cout << "vector\t" << fixture << '\t' << id << std::hex << std::setfill('0');
    for(const auto* values : {&original, &normalized}) {
        std::cout << '\t';
        for(float value : *values) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            std::cout << std::setw(8) << bits;
        }
    }
    std::cout << std::dec << '\n';
}

void run(const Fixture& fixture) {
    using agent_memory::ChunkId;
    validate(fixture.query, fixture.rows);
    agent_memory::ExactVectorIndex actual({fixture.query.size(), agent_memory::SimilarityMetric::Cosine, false});
    const auto query_norm = scaled_norm(fixture.query);
    const auto query_fp32 = normalize_fp32(fixture.query, query_norm);
    print_vector(fixture.name, 0, fixture.query, query_fp32);
    std::vector<Hit> hits;
    for(const auto& row : fixture.rows) {
        const auto row_norm = scaled_norm(row.values);
        const auto row_fp32 = normalize_fp32(row.values, row_norm);
        const double cosine = row_norm == 0.0 || query_norm == 0.0 ? 0.0
            : compensated_dot(fixture.query, row.values) / (query_norm * row_norm);
        const std::array<double, 3> scores{raw_dot(fixture.query, row.values), raw_dot(query_fp32, row_fp32), cosine};
        if(!std::all_of(scores.begin(), scores.end(), [](double value) { return std::isfinite(value); })) {
            throw std::runtime_error("refusing to rank a nonfinite score");
        }
        hits.push_back({row.id, scores});
        actual.upsert({ChunkId{chunk_key(row.id)}, {row.values}, {}});
        print_vector(fixture.name, row.id, row.values, row_fp32);
        std::cout << "scores\t" << fixture.name << '\t' << row.id << std::hexfloat;
        for(double score : scores) {
            std::cout << '\t' << score;
        }
        std::cout << '\n';
    }
    const agent_memory::VectorSearchQuery search{{fixture.query}, fixture.rows.size(), {}};
    for(const auto& hit : actual.search(search)) {
        std::cout << "actual\t" << fixture.name << '\t' << std::stoull(hit.chunk_id.value()) << '\t'
                  << hit.score << '\n';
    }
    for(std::size_t arm = 0; arm < 3; ++arm) {
        for(std::size_t k : std::set<std::size_t>{1, std::min<std::size_t>(2, hits.size()), hits.size()}) {
            std::cout << "rank\t" << fixture.name << '\t' << "ABC"[arm] << '\t' << k;
            for(const auto& hit : rank(hits, arm, k)) {
                std::cout << '\t' << hit.id;
            }
            std::cout << '\n';
        }
    }
}

void expect_rejected(const Fixture& fixture) {
    try {
        validate(fixture.query, fixture.rows);
    } catch(const std::invalid_argument&) {
        std::cout << "reject\t" << fixture.name << '\n';
        return;
    }
    throw std::runtime_error(std::string("accepted invalid fixture: ") + fixture.name);
}

void check_environment() {
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559
        && std::numeric_limits<float>::digits == 24);
    static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559
        && std::numeric_limits<double>::digits == 53);
    // Volatile runtime operands expose flushing of subnormal inputs or results.
    volatile float min_normal = std::numeric_limits<float>::min();
    volatile float smallest = tiny;
    if(std::fegetround() != FE_TONEAREST || min_normal / 2.0F == 0.0F || static_cast<double>(smallest) == 0.0) {
        throw std::runtime_error("expected round-to-nearest and gradual underflow");
    }
}

} // namespace

int main() {
    try {
        std::cout.imbue(std::locale::classic());
        check_environment();
        std::cout << "source\t" << AGENT_MEMORY_COSINE_CONTROL_SOURCE << '\n';
        run({"magnitude", {1, 0}, {{6, {2, 0}}, {2, {0, 1}}, {3, {-4, 0}}, {1, {8, 6}}, {5, {-0.0F, 0}}, {4, {1, 0}}}});
        run({"near_tie", {1, 0}, {{10, {1, 0}}, {2, {1, 0x1p-12F}}, {4, {1, 0}}}});
        run({"binary64_near_tie", {1, 0}, {{2, {1, 0x1p-26F}}, {4, {1, 0}}}});
        run({"separated", {1, 0}, {{2, {1, 0x1p-8F}}, {4, {1, 0}}}});
        run({"cancellation", {huge, 1, huge}, {{4, {huge, 1, -huge}}, {2, {huge, 0, -huge}}, {1, {huge, -1, -huge}}}});
        run({"subnormal", {tiny}, {{3, {-tiny}}, {2, {tiny}}, {1, {-0.0F}}}});
        run({"zero_query", {-0.0F, 0}, {{3, {huge, tiny}}, {2, {-tiny, tiny}}, {1, {-0.0F, 0}}}});
        run({"mixed_extreme", {huge, tiny, -tiny}, {{3, {0, tiny, -tiny}}, {2, {0, tiny, tiny}}, {1, {huge, tiny, -tiny}}}});
        Fixture wide{"dim4096", Values(max_dimensions), {{2, Values(max_dimensions)}, {1, Values(max_dimensions)}}};
        for(std::size_t i = 0; i < max_dimensions; ++i) {
            wide.query[i] = static_cast<float>(static_cast<int>(i % 41) - 20) / 32.0F;
            wide.rows[0].values[i] = static_cast<float>(static_cast<int>(i % 61) - 30) / 16.0F;
            wide.rows[1].values[i] = i % 2 == 0 ? wide.query[i] * 4.0F : wide.query[i];
        }
        run(wide);

        const auto nan = std::numeric_limits<float>::quiet_NaN();
        const auto inf = std::numeric_limits<float>::infinity();
        expect_rejected({"nan_query", {nan}, {{1, {0}}}});
        expect_rejected({"nan_candidate", {0}, {{1, {nan}}}});
        expect_rejected({"inf_query", {inf}, {{1, {0}}}});
        expect_rejected({"inf_candidate", {0}, {{1, {-inf}}}});
        expect_rejected({"dim0", {}, {{1, {}}}});
        expect_rejected({"dim4097", Values(max_dimensions + 1), {{1, Values(max_dimensions + 1)}}});
        expect_rejected({"mismatched_dimension", {1}, {{1, {1, 1}}}});
        expect_rejected({"missing_candidate_vector", {1}, {{1, {}}}});
        Fixture cap{"cap1025", {1}, std::vector<Candidate>(max_candidates, {1, {1}})};
        for(std::size_t i = 0; i < cap.rows.size(); ++i) {
            cap.rows[i].id = i + 1;
        }
        validate(cap.query, cap.rows);
        std::cout << "accept\tcap1024\n";
        cap.rows.push_back({max_candidates + 1, {1}});
        expect_rejected(cap);
        return 0;
    } catch(const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
