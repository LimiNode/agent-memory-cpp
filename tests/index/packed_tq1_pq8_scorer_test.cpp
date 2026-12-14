#include <agent_memory/index/PackedTq1Pq8ScorerInternal.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <new>
#include <numeric>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {
    bool count_allocations = false;
    std::size_t allocations = 0;
}

void* operator new(std::size_t bytes) {
    if(count_allocations) {
        ++allocations;
    }
    if(auto* pointer = std::malloc(bytes == 0 ? 1 : bytes)) {
        return pointer;
    }
    throw std::bad_alloc();
}
void* operator new[](std::size_t bytes) { return ::operator new(bytes); }
void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }

namespace {
    using agent_memory::detail::PackedTq1Pq8Model;
    static_assert(!std::is_copy_assignable_v<PackedTq1Pq8Model>);
    static_assert(!std::is_copy_assignable_v<agent_memory::detail::PackedTq1Pq8Query>);
    constexpr std::size_t kDimension = 384;

    void require(bool condition, const char* message) {
        if(!condition) {
            throw std::runtime_error(message);
        }
    }

    template <typename Function>
    void rejects(Function&& function) {
        bool rejected = false;
        try {
            function();
        } catch(const std::invalid_argument&) {
            rejected = true;
        }
        require(rejected, "invalid argument accepted");
    }

    void put_float(std::string& bytes, std::size_t offset, float value) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, 4);
        for(unsigned lane = 0; lane < 4; ++lane) {
            bytes[offset + lane] = static_cast<char>((bits >> (lane * 8U)) & 255U);
        }
    }

    // Independent O(n^2) Walsh matrix, not the serving butterfly or its LUTs.
    std::array<double, kDimension> matrix_hadamard(
        const std::array<double, kDimension>& source
    ) {
        std::array<double, kDimension> result{};
        std::size_t offset = 0;
        for(const auto size : {std::size_t{256}, std::size_t{128}}) {
            for(std::size_t row = 0; row < size; ++row) {
                double sum = 0.0;
                for(std::size_t column = 0; column < size; ++column) {
                    auto parity = row & column;
                    bool negative = false;
                    while(parity != 0) {
                        negative = !negative;
                        parity &= parity - 1;
                    }
                    sum += (negative ? -1.0 : 1.0) * source[offset + column];
                }
                result[offset + row] = sum / std::sqrt(static_cast<double>(size));
            }
            offset += size;
        }
        return result;
    }

    std::array<double, kDimension> decode_residual(const unsigned char* signs, float scale) {
        std::array<double, kDimension> residual{};
        for(std::size_t dimension = 0; dimension < kDimension; ++dimension) {
            residual[dimension] = ((signs[dimension / 8] >> (dimension % 8)) & 1U)
                ? 0.7978846 * scale : -0.7978846 * scale;
        }
        residual = matrix_hadamard(residual);
        // Invert R = H P3 H P2 H P1 H, independently in original coordinates.
        for(const auto seed : {1775280196666917949ULL, 8636605637963351413ULL,
                              654605292835415893ULL}) {
            std::array<std::size_t, kDimension> order{};
            std::iota(order.begin(), order.end(), 0);
            std::uint64_t state = seed;
            for(std::size_t index = kDimension - 1; index > 0; --index) {
                state = state * 6364136223846793005ULL + 1442695040888963407ULL;
                std::swap(order[index], order[(state >> 32U) % (index + 1)]);
            }
            const auto previous = residual;
            for(std::size_t index = 0; index < kDimension; ++index) {
                residual[order[index]] = previous[index];
            }
            residual = matrix_hadamard(residual);
        }
        return residual;
    }
}

int main() {
    try {
        std::vector<float> thq(384 * 4), pq(8 * 256 * 48), query(384);
        for(std::size_t dimension = 0; dimension < 384; ++dimension) {
            query[dimension] = static_cast<float>(static_cast<int>(dimension % 23) - 11) / 32.0F;
            for(std::size_t level = 0; level < 4; ++level) {
                thq[dimension * 4 + level] = static_cast<float>(
                    static_cast<int>(level * 5 + dimension % 17) - 7) / 256.0F;
            }
        }
        for(std::size_t index = 0; index < pq.size(); ++index) {
            pq[index] = static_cast<float>(static_cast<int>(index % 41) - 20) / 8192.0F;
        }
        const PackedTq1Pq8Model model(thq, pq);
        // Independently computed SHA-256(profile || THQ FP32LE || PQ FP32LE).
        const agent_memory::detail::PackedTq1Pq8Identity golden_identity{
            0xe2, 0xf8, 0x93, 0x83, 0xd6, 0xb7, 0x96, 0x02,
            0x8c, 0xd0, 0x33, 0x18, 0x15, 0x8d, 0x77, 0x1d,
            0xbd, 0xef, 0x35, 0x93, 0xa9, 0x95, 0xc3, 0xb2,
            0x10, 0x43, 0xe5, 0x84, 0x0d, 0xfe, 0x3e, 0x37
        };
        require(model.identity() == golden_identity, "profile/model digest differs from golden");
        require(model.identity() == PackedTq1Pq8Model(thq, pq).identity(), "unstable identity");
        auto other_thq = thq;
        other_thq[0] += 0.125F;
        const PackedTq1Pq8Model other_model(other_thq, pq);
        require(model.identity() != other_model.identity(), "THQ model excluded from identity");
        auto other_pq = pq;
        other_pq.back() += 0.125F;
        require(model.identity() != PackedTq1Pq8Model(thq, other_pq).identity(),
                "PQ model excluded from identity");

        const auto prepared = model.prepare(query);
        {
            const std::vector<std::uint8_t> base(96, 0xE4U);
            const auto side = model.encode_side(query, base);
            const auto from_le = [&](std::size_t offset) {
                std::uint32_t bits = 0;
                for(unsigned lane = 0; lane < 4; ++lane)
                    bits |= std::uint32_t{side[offset + lane]} << (lane * 8);
                float value = 0;
                std::memcpy(&value, &bits, sizeof(value));
                return value;
            };
            const auto decoded = decode_residual(side.data(), from_le(48));
            double length = 0, projection = 0, norm_query = 0;
            for(std::size_t i = 0; i < kDimension; ++i) {
                const double x = thq[4 * i + i % 4] + decoded[i] +
                    pq[(i / 48 * 256 + side[52 + i / 48]) * 48 + i % 48];
                length += x * x;
                projection += x * query[i];
                norm_query += static_cast<double>(query[i]) * query[i];
            }
            require(std::abs(from_le(60) - std::sqrt(length)) < 1e-6, "encoded norm is not reconstruction norm");
            double actual_score = 0;
            prepared.score_batch(model.identity(),
                {reinterpret_cast<const char*>(base.data()), base.size()},
                {reinterpret_cast<const char*>(side.data()), side.size()}, &actual_score, 1, 1);
            require(std::abs(actual_score - projection / std::sqrt(length * norm_query)) < 1e-6,
                    "encoded row cosine differs from independent Walsh matrix");
            rejects([&] { (void)model.encode_side(query, {}); });
            rejects([&] { (void)model.encode_side({}, base); });
            auto nonfinite = query;
            nonfinite.front() = std::numeric_limits<float>::infinity();
            rejects([&] { (void)model.encode_side(nonfinite, base); });
        }
        constexpr std::size_t rows = 256;
        // Deliberately unaligned views also check LE decoding without float casts.
        std::string base_storage(1 + rows * 96, '\0'), side_storage(1 + rows * 64, '\0');
        std::vector<double> expected(rows), actual(rows, -999.0);
        double query_norm2 = 0.0;
        for(const auto value : query) {
            query_norm2 += static_cast<double>(value) * value;
        }
        for(std::size_t row = 0; row < rows; ++row) {
            for(std::size_t byte = 0; byte < 96; ++byte) {
                base_storage[1 + row * 96 + byte] = static_cast<char>((row * 73 + byte * 17) & 255U);
            }
            for(std::size_t byte = 0; byte < 48; ++byte) {
                side_storage[1 + row * 64 + byte] = static_cast<char>((row * 53 + byte * 29) & 255U);
            }
            const auto scale = static_cast<float>(row % 13) / 64.0F;
            put_float(side_storage, 1 + row * 64 + 48, scale);
            for(std::size_t subspace = 0; subspace < 8; ++subspace) {
                side_storage[1 + row * 64 + 52 + subspace] = static_cast<char>(
                    (row * 31 + subspace * 47) & 255U);
            }
            auto document = decode_residual(reinterpret_cast<const unsigned char*>(
                side_storage.data() + 1 + row * 64), scale);
            double dot = 0.0, norm2 = 0.0;
            for(std::size_t dimension = 0; dimension < 384; ++dimension) {
                const auto packed = static_cast<unsigned char>(
                    base_storage[1 + row * 96 + dimension / 4]);
                const auto level = (packed >> (2 * (dimension % 4))) & 3U;
                const auto subspace = dimension / 48;
                const auto code = static_cast<unsigned char>(
                    side_storage[1 + row * 64 + 52 + subspace]);
                document[dimension] += thq[dimension * 4 + level];
                document[dimension] += pq[(subspace * 256 + code) * 48 + dimension % 48];
                dot += document[dimension] * query[dimension];
                norm2 += document[dimension] * document[dimension];
            }
            const auto persisted_norm = static_cast<float>(std::sqrt(norm2));
            put_float(side_storage, 1 + row * 64 + 60, persisted_norm);
            expected[row] = dot / (persisted_norm * std::sqrt(query_norm2));
        }
        const std::string_view base(base_storage.data() + 1, rows * 96);
        const std::string_view side(side_storage.data() + 1, rows * 64);
        count_allocations = true;
        prepared.score_batch(model.identity(), base, side, actual.data(), rows, rows);
        count_allocations = false;
        require(allocations == 0, "batch scoring allocated memory");
        double maximum_error = 0.0;
        for(std::size_t row = 0; row < rows; ++row) {
            maximum_error = std::max(maximum_error, std::abs(actual[row] - expected[row]));
        }
        require(maximum_error < 2e-13, "packed score differs from decoded independent oracle");
        prepared.score_batch(model.identity(), {}, {}, nullptr, 0, 0);
        auto reject_batch = [&](const auto& identity, std::string_view bases,
                                std::string_view sides, std::size_t count, std::size_t budget) {
            std::fill(actual.begin(), actual.end(), -999.0);
            rejects([&] { prepared.score_batch(identity, bases, sides, actual.data(), count, budget); });
            require(std::all_of(actual.begin(), actual.end(), [](double value) { return value == -999.0; }),
                    "rejected batch wrote partial scores");
        };
        reject_batch(other_model.identity(), base, side, rows, rows);
        auto foreign_profile = model.identity();
        foreign_profile[0] ^= 1U;
        reject_batch(foreign_profile, base, side, rows, rows);
        reject_batch(model.identity(), base, side, rows, rows - 1);
        reject_batch(model.identity(), base.substr(1), side, rows, rows);
        reject_batch(model.identity(), base, side.substr(1), rows, rows);
        reject_batch(model.identity(), base, side, std::numeric_limits<std::size_t>::max(),
                     std::numeric_limits<std::size_t>::max());
        rejects([&] { prepared.score_batch(model.identity(), base, side, nullptr, rows, rows); });
        for(const auto invalid : {-1.0F, 0.0F, std::numeric_limits<float>::quiet_NaN(),
                                  std::numeric_limits<float>::infinity()}) {
            auto corrupt = std::string(side);
            put_float(corrupt, (rows - 1) * 64 + 60, invalid);
            reject_batch(model.identity(), base, corrupt, rows, rows);
        }
        for(const auto invalid : {-1.0F, std::numeric_limits<float>::quiet_NaN(),
                                  std::numeric_limits<float>::infinity()}) {
            auto corrupt = std::string(side);
            put_float(corrupt, (rows - 1) * 64 + 48, invalid);
            reject_batch(model.identity(), base, corrupt, rows, rows);
        }
        rejects([&] { (void)model.prepare({1.0F}); });
        rejects([&] { (void)model.prepare(std::vector<float>(384, 0.0F)); });
        for(const auto invalid : {std::numeric_limits<float>::quiet_NaN(),
                                  std::numeric_limits<float>::infinity()}) {
            auto corrupt = query;
            corrupt.back() = invalid;
            rejects([&] { (void)model.prepare(corrupt); });
            auto corrupt_thq = thq;
            corrupt_thq[0] = invalid;
            rejects([&] { (void)PackedTq1Pq8Model(corrupt_thq, pq); });
            auto corrupt_pq = pq;
            corrupt_pq.back() = invalid;
            rejects([&] { (void)PackedTq1Pq8Model(thq, corrupt_pq); });
        }
        rejects([&] { (void)PackedTq1Pq8Model({}, pq); });
        rejects([&] { (void)PackedTq1Pq8Model(thq, {}); });
        auto source = model.prepare(query);
        const auto retained = std::move(source);
        rejects([&] { source.score_batch(model.identity(), base, side, actual.data(), rows, rows); });
        retained.score_batch(model.identity(), base, side, actual.data(), rows, rows);
        auto movable_model = model;
        const auto retained_model = std::move(movable_model);
        rejects([&] { (void)movable_model.prepare(query); });
        const auto detached = PackedTq1Pq8Model(thq, pq).prepare(query);
        detached.score_batch(retained_model.identity(), base, side, actual.data(), rows, rows);
        // Exact duplicates remain equal, including across single-row batch boundaries.
        double duplicate = 0.0;
        detached.score_batch(model.identity(), base.substr(0, 96), side.substr(0, 64), &duplicate, 1, 1);
        require(duplicate == actual[0], "batch boundary changed exact tie score");
        auto extreme_side = std::string(side.substr(0, 64));
        put_float(extreme_side, 48, std::numeric_limits<float>::max());
        put_float(extreme_side, 60, std::numeric_limits<float>::denorm_min());
        const auto extreme_query = PackedTq1Pq8Model(
            std::vector<float>(384 * 4, std::numeric_limits<float>::max()),
            std::vector<float>(8 * 256 * 48, -std::numeric_limits<float>::max())
        );
        for(const auto coordinate : {std::numeric_limits<float>::max(),
                                     std::numeric_limits<float>::denorm_min()}) {
            const auto prepared_extreme = extreme_query.prepare(std::vector<float>(384, coordinate));
            prepared_extreme.score_batch(extreme_query.identity(), base.substr(0, 96),
                                         extreme_side, &duplicate, 1, 1);
            require(std::isfinite(duplicate), "finite FP32 boundary overflowed double scoring");
        }
        std::cout << "256 independent decoded scores PASS; max_error=" << maximum_error
                  << "; batch_allocations=" << allocations << '\n';
        return 0;
    } catch(const std::exception& error) {
        count_allocations = false;
        std::cerr << error.what() << '\n';
        return 1;
    }
}
