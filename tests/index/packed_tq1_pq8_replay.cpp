#include <agent_memory/index/PackedTq1Pq8ScorerInternal.hpp>

#include <chrono>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
    template <typename Value>
    Value take(std::istream& stream) {
        Value value{};
        if(!stream.read(reinterpret_cast<char*>(&value), sizeof(value))) {
            throw std::runtime_error("truncated replay input");
        }
        return value;
    }

    std::string take_bytes(std::istream& stream, std::size_t count) {
        std::string bytes(count, '\0');
        if(!stream.read(bytes.data(), static_cast<std::streamsize>(count))) {
            throw std::runtime_error("truncated replay bytes");
        }
        return bytes;
    }

    std::vector<float> take_floats(std::istream& stream, std::size_t count) {
        const auto bytes = take_bytes(stream, count * sizeof(float));
        std::vector<float> values(count);
        std::memcpy(values.data(), bytes.data(), bytes.size());
        return values;
    }

    double milliseconds(std::chrono::steady_clock::time_point begin) {
        return std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - begin).count();
    }

    void emit(const char* name, const std::vector<double>& values) {
        std::cout << ",\"" << name << "\":[";
        for(std::size_t index = 0; index < values.size(); ++index) {
            std::cout << (index == 0 ? "" : ",") << values[index];
        }
        std::cout << ']';
    }
}

int main(int argc, char** argv) {
    try {
        if(argc != 3) {
            throw std::invalid_argument("expected replay-input.bin scores.f64le");
        }
        const std::uint32_t endian = 1;
        if(*reinterpret_cast<const unsigned char*>(&endian) != 1 || sizeof(double) != 8 ||
           !std::numeric_limits<double>::is_iec559) {
            throw std::runtime_error("replay tool requires little-endian IEEE binary64");
        }
        std::ifstream input(argv[1], std::ios::binary);
        if(take_bytes(input, 8) != std::string("AMTQRP1\0", 8)) {
            throw std::runtime_error("invalid replay header");
        }
        const auto queries = take<std::uint32_t>(input);
        const auto rows = take<std::uint32_t>(input);
        if(queries == 0 || queries > 152 || rows != 128) {
            throw std::runtime_error("replay exceeds the historical candidate-local gate");
        }
        auto thq = take_floats(input, 384 * 4);
        auto pq = take_floats(input, 8 * 256 * 48);
        const auto begin = std::chrono::steady_clock::now();
        const agent_memory::detail::PackedTq1Pq8Model model(std::move(thq), std::move(pq));
        const auto model_ms = milliseconds(begin);
        std::vector<double> all_scores(static_cast<std::size_t>(queries) * rows);
        std::vector<double> prepare_ms, score_ms;
        for(std::size_t index = 0; index < queries; ++index) {
            const auto query = take_floats(input, 384);
            const auto base = take_bytes(input, rows * 96);
            const auto side = take_bytes(input, rows * 64);
            const auto prepare_begin = std::chrono::steady_clock::now();
            const auto prepared = model.prepare(query);
            prepare_ms.push_back(milliseconds(prepare_begin));
            const auto score_begin = std::chrono::steady_clock::now();
            prepared.score_batch(model.identity(), base, side,
                                 all_scores.data() + index * rows, rows, rows);
            score_ms.push_back(milliseconds(score_begin));
        }
        if(input.peek() != std::char_traits<char>::eof()) {
            throw std::runtime_error("trailing replay input");
        }
        std::ofstream output(argv[2], std::ios::binary);
        if(!output.write(reinterpret_cast<const char*>(all_scores.data()),
                         static_cast<std::streamsize>(all_scores.size() * sizeof(double)))) {
            throw std::runtime_error("cannot write replay scores");
        }
        std::cout << std::setprecision(17) << "{\"queries\":" << queries
                  << ",\"rows_per_query\":" << rows << ",\"model_ms\":" << model_ms
                  << ",\"model_identity\":\"";
        for(const auto byte : model.identity()) {
            std::cout << std::hex << std::setw(2) << std::setfill('0') << static_cast<unsigned>(byte);
        }
        std::cout << std::dec << "\"";
        emit("prepare_ms", prepare_ms);
        emit("score_ms", score_ms);
        std::cout << "}\n";
        return 0;
    } catch(const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
