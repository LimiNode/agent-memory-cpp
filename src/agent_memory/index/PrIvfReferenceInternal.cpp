#include "PrIvfReferenceInternal.hpp"
#include "ExactNumericalPrimitivesInternal.hpp"

#include <agent_memory/domain/Sha256.hpp>

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <unordered_set>
#include <utility>

#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
#error The PR-IVF reference requires finite checks and unreassociated arithmetic.
#endif

namespace agent_memory::index_detail {
namespace {

constexpr std::string_view kProfile = "agent_memory.pr_ivf.original_fp32_cosine_fp64.reference.v1";
constexpr std::uint32_t kMaxDimension = 384;
constexpr std::uint32_t kMaxRows = 1024;
constexpr std::uint32_t kMaxCells = 256;
constexpr std::uint32_t kMaxPostings = 8192;
constexpr std::uint32_t kMaxField = 128;
constexpr std::size_t kMaxBytes = 3 * 1024 * 1024;
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);

void require(bool valid, const char* message) {
    if(!valid) throw std::invalid_argument(message);
}

bool valid_field(std::string_view value) {
    return !value.empty() && value.size() <= kMaxField && value.find('\0') == value.npos;
}

void require_fp_environment() {
    volatile float subnormal = std::numeric_limits<float>::denorm_min();
    require(std::fegetround() == FE_TONEAREST && static_cast<double>(subnormal) != 0.0,
            "PR-IVF requires nearest rounding and FP32 subnormal inputs");
}

void validate_embedding(const Embedding& embedding, std::size_t dimension) {
    require(embedding.values.size() == dimension, "PR-IVF vector dimension differs");
    for(const auto value : embedding.values) {
        require(std::isfinite(value), "PR-IVF vector contains a nonfinite value");
    }
}

void validate(const PrIvfDataset& data) {
    const auto& d = data.descriptor;
    require(valid_field(d.generation) && valid_field(d.scope.value()) &&
            valid_field(d.model) && valid_field(d.recipe), "invalid PR-IVF descriptor");
    require(d.dimension > 0 && d.dimension <= kMaxDimension, "invalid PR-IVF dimension");
    require(!data.rows.empty() && data.rows.size() <= kMaxRows, "invalid PR-IVF row count");
    require(!data.cells.empty() && data.cells.size() <= kMaxCells, "invalid PR-IVF cell count");
    std::unordered_set<std::uint64_t> ids;
    for(const auto& row : data.rows) {
        const auto& b = row.binding;
        require(!b.unit.empty() && ids.insert(b.unit.value()).second, "invalid or duplicate PR-IVF unit ID");
        require(is_valid_projection_version(b.projection) && valid_field(b.projection.derivation_fingerprint) &&
                valid_field(b.resource.value()) && b.resource_generation > 0, "malformed PR-IVF revision binding");
        validate_embedding(row.original, d.dimension);
    }
    std::vector<bool> covered(data.rows.size(), false);
    std::size_t remaining = kMaxPostings;
    for(const auto& cell : data.cells) {
        validate_embedding(cell.centroid, d.dimension);
        require(std::any_of(cell.centroid.values.begin(), cell.centroid.values.end(),
                            [](float value) { return value != 0.0F; }), "zero PR-IVF centroid");
        require(cell.ordinals.size() <= remaining, "too many PR-IVF postings");
        remaining -= cell.ordinals.size();
        std::vector<bool> seen(data.rows.size(), false);
        for(const auto ordinal : cell.ordinals) {
            require(ordinal < data.rows.size() && !seen[ordinal], "invalid or duplicate PR-IVF posting");
            covered[ordinal] = seen[ordinal] = true;
        }
    }
    require(std::all_of(covered.begin(), covered.end(), [](bool covered_row) { return covered_row; }),
            "PR-IVF posting sidecar does not cover its generation rows");
}

template<class UInt>
void write_int(ByteBuffer& out, UInt value) {
    static_assert(std::is_unsigned<UInt>::value);
    for(std::size_t i = 0; i < sizeof(UInt); ++i) {
        out.push_back(static_cast<std::uint8_t>(value & 0xffU));
        value >>= 8U;
    }
}

void write_field(ByteBuffer& out, std::string_view value) {
    write_int(out, static_cast<std::uint32_t>(value.size()));
    out.insert(out.end(), value.begin(), value.end());
}

void write_vector(ByteBuffer& out, const Embedding& embedding) {
    for(const auto value : embedding.values) {
        std::uint32_t bits{};
        std::memcpy(&bits, &value, sizeof(bits));
        write_int(out, bits);
    }
}

class Reader final {
public:
    explicit Reader(std::string_view bytes) : m_bytes(bytes) {}

    std::string_view take(std::size_t length) {
        require(length <= m_bytes.size(), "truncated PR-IVF payload");
        const auto result = m_bytes.substr(0, length);
        m_bytes.remove_prefix(length);
        return result;
    }

    template<class UInt = std::uint32_t>
    UInt number() {
        static_assert(std::is_unsigned<UInt>::value);
        const auto bytes = take(sizeof(UInt));
        UInt result = 0;
        for(std::size_t i = 0; i < bytes.size(); ++i) {
            result |= static_cast<UInt>(static_cast<unsigned char>(bytes[i])) << (8U * i);
        }
        return result;
    }

    std::string field() {
        const auto length = number();
        require(length > 0 && length <= kMaxField, "invalid PR-IVF field size");
        return std::string(take(length));
    }

    Embedding vector(std::size_t dimension) {
        require(dimension <= m_bytes.size() / sizeof(float), "truncated PR-IVF FP32 vector");
        Embedding result{std::vector<float>(dimension)};
        for(auto& coord : result.values) {
            const auto bits = number();
            std::memcpy(&coord, &bits, sizeof(coord));
        }
        return result;
    }

    bool empty() const noexcept { return m_bytes.empty(); }
    std::size_t remaining() const noexcept { return m_bytes.size(); }

private:
    std::string_view m_bytes;
};

struct Scored final {
    std::uint64_t id;
    std::size_t ordinal;
    double score;
};

double cosine(const Embedding& query, double query_norm, const Embedding& vector) {
    const auto row_norm = stable_l2_norm(vector);
    // Both bounded FP32 norms and their product fit binary64. No claim
    // of mathematical order for arbitrarily close computed scores.
    return query_norm == 0.0 || row_norm == 0.0 ? 0.0
        : compensated_dot_product(query, vector) / (query_norm * row_norm);
}

bool better(const Scored& lhs, const Scored& rhs) {
    return lhs.score == rhs.score ? lhs.id < rhs.id : lhs.score > rhs.score;
}

} // namespace

ByteBuffer freeze_pr_ivf_reference(const PrIvfDataset& dataset) {
    validate(dataset);
    const auto& d = dataset.descriptor;
    ByteBuffer bytes(kProfile.begin(), kProfile.end());
    write_field(bytes, d.generation);
    write_field(bytes, d.scope.value());
    write_field(bytes, d.model);
    write_field(bytes, d.recipe);
    write_int(bytes, d.dimension);
    write_int(bytes, static_cast<std::uint32_t>(dataset.rows.size()));
    write_int(bytes, static_cast<std::uint32_t>(dataset.cells.size()));
    for(const auto& row : dataset.rows) {
        const auto& b = row.binding;
        write_int(bytes, b.unit.value());
        write_int(bytes, b.projection.unit_revision_at_build);
        write_int(bytes, b.projection.projection_revision);
        write_int(bytes, b.projection.derivation_generation);
        write_field(bytes, b.projection.derivation_fingerprint);
        write_field(bytes, b.resource.value());
        write_int(bytes, b.resource_generation);
        bytes.insert(bytes.end(), b.source_sha256.begin(), b.source_sha256.end());
        write_vector(bytes, row.original);
    }
    for(const auto& cell : dataset.cells) {
        write_vector(bytes, cell.centroid);
        write_int(bytes, static_cast<std::uint32_t>(cell.ordinals.size()));
        for(const auto ordinal : cell.ordinals) write_int(bytes, ordinal);
    }
    return bytes;
}

PrIvfReferenceGeneration::PrIvfReferenceGeneration(PrIvfDataset dataset)
    : m_dataset(std::move(dataset)) {}

PrIvfReferenceGeneration PrIvfReferenceGeneration::reopen(
    ByteView bytes, std::size_t max_bytes, const PrIvfDigest& expected_digest,
    const PrIvfDescriptor& expected, const PrIvfIsCurrent& is_current
) {
    require(static_cast<bool>(is_current), "PR-IVF canonical observation required");
    require(bytes.size <= std::min(max_bytes, kMaxBytes), "PR-IVF byte budget exceeded");
    require(bytes.data && bytes.size > 0, "PR-IVF requires a nonempty binary payload");
    const std::string_view encoded(reinterpret_cast<const char*>(bytes.data), bytes.size);
    require(sha256(encoded) == expected_digest, "PR-IVF payload digest mismatch");
    Reader in(encoded);
    require(in.take(kProfile.size()) == kProfile, "incompatible PR-IVF profile");
    PrIvfDataset dataset{{in.field(), ScopeId{in.field()}, in.field(), in.field(), in.number()}, {}, {}};
    const auto& d = dataset.descriptor;
    require(d.generation == expected.generation && d.scope == expected.scope &&
            d.model == expected.model && d.recipe == expected.recipe &&
            d.dimension == expected.dimension, "incompatible PR-IVF descriptor");
    require(d.dimension > 0 && d.dimension <= kMaxDimension, "invalid PR-IVF dimension");
    const auto rows = in.number();
    const auto cells = in.number();
    require(rows > 0 && rows <= kMaxRows && cells > 0 && cells <= kMaxCells, "invalid PR-IVF sidecar counts");
    const auto coordinates = static_cast<std::size_t>(d.dimension) * sizeof(float);
    constexpr auto binding_min_bytes = 5U * sizeof(std::uint64_t) +
        2U * (sizeof(std::uint32_t) + 1U) + PrIvfDigest{}.size();
    require(rows * (binding_min_bytes + coordinates) + cells * (coordinates + sizeof(std::uint32_t))
                <= in.remaining(), "truncated PR-IVF declared sidecars");
    dataset.rows.reserve(rows);
    dataset.cells.reserve(cells);
    for(std::uint32_t i = 0; i < rows; ++i) {
        PrIvfBinding b{
            KnowledgeUnitId{in.number<std::uint64_t>()},
            {in.number<std::uint64_t>(), in.number<std::uint64_t>(), in.number<std::uint64_t>(), in.field()},
            ResourceId{in.field()}, in.number<std::uint64_t>(), {}};
        const auto digest = in.take(b.source_sha256.size());
        std::memcpy(b.source_sha256.data(), digest.data(), digest.size());
        dataset.rows.push_back({std::move(b), in.vector(d.dimension)});
    }
    std::uint32_t remaining = kMaxPostings;
    for(std::uint32_t i = 0; i < cells; ++i) {
        PrIvfCell cell{in.vector(d.dimension), {}};
        const auto postings = in.number();
        require(postings <= remaining, "too many PR-IVF postings");
        require(postings <= in.remaining() / sizeof(std::uint32_t), "truncated PR-IVF posting list");
        remaining -= postings;
        cell.ordinals.reserve(postings);
        for(std::uint32_t j = 0; j < postings; ++j) cell.ordinals.push_back(in.number());
        dataset.cells.push_back(std::move(cell));
    }
    require(in.empty(), "trailing bytes in PR-IVF payload");
    validate(dataset);
    for(const auto& row : dataset.rows) {
        require(is_current(d, row.binding), "stale PR-IVF canonical binding");
    }
    return PrIvfReferenceGeneration(std::move(dataset));
}

PrIvfRead PrIvfReferenceGeneration::search(
    const Embedding& query, std::size_t probes, std::size_t limit,
    PrIvfWorkLimits budgets, const PrIvfIsCurrent& is_current
) const {
    require(static_cast<bool>(is_current), "PR-IVF canonical observation required");
    require(probes > 0 && probes <= m_dataset.cells.size() && limit > 0, "invalid PR-IVF query limits");
    require_fp_environment();
    validate_embedding(query, m_dataset.descriptor.dimension);
    PrIvfRead result{PrIvfReadStatus::BudgetExceeded, 0, 0, 0, {}};
    if(m_dataset.cells.size() > budgets.centroids) return result;
    const auto query_norm = stable_l2_norm(query);

    std::vector<Scored> ranked_cells;
    ranked_cells.reserve(m_dataset.cells.size());
    for(std::size_t i = 0; i < m_dataset.cells.size(); ++i) {
        ranked_cells.push_back({i, i, cosine(query, query_norm, m_dataset.cells[i].centroid)});
    }
    result.centroids_scored = ranked_cells.size();
    std::partial_sort(ranked_cells.begin(), ranked_cells.begin() + static_cast<std::ptrdiff_t>(probes),
                      ranked_cells.end(), better);
    std::size_t remaining = budgets.postings;
    for(std::size_t i = 0; i < probes; ++i) {
        const auto count = m_dataset.cells[ranked_cells[i].ordinal].ordinals.size();
        if(count > remaining) return result;
        remaining -= count;
    }
    std::vector<Scored> candidates;
    candidates.reserve(std::min(m_dataset.rows.size(), budgets.candidates));
    std::vector<bool> seen(m_dataset.rows.size(), false);
    for(std::size_t i = 0; i < probes; ++i) {
        for(const auto ordinal : m_dataset.cells[ranked_cells[i].ordinal].ordinals) {
            ++result.postings_visited;
            if(seen[ordinal]) continue;
            if(candidates.size() == budgets.candidates) return result;
            seen[ordinal] = true;
            candidates.push_back({m_dataset.rows[ordinal].binding.unit.value(), ordinal, 0.0});
        }
    }
    for(const auto& candidate : candidates) {
        if(!is_current(m_dataset.descriptor, m_dataset.rows[candidate.ordinal].binding)) {
            result.status = PrIvfReadStatus::StaleBinding;
            return result;
        }
    }
    for(auto& candidate : candidates) {
        candidate.score = cosine(query, query_norm, m_dataset.rows[candidate.ordinal].original);
    }
    result.candidates_scored = candidates.size();
    const auto count = std::min(limit, candidates.size());
    std::partial_sort(candidates.begin(), candidates.begin() + static_cast<std::ptrdiff_t>(count),
                      candidates.end(), better);
    result.hits.reserve(count);
    for(std::size_t i = 0; i < count; ++i) {
        result.hits.push_back({m_dataset.rows[candidates[i].ordinal].binding, candidates[i].score});
    }
    result.status = probes == m_dataset.cells.size() ?
        PrIvfReadStatus::ExhaustiveInGeneration : PrIvfReadStatus::Approximate;
    return result;
}

} // namespace agent_memory::index_detail
