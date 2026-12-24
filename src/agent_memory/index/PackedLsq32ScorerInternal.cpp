#include "PackedLsq32ScorerInternal.hpp"

#include <agent_memory/domain/Sha256.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

namespace agent_memory::detail {
    namespace {

        constexpr std::size_t kDimension = 384;
        constexpr std::size_t kStages = 32;
        constexpr std::size_t kThqBytes = 96;
        constexpr std::size_t kRowBytes = 132;
        constexpr std::size_t kThqModelBytes = kDimension * 4 * 4;
        constexpr std::size_t kStageModelBytes = kStages * 256 * kDimension * 4;
        constexpr std::size_t kStageOffset = kThqBytes * 256;
        constexpr std::size_t kLutEntries = kStageOffset + kStages * 256;
        constexpr std::string_view kProfile =
            "lsq32/native-additive-lut-v1;d384;cosine;thq96;stages32x256;"
            "row132;fp32le;double-lut;reduce:thq-byte+stage;norm:fp32-final";

        static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559,
                      "packed LSQ32 requires IEEE binary32");
        static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559,
                      "native additive scoring requires IEEE binary64");

        float read_float(const char* bytes) noexcept {
            std::uint32_t bits = 0;
            for(unsigned lane = 0; lane < 4; ++lane) {
                bits |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[lane]))
                    << (lane * 8U);
            }
            float value = 0.0F;
            std::memcpy(&value, &bits, sizeof(value));
            return value;
        }

        PackedLsq32Identity model_identity(std::string_view thq, std::string_view stages) {
            if(thq.size() != kThqModelBytes || stages.size() != kStageModelBytes) {
                throw std::invalid_argument("LSQ32 model shape mismatch");
            }
            for(const auto bytes : {thq, stages}) {
                for(std::size_t offset = 0; offset < bytes.size(); offset += 4) {
                    if(!std::isfinite(read_float(bytes.data() + offset))) {
                        throw std::invalid_argument("LSQ32 model must be finite");
                    }
                }
            }
            Sha256Accumulator hash;
            hash.update(kProfile);
            hash.update(thq);
            hash.update(stages);
            return hash.finish();
        }

    } // namespace

    PackedLsq32Model::PackedLsq32Model(std::string thq_centroids, std::string stage_codebooks)
        : m_thq_centroids(std::move(thq_centroids)),
          m_stage_codebooks(std::move(stage_codebooks)),
          m_identity(model_identity(m_thq_centroids, m_stage_codebooks)) {}

    const PackedLsq32Identity& PackedLsq32Model::identity() const noexcept {
        return m_identity;
    }

    PackedLsq32Query PackedLsq32Model::prepare(const std::vector<float>& query) const {
        if(m_thq_centroids.size() != kThqModelBytes || m_stage_codebooks.size() != kStageModelBytes) {
            throw std::invalid_argument("LSQ32 model has no tables");
        }
        return PackedLsq32Query(*this, query);
    }

    PackedLsq32Query::PackedLsq32Query(
        const PackedLsq32Model& model, const std::vector<float>& query
    ) : m_identity(model.identity()) {
        if(query.size() != kDimension) {
            throw std::invalid_argument("LSQ32 query dimension mismatch");
        }
        double norm2 = 0.0;
        for(const auto value : query) {
            if(!std::isfinite(value)) {
                throw std::invalid_argument("LSQ32 query must be finite");
            }
            norm2 += static_cast<double>(value) * value;
        }
        if(norm2 == 0.0) {
            throw std::invalid_argument("LSQ32 cosine query must be nonzero");
        }
        m_query_norm = std::sqrt(norm2);
        m_luts.resize(kLutEntries);
        for(std::size_t byte = 0; byte < kThqBytes; ++byte) {
            for(std::size_t packed = 0; packed < 256; ++packed) {
                double dot = 0.0;
                for(std::size_t lane = 0; lane < 4; ++lane) {
                    const auto dimension = byte * 4 + lane;
                    const auto level = (packed >> (lane * 2)) & 3U;
                    dot += static_cast<double>(read_float(model.m_thq_centroids.data()
                        + (dimension * 4 + level) * 4)) * query[dimension];
                }
                m_luts[byte * 256 + packed] = dot;
            }
        }
        for(std::size_t stage = 0; stage < kStages; ++stage) {
            for(std::size_t code = 0; code < 256; ++code) {
                const auto* center = model.m_stage_codebooks.data()
                    + (stage * 256 + code) * kDimension * 4;
                double dot = 0.0;
                for(std::size_t dimension = 0; dimension < kDimension; ++dimension) {
                    dot += static_cast<double>(read_float(center + dimension * 4)) * query[dimension];
                }
                m_luts[kStageOffset + stage * 256 + code] = dot;
            }
        }
    }

    void PackedLsq32Query::score_batch(
        const PackedLsq32Identity& identity, std::string_view rows, double* scores,
        std::size_t row_count, std::size_t max_rows
    ) const {
        if(m_luts.size() != kLutEntries || identity != m_identity || row_count > max_rows ||
           row_count > std::numeric_limits<std::size_t>::max() / kRowBytes ||
           rows.size() != row_count * kRowBytes || (row_count != 0 && scores == nullptr)) {
            throw std::invalid_argument("LSQ32 batch identity, shape or budget mismatch");
        }
        for(std::size_t row = 0; row < row_count; ++row) {
            const auto norm = read_float(rows.data() + row * kRowBytes + 128);
            if(!std::isfinite(norm) || norm <= 0.0F) {
                throw std::invalid_argument("LSQ32 final norm must be finite and positive");
            }
        }
        for(std::size_t row = 0; row < row_count; ++row) {
            const auto* bytes = rows.data() + row * kRowBytes;
            const auto* codes = reinterpret_cast<const unsigned char*>(bytes);
            double dot = 0.0;
            for(std::size_t byte = 0; byte < kThqBytes; ++byte) {
                dot += m_luts[byte * 256 + codes[byte]];
            }
            for(std::size_t stage = 0; stage < kStages; ++stage) {
                dot += m_luts[kStageOffset + stage * 256 + codes[kThqBytes + stage]];
            }
            scores[row] = dot / std::max(
                static_cast<double>(read_float(bytes + 128)) * m_query_norm,
                std::numeric_limits<double>::min());
        }
    }

} // namespace agent_memory::detail
