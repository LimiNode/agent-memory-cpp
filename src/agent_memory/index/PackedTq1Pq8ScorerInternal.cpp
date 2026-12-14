#include "PackedTq1Pq8ScorerInternal.hpp"

#include <agent_memory/domain/Sha256.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace agent_memory::detail {
    namespace {

        constexpr std::size_t kDimension = 384;
        constexpr std::size_t kThqBytes = 96;
        constexpr std::size_t kTqBytes = 48;
        constexpr std::size_t kPqSubspaces = 8;
        constexpr std::size_t kPqWidth = 48;
        constexpr std::size_t kFinalBytes = 64;
        constexpr std::size_t kTqOffset = kThqBytes * 256;
        constexpr std::size_t kPqOffset = kTqOffset + kTqBytes * 256;
        constexpr double kTqCentroid = 0.7978846;
        constexpr std::array<std::uint64_t, 3> kSeeds{
            654605292835415893ULL, 8636605637963351413ULL, 1775280196666917949ULL
        };
        // Changing any kernel convention requires a different profile identity.
        constexpr std::string_view kProfile =
            "tq1-pq8/native-direct-v1;d384;cosine;thq96;final64;fp32le;"
            "wht256+128;lcg64:6364136223846793005:1442695040888963407;"
            "seeds:654605292835415893:8636605637963351413:1775280196666917949;"
            "centroid:0.7978846;lsb;double-lut;reduce:thq+tq-sum*scale+pq";

        static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559,
                      "packed TQ1+PQ8 requires IEEE 754 binary32");
        static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559,
                      "native-direct-v1 scoring requires IEEE 754 binary64");

        void hash_floats(Sha256Accumulator& hash, const std::vector<float>& values) {
            for(const auto value : values) {
                std::uint32_t bits = 0;
                std::memcpy(&bits, &value, sizeof(bits));
                std::array<char, 4> bytes{};
                for(unsigned lane = 0; lane < 4; ++lane) {
                    bytes[lane] = static_cast<char>((bits >> (lane * 8U)) & 255U);
                }
                hash.update({bytes.data(), bytes.size()});
            }
        }

        PackedTq1Pq8Identity model_identity(
            const std::vector<float>& thq, const std::vector<float>& pq
        ) {
            const auto finite = [](const auto& values) {
                return std::all_of(values.begin(), values.end(), [](float value) {
                    return std::isfinite(value);
                });
            };
            if(thq.size() != kDimension * 4 || pq.size() != kPqSubspaces * 256 * kPqWidth ||
               !finite(thq) || !finite(pq)) {
                throw std::invalid_argument("invalid TQ1+PQ8 model");
            }
            Sha256Accumulator hash;
            hash.update(kProfile);
            hash_floats(hash, thq);
            hash_floats(hash, pq);
            return hash.finish();
        }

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

        void wht(std::array<double, kDimension>& values) {
            std::size_t offset = 0;
            for(const auto size : {std::size_t{256}, std::size_t{128}}) {
                for(std::size_t width = 1; width < size; width *= 2) {
                    for(std::size_t base = 0; base < size; base += 2 * width) {
                        for(std::size_t lane = 0; lane < width; ++lane) {
                            const auto left = values[offset + base + lane];
                            const auto right = values[offset + base + width + lane];
                            values[offset + base + lane] = left + right;
                            values[offset + base + width + lane] = left - right;
                        }
                    }
                }
                const double scale = 1.0 / std::sqrt(static_cast<double>(size));
                for(std::size_t index = 0; index < size; ++index) {
                    values[offset + index] *= scale;
                }
                offset += size;
            }
        }

        auto permutation(std::uint64_t seed) {
            std::array<std::size_t, kDimension> order{};
            std::iota(order.begin(), order.end(), 0);
            auto state = seed;
            for(std::size_t index = kDimension - 1; index > 0; --index) {
                state = state * 6364136223846793005ULL + 1442695040888963407ULL;
                std::swap(order[index], order[(state >> 32U) % (index + 1)]);
            }
            return order;
        }

        std::array<double, kDimension> rotate(const std::vector<float>& query) {
            std::array<double, kDimension> result{};
            std::copy(query.begin(), query.end(), result.begin());
            wht(result);
            for(const auto seed : kSeeds) {
                const auto order = permutation(seed);
                const auto previous = result;
                for(std::size_t index = 0; index < kDimension; ++index) {
                    result[index] = previous[order[index]];
                }
                wht(result);
            }
            return result;
        }

    } // namespace

    PackedTq1Pq8Model::PackedTq1Pq8Model(
        std::vector<float> thq_centroids, std::vector<float> pq_centroids
    ) : m_thq_centroids(std::move(thq_centroids)), m_pq_centroids(std::move(pq_centroids)),
        m_identity(model_identity(m_thq_centroids, m_pq_centroids)) {}

    const PackedTq1Pq8Identity& PackedTq1Pq8Model::identity() const noexcept {
        return m_identity;
    }

    std::array<std::uint8_t, 64> PackedTq1Pq8Model::encode_side(
        const std::vector<float>& values, const std::vector<std::uint8_t>& base
    ) const {
        if(values.size() != kDimension || base.size() != kThqBytes ||
           m_thq_centroids.size() != kDimension * 4 ||
           m_pq_centroids.size() != kPqSubspaces * 256 * kPqWidth) {
            throw std::invalid_argument("invalid TQ1+PQ8 encoder shape");
        }
        std::array<std::uint8_t, 64> side{};
        const auto store = [&](std::size_t offset, float value) {
            if(!std::isfinite(value)) throw std::invalid_argument("nonfinite TQ1+PQ8 field");
            std::uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            for(unsigned lane = 0; lane < 4; ++lane)
                side[offset + lane] = static_cast<std::uint8_t>(bits >> (8 * lane));
        };
        std::vector<float> residual(kDimension);
        double norm2 = 0;
        for(std::size_t i = 0; i < kDimension; ++i) {
            const auto code = (base[i / 4] >> (2 * (i % 4))) & 3U;
            residual[i] = values[i] - m_thq_centroids[4 * i + code];
            if(!std::isfinite(residual[i])) throw std::invalid_argument("nonfinite TQ1+PQ8 residual");
            norm2 += static_cast<double>(residual[i]) * residual[i];
        }
        const float scale = norm2 <= 1e-24 ? 0.0F : static_cast<float>(std::sqrt(norm2 / kDimension));
        store(48, scale);
        auto correction = rotate(residual);
        for(std::size_t i = 0; i < kDimension; ++i) {
            const bool positive = correction[i] > 0;
            if(positive) side[i / 8] |= static_cast<std::uint8_t>(1U << (i % 8));
            correction[i] = positive ? kTqCentroid : -kTqCentroid;
        }
        for(auto it = kSeeds.rbegin(); it != kSeeds.rend(); ++it) {
            wht(correction);
            const auto order = permutation(*it);
            const auto previous = correction;
            for(std::size_t i = 0; i < kDimension; ++i) correction[order[i]] = previous[i];
        }
        wht(correction);
        double reconstructed2 = 0;
        for(std::size_t part = 0; part < kPqSubspaces; ++part) {
            double best = std::numeric_limits<double>::infinity();
            for(unsigned code = 0; code < 256; ++code) {
                double d2 = 0;
                for(std::size_t j = 0; j < kPqWidth; ++j) {
                    const auto i = part * kPqWidth + j;
                    const double error = residual[i] - scale * correction[i] -
                        m_pq_centroids[(part * 256 + code) * kPqWidth + j];
                    d2 += error * error;
                }
                if(d2 < best) {
                    best = d2;
                    side[52 + part] = static_cast<std::uint8_t>(code);
                }
            }
            for(std::size_t j = 0; j < kPqWidth; ++j) {
                const auto i = part * kPqWidth + j;
                const auto code = (base[i / 4] >> (2 * (i % 4))) & 3U;
                const double x = m_thq_centroids[4 * i + code] + scale * correction[i] +
                    m_pq_centroids[(part * 256 + side[52 + part]) * kPqWidth + j];
                reconstructed2 += x * x;
            }
        }
        const float norm = static_cast<float>(std::sqrt(reconstructed2));
        if(!(norm > 0)) throw std::invalid_argument("zero TQ1+PQ8 reconstruction");
        store(60, norm);
        return side;
    }

    PackedTq1Pq8Query PackedTq1Pq8Model::prepare(const std::vector<float>& query) const {
        if(m_thq_centroids.size() != kDimension * 4 ||
           m_pq_centroids.size() != kPqSubspaces * 256 * kPqWidth) {
            throw std::invalid_argument("TQ1+PQ8 model has no tables");
        }
        return PackedTq1Pq8Query(*this, query);
    }

    PackedTq1Pq8Query::PackedTq1Pq8Query(
        const PackedTq1Pq8Model& model, const std::vector<float>& query
    ) : m_identity(model.identity()) {
        if(query.size() != kDimension) {
            throw std::invalid_argument("TQ1+PQ8 query dimension mismatch");
        }
        double norm2 = 0.0;
        for(const auto coordinate : query) {
            if(!std::isfinite(coordinate)) {
                throw std::invalid_argument("TQ1+PQ8 query must be finite");
            }
            norm2 += static_cast<double>(coordinate) * coordinate;
        }
        if(norm2 == 0.0) {
            throw std::invalid_argument("TQ1+PQ8 cosine query must be nonzero");
        }
        m_query_norm = std::sqrt(norm2);
        m_luts.resize(kPqOffset + kPqSubspaces * 256);
        const auto rotated = rotate(query);
        for(std::size_t packed = 0; packed < 256; ++packed) {
            for(std::size_t byte = 0; byte < kThqBytes; ++byte) {
                double dot = 0.0;
                for(std::size_t lane = 0; lane < 4; ++lane) {
                    const auto dimension = byte * 4 + lane;
                    const auto level = (packed >> (lane * 2)) & 3U;
                    dot += static_cast<double>(model.m_thq_centroids[dimension * 4 + level])
                        * query[dimension];
                }
                m_luts[byte * 256 + packed] = dot;
            }
            for(std::size_t byte = 0; byte < kTqBytes; ++byte) {
                double dot = 0.0;
                for(std::size_t lane = 0; lane < 8; ++lane) {
                    const double sign = ((packed >> lane) & 1U) ? 1.0 : -1.0;
                    dot += sign * kTqCentroid * rotated[byte * 8 + lane];
                }
                m_luts[kTqOffset + byte * 256 + packed] = dot;
            }
            for(std::size_t subspace = 0; subspace < kPqSubspaces; ++subspace) {
                double dot = 0.0;
                for(std::size_t lane = 0; lane < kPqWidth; ++lane) {
                    dot += static_cast<double>(model.m_pq_centroids[
                        (subspace * 256 + packed) * kPqWidth + lane])
                        * query[subspace * kPqWidth + lane];
                }
                m_luts[kPqOffset + subspace * 256 + packed] = dot;
            }
        }
    }

    void PackedTq1Pq8Query::score_batch(
        const PackedTq1Pq8Identity& identity, std::string_view thq_rows,
        std::string_view final_rows, double* scores, std::size_t row_count,
        std::size_t max_rows
    ) const {
        if(m_luts.size() != kPqOffset + kPqSubspaces * 256 ||
           identity != m_identity || row_count > max_rows ||
           row_count > std::numeric_limits<std::size_t>::max() / kThqBytes ||
           thq_rows.size() != row_count * kThqBytes ||
           final_rows.size() != row_count * kFinalBytes ||
           (row_count != 0 && scores == nullptr)) {
            throw std::invalid_argument("TQ1+PQ8 batch identity, shape or budget mismatch");
        }
        for(std::size_t row = 0; row < row_count; ++row) {
            const auto* side = final_rows.data() + row * kFinalBytes;
            const auto scale = read_float(side + 48);
            const auto norm = read_float(side + 60);
            if(!std::isfinite(scale) || scale < 0.0F || !std::isfinite(norm) || norm <= 0.0F) {
                throw std::invalid_argument("invalid TQ1+PQ8 scale or final norm");
            }
        }
        for(std::size_t row = 0; row < row_count; ++row) {
            const auto* base = reinterpret_cast<const unsigned char*>(
                thq_rows.data() + row * kThqBytes);
            const auto* side = final_rows.data() + row * kFinalBytes;
            const auto* codes = reinterpret_cast<const unsigned char*>(side);
            double numerator = 0.0;
            for(std::size_t byte = 0; byte < kThqBytes; ++byte) {
                numerator += m_luts[byte * 256 + base[byte]];
            }
            double tq_dot = 0.0;
            for(std::size_t byte = 0; byte < kTqBytes; ++byte) {
                tq_dot += m_luts[kTqOffset + byte * 256 + codes[byte]];
            }
            numerator += tq_dot * read_float(side + 48);
            for(std::size_t subspace = 0; subspace < kPqSubspaces; ++subspace) {
                numerator += m_luts[kPqOffset + subspace * 256 + codes[52 + subspace]];
            }
            scores[row] = numerator / std::max(
                static_cast<double>(read_float(side + 60)) * m_query_norm,
                std::numeric_limits<double>::min());
        }
    }

} // namespace agent_memory::detail
