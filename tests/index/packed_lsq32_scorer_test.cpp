#include <agent_memory/index/PackedLsq32ScorerInternal.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <new>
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
    if(count_allocations) { ++allocations; }
    if(auto* pointer = std::malloc(bytes == 0 ? 1 : bytes)) { return pointer; }
    throw std::bad_alloc();
}
void* operator new[](std::size_t bytes) { return ::operator new(bytes); }
void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }

namespace {
    using agent_memory::detail::PackedLsq32Model;
    static_assert(!std::is_copy_assignable_v<PackedLsq32Model>);
    static_assert(!std::is_copy_assignable_v<agent_memory::detail::PackedLsq32Query>);
    constexpr std::size_t kDimension = 384;
    constexpr std::size_t kRows = 256;
    constexpr std::size_t kRowBytes = 132;

    void require(bool condition, const char* message) {
        if(!condition) { throw std::runtime_error(message); }
    }
    template <typename Function> void rejects(Function&& function) {
        bool rejected = false;
        try { function(); } catch(const std::invalid_argument&) { rejected = true; }
        require(rejected, "invalid argument accepted");
    }
    void put_float(std::string& bytes, std::size_t offset, float value) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, 4);
        for(unsigned lane = 0; lane < 4; ++lane) {
            bytes[offset + lane] = static_cast<char>((bits >> (lane * 8U)) & 255U);
        }
    }
    float thq_centroid(std::size_t dimension, std::size_t level) {
        return static_cast<float>(static_cast<int>(level * 5 + dimension % 17) - 7) / 256.0F;
    }
    float stage_centroid(std::size_t stage, std::size_t code, std::size_t dimension) {
        const auto index = (stage * 256 + code) * kDimension + dimension;
        return static_cast<float>(static_cast<int>(index % 71) - 35) / 16384.0F;
    }
    double compare_decoded_scores(
        const std::array<double, kRows>& actual, const std::array<double, kRows>& expected
    ) {
        double maximum_error = 0.0;
        for(std::size_t row = 0; row < kRows; ++row) {
            require(std::isfinite(actual[row]) && std::isfinite(expected[row]),
                    "non-finite independent oracle score");
            maximum_error = std::max(maximum_error, std::abs(actual[row] - expected[row]));
        }
        require(maximum_error < 2e-13, "packed score differs from independent decoded oracle");
        return maximum_error;
    }
}

int main() {
    try {
        std::string thq(384 * 4 * 4, '\0'), stages(32 * 256 * 384 * 4, '\0');
        std::vector<float> query(kDimension);
        for(std::size_t dimension = 0; dimension < kDimension; ++dimension) {
            query[dimension] = static_cast<float>((static_cast<int>(dimension % 23) - 11) * 0.0327
                + (static_cast<int>(dimension % 7) - 3) * 0.000113);
            for(std::size_t level = 0; level < 4; ++level) {
                put_float(thq, (dimension * 4 + level) * 4, thq_centroid(dimension, level));
            }
        }
        for(std::size_t stage = 0; stage < 32; ++stage) {
            for(std::size_t code = 0; code < 256; ++code) {
                for(std::size_t dimension = 0; dimension < kDimension; ++dimension) {
                    put_float(stages, ((stage * 256 + code) * kDimension + dimension) * 4,
                              stage_centroid(stage, code, dimension));
                }
            }
        }
        const PackedLsq32Model model(thq, stages);
        // Independent SHA-256(profile || THQ FP32LE || stage FP32LE) golden.
        const agent_memory::detail::PackedLsq32Identity golden_identity{
            0x78, 0xa5, 0x33, 0x98, 0x15, 0xc5, 0x2a, 0xd3,
            0x54, 0x21, 0x07, 0x70, 0x8f, 0x29, 0x89, 0x07,
            0xeb, 0xd6, 0x4a, 0xfd, 0x17, 0x70, 0xf6, 0x91,
            0x62, 0xa4, 0x36, 0x01, 0x22, 0xda, 0x5b, 0x8b
        };
        require(model.identity() == golden_identity, "profile/model identity differs from golden");
        require(model.identity() == PackedLsq32Model(thq, stages).identity(), "unstable identity");
        auto other_thq = thq;
        put_float(other_thq, 0, 0.125F);
        require(model.identity() != PackedLsq32Model(other_thq, stages).identity(),
                "THQ bytes excluded from identity");
        auto other_stages = stages;
        put_float(other_stages, stages.size() - 4, 0.125F);
        require(model.identity() != PackedLsq32Model(thq, other_stages).identity(),
                "stage bytes excluded from identity");
        const auto prepared = model.prepare(query);
        // One byte of leading padding deliberately makes norm reads unaligned.
        std::string storage(1 + kRows * kRowBytes, '\0');
        std::array<double, kRows> expected{}, actual{};
        double query_norm2 = 0.0;
        for(const auto value : query) { query_norm2 += static_cast<double>(value) * value; }
        for(std::size_t row = 0; row < kRows; ++row) {
            const auto offset = 1 + row * kRowBytes;
            for(std::size_t byte = 0; byte < 96; ++byte) {
                storage[offset + byte] = static_cast<char>((row * 73 + byte * 17) & 255U);
            }
            for(std::size_t stage = 0; stage < 32; ++stage) {
                storage[offset + 96 + stage] = static_cast<char>((row * 31 + stage * 19) & 255U);
            }
            // Independent coordinate-major reconstruction; no serving LUT code.
            double dot = 0.0, norm2 = 0.0;
            for(std::size_t dimension = 0; dimension < kDimension; ++dimension) {
                const auto packed = static_cast<unsigned char>(storage[offset + dimension / 4]);
                const auto level = (packed >> ((dimension % 4) * 2)) & 3U;
                double reconstructed = thq_centroid(dimension, level);
                for(std::size_t stage = 0; stage < 32; ++stage) {
                    const auto code = static_cast<unsigned char>(storage[offset + 96 + stage]);
                    reconstructed += stage_centroid(stage, code, dimension);
                }
                dot += reconstructed * query[dimension];
                norm2 += reconstructed * reconstructed;
            }
            const auto norm = static_cast<float>(std::sqrt(norm2));
            put_float(storage, offset + 128, norm);
            expected[row] = dot / (norm * std::sqrt(query_norm2));
        }
        const std::string_view rows(storage.data() + 1, storage.size() - 1);
        count_allocations = true;
        prepared.score_batch(model.identity(), rows, actual.data(), kRows, kRows);
        count_allocations = false;
        require(allocations == 0, "successful batch allocated memory");
        const auto maximum_error = compare_decoded_scores(actual, expected);
        for(const auto invalid : {std::numeric_limits<double>::quiet_NaN(),
                                  std::numeric_limits<double>::infinity(), actual[17] + 1e-3}) {
            auto mutant = actual;
            mutant[17] = invalid;
            bool rejected = false;
            try { (void)compare_decoded_scores(mutant, expected); }
            catch(const std::runtime_error&) { rejected = true; }
            require(rejected, "independent comparator accepted a score mutation");
        }
        prepared.score_batch(model.identity(), {}, nullptr, 0, 0);
        auto reject_batch = [&](const auto& identity, std::string_view data,
                                std::size_t count, std::size_t budget) {
            actual.fill(-999.0);
            rejects([&] { prepared.score_batch(identity, data, actual.data(), count, budget); });
            require(std::all_of(actual.begin(), actual.end(), [](double value) { return value == -999.0; }),
                    "rejected batch wrote partial results");
        };
        auto foreign_identity = model.identity();
        foreign_identity[31] ^= 1U;
        reject_batch(foreign_identity, rows, kRows, kRows);
        reject_batch(PackedLsq32Model(other_thq, stages).identity(), rows, kRows, kRows);
        reject_batch(model.identity(), rows, kRows, kRows - 1);
        reject_batch(model.identity(), rows.substr(1), kRows, kRows);
        reject_batch(model.identity(), rows, std::numeric_limits<std::size_t>::max(),
                     std::numeric_limits<std::size_t>::max());
        rejects([&] { prepared.score_batch(model.identity(), rows, nullptr, kRows, kRows); });
        for(const auto invalid : {-1.0F, 0.0F, std::numeric_limits<float>::quiet_NaN(),
                                  std::numeric_limits<float>::infinity()}) {
            auto corrupt = std::string(rows);
            put_float(corrupt, (kRows - 1) * kRowBytes + 128, invalid);
            reject_batch(model.identity(), corrupt, kRows, kRows);
        }
        rejects([&] { (void)model.prepare({1.0F}); });
        rejects([&] { (void)model.prepare(std::vector<float>(kDimension, 0.0F)); });
        rejects([&] { (void)PackedLsq32Model({}, stages); });
        rejects([&] { (void)PackedLsq32Model(thq, {}); });
        for(const auto invalid : {std::numeric_limits<float>::quiet_NaN(),
                                  std::numeric_limits<float>::infinity()}) {
            auto corrupt_query = query;
            corrupt_query.back() = invalid;
            rejects([&] { (void)model.prepare(corrupt_query); });
            auto corrupt = thq;
            put_float(corrupt, 0, invalid);
            rejects([&] { (void)PackedLsq32Model(corrupt, stages); });
            corrupt = stages;
            put_float(corrupt, corrupt.size() - 4, invalid);
            rejects([&] { (void)PackedLsq32Model(thq, corrupt); });
        }
        auto source = model.prepare(query);
        const auto retained = std::move(source);
        rejects([&] { source.score_batch(model.identity(), rows, actual.data(), kRows, kRows); });
        retained.score_batch(model.identity(), rows, actual.data(), kRows, kRows);
        auto movable_model = model;
        const auto moved_model = std::move(movable_model);
        rejects([&] { (void)movable_model.prepare(query); });
        const auto detached = PackedLsq32Model(thq, stages).prepare(query);
        detached.score_batch(moved_model.identity(), rows, actual.data(), kRows, kRows);
        double one_score = 0.0;
        detached.score_batch(model.identity(), rows.substr(0, kRowBytes), &one_score, 1, 1);
        require(one_score == actual[0], "batch boundary changed duplicate score");
        const auto swapped = std::string(rows.substr(kRowBytes, kRowBytes))
            + std::string(rows.substr(0, kRowBytes));
        std::array<double, 2> swapped_scores{};
        detached.score_batch(model.identity(), swapped, swapped_scores.data(), 2, 2);
        require(swapped_scores[0] == actual[1] && swapped_scores[1] == actual[0],
                "caller row order/attached norm was not preserved");
        auto doubled_norm = std::string(rows.substr(0, kRowBytes));
        // Read the independently generated persisted norm, not the serving decoder.
        float original_norm = 0.0F;
        std::uint32_t norm_bits = 0;
        for(unsigned lane = 0; lane < 4; ++lane) {
            norm_bits |= static_cast<std::uint32_t>(static_cast<unsigned char>(doubled_norm[128 + lane]))
                << (lane * 8U);
        }
        std::memcpy(&original_norm, &norm_bits, 4);
        put_float(doubled_norm, 128, original_norm * 2.0F);
        detached.score_batch(model.identity(), doubled_norm, &one_score, 1, 1);
        require(one_score == actual[0] / 2.0, "attached final norm was ignored or replaced");
        auto tiny_norm = std::string(rows.substr(0, kRowBytes));
        put_float(tiny_norm, 128, std::numeric_limits<float>::denorm_min());
        for(const auto coordinate : {std::numeric_limits<float>::max(),
                                     std::numeric_limits<float>::denorm_min()}) {
            const auto extreme = model.prepare(std::vector<float>(kDimension, coordinate));
            extreme.score_batch(model.identity(), tiny_norm, &one_score, 1, 1);
            require(std::isfinite(one_score), "finite FP32 boundary produced non-finite score");
        }
        std::cout << "256 independent decoded LSQ32 scores PASS; max_error=" << maximum_error
                  << "; batch_allocations=" << allocations << '\n';
        return 0;
    } catch(const std::exception& error) {
        count_allocations = false;
        std::cerr << error.what() << '\n';
        return 1;
    }
}
