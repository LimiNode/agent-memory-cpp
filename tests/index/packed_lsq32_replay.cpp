#if defined(AGENT_MEMORY_LSQ32_NATIVE_CONTROL)
// Numerical reference is the existing qualified source, not a copied formula.
#define AGENT_MEMORY_NATIVE_CODEC_REFERENCE_ONLY 1
#include "../../tools/agent-memory-bench/native-full-corpus-codec-benchmark.cpp"
#else
#include <agent_memory/index/PackedLsq32ScorerInternal.hpp>
#endif

#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
    std::string fixture_bytes(std::istream& input, std::size_t count) {
        std::string bytes(count, '\0');
        if(!input.read(bytes.data(), static_cast<std::streamsize>(count))) {
            throw std::runtime_error("truncated LSQ32 replay input");
        }
        return bytes;
    }
    template <typename Value> Value fixture_value(std::istream& input) {
        const auto bytes = fixture_bytes(input, sizeof(Value));
        Value value{};
        std::memcpy(&value, bytes.data(), sizeof(Value));
        return value;
    }
    std::vector<float> fixture_floats(std::string_view bytes) {
        std::vector<float> values(bytes.size() / sizeof(float));
        std::memcpy(values.data(), bytes.data(), bytes.size());
        return values;
    }
    double fixture_ms(std::chrono::steady_clock::time_point begin) {
        return std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - begin).count();
    }
    void fixture_emit(const char* name, const std::vector<double>& values) {
        std::cout << ",\"" << name << "\":[";
        for(std::size_t index = 0; index < values.size(); ++index) {
            std::cout << (index == 0 ? "" : ",") << values[index];
        }
        std::cout << ']';
    }
}

int main(int argc, char** argv) {
    try {
        if(argc != 3) { throw std::invalid_argument("expected replay-input.bin scores.f64le"); }
        const std::uint32_t endian = 1;
        if(*reinterpret_cast<const unsigned char*>(&endian) != 1 || sizeof(double) != 8 ||
           !std::numeric_limits<double>::is_iec559) {
            throw std::runtime_error("LSQ32 replay requires little-endian IEEE binary64");
        }
        std::ifstream input(argv[1], std::ios::binary);
        if(fixture_bytes(input, 8) != std::string("AMLSRP1\0", 8)) {
            throw std::runtime_error("invalid LSQ32 replay header");
        }
        const auto queries = fixture_value<std::uint32_t>(input);
        const auto rows = fixture_value<std::uint32_t>(input);
        if(queries != 152 || rows != 128) {
            throw std::runtime_error("expected bounded frozen 152 x 128 LSQ32 replay");
        }
        auto thq_model = fixture_bytes(input, 6144);
        auto stage_model = fixture_bytes(input, 12582912);
        const auto model_begin = std::chrono::steady_clock::now();
#if defined(AGENT_MEMORY_LSQ32_NATIVE_CONTROL)
        LsqPayload model;
        model.stages = 32;
        model.dimensions = 384;
        model.centroids = fixture_floats(thq_model);
        model.codebooks = fixture_floats(stage_model);
        model.ids.resize(rows);
        std::iota(model.ids.begin(), model.ids.end(), 0);
        model.codes.resize(rows * 32);
        model.norms.resize(rows);
        std::vector<std::uint8_t> base(rows * 96);
#else
        const agent_memory::detail::PackedLsq32Model model(std::move(thq_model), std::move(stage_model));
#endif
        const auto model_ms = fixture_ms(model_begin);
        std::vector<double> all_scores(static_cast<std::size_t>(queries) * rows);
        std::vector<double> prepare_ms, score_ms;
        for(std::size_t index = 0; index < queries; ++index) {
            const auto query = fixture_floats(fixture_bytes(input, 384 * 4));
            const auto encoded = fixture_bytes(input, rows * 132);
#if defined(AGENT_MEMORY_LSQ32_NATIVE_CONTROL)
            // Same row/model bytes; local ordinals only adapt the existing reader.
            for(std::size_t row = 0; row < rows; ++row) {
                const auto* bytes = encoded.data() + row * 132;
                std::memcpy(base.data() + row * 96, bytes, 96);
                std::memcpy(model.codes.data() + row * 32, bytes + 96, 32);
                std::memcpy(&model.norms[row], bytes + 128, 4);
            }
            const auto result = score_lsq_lut(model, base, model.ids, query.data(), false);
            std::copy(result.scores.begin(), result.scores.end(), all_scores.begin() + index * rows);
            prepare_ms.push_back(result.prepare_ms);
            score_ms.push_back(result.score_ms);
#else
            const auto prepare_begin = std::chrono::steady_clock::now();
            const auto prepared = model.prepare(query);
            prepare_ms.push_back(fixture_ms(prepare_begin));
            const auto score_begin = std::chrono::steady_clock::now();
            prepared.score_batch(model.identity(), encoded, all_scores.data() + index * rows, rows, rows);
            score_ms.push_back(fixture_ms(score_begin));
#endif
        }
        if(input.peek() != std::char_traits<char>::eof()) { throw std::runtime_error("trailing replay input"); }
        std::ofstream output(argv[2], std::ios::binary);
        if(!output.write(reinterpret_cast<const char*>(all_scores.data()),
                         static_cast<std::streamsize>(all_scores.size() * sizeof(double)))) {
            throw std::runtime_error("cannot write LSQ32 scores");
        }
        std::cout << std::setprecision(17) << "{\"queries\":" << queries
                  << ",\"rows_per_query\":" << rows << ",\"model_ms\":" << model_ms;
#if !defined(AGENT_MEMORY_LSQ32_NATIVE_CONTROL)
        std::cout << ",\"model_identity\":\"";
        for(const auto byte : model.identity()) {
            std::cout << std::hex << std::setw(2) << std::setfill('0') << static_cast<unsigned>(byte);
        }
        std::cout << std::dec << "\"";
#endif
        fixture_emit("prepare_ms", prepare_ms);
        fixture_emit("score_ms", score_ms);
        std::cout << "}\n";
        return 0;
    } catch(const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
