#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_SCREEN_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_SCREEN_HPP_INCLUDED

#include <agent_memory/index/VectorSimilarityComputer.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace screen {
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
using Id = std::uint32_t;
using Bytes = std::vector<std::uint8_t>;
using Vector = std::vector<float>;
namespace fs = std::filesystem;
constexpr std::size_t dim = 384;
constexpr std::size_t fp_bytes = dim * sizeof(float);
constexpr std::size_t i8_bytes = dim + sizeof(float);
constexpr std::size_t thq_bytes = dim / 4;
constexpr std::size_t top_k = 10;
constexpr Id invalid_id = std::numeric_limits<Id>::max();
inline void require(bool test, const char* message) {
    if (!test) throw std::runtime_error(message);
}
inline double elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::micro>(Clock::now()-start).count();
}

template<class T>
std::vector<T> load(const fs::path& path, std::size_t n) {
    require(n && n <= std::numeric_limits<std::size_t>::max()/sizeof(T) &&
            fs::is_regular_file(path) && fs::file_size(path) == n*sizeof(T), "wrong input extent");
    std::vector<T> data(n);
    std::ifstream in(path, std::ios::binary);
    require(bool(in.read(reinterpret_cast<char*>(data.data()), n*sizeof(T))), "short read");
    return data;
}

enum class Mode { Exact, Compact, Ann, Automatic };
enum class Algorithm { None, Ivf, Bank8, Ff16, Ff32 };
struct Policy {
    Mode mode;
    Algorithm algorithm;
    std::size_t exact_max, compact_max;
};

inline Mode resolve(Policy p, std::optional<std::size_t> eligible,
                    bool compact_current, bool ann_current) {
    if (p.mode == Mode::Exact) return Mode::Exact;
    ann_current = ann_current && p.algorithm != Algorithm::None;
    if (p.mode == Mode::Compact || p.mode == Mode::Ann) {
        require(p.mode == Mode::Compact ? compact_current : ann_current, "unavailable requested input");
        return p.mode;
    }
    require(p.mode == Mode::Automatic && eligible && p.exact_max <= p.compact_max,
            "unknown eligible count or invalid policy");
    if (*eligible <= p.exact_max) return Mode::Exact;
    if (*eligible <= p.compact_max && compact_current) return Mode::Compact;
    if (*eligible > p.compact_max && ann_current) return Mode::Ann;
    // Do not silently schedule an unbounded scan or build a missing index.
    throw std::runtime_error("auto strategy unavailable");
}

struct Hit {
    double score;
    Id id;
    bool operator<(const Hit& other) const {
        return score != other.score ? score > other.score : id < other.id;
    }
};

class Best {
public:
    explicit Best(std::size_t size) : m_limit(size) {
        require(size > 0, "empty top-k");
        m_hits.reserve(size);
    }
    void reset() { m_hits.clear(); }
    void offer(double score, Id id) {
        require(std::isfinite(score), "nonfinite score");
        Hit hit{score, id};
        if (m_hits.size() < m_limit) {
            m_hits.push_back(hit);
        } else {
            if (!(hit < m_hits.front())) return;
            std::pop_heap(m_hits.begin(), m_hits.end());
            m_hits.back() = hit;
        }
        std::push_heap(m_hits.begin(), m_hits.end());
    }
    const std::vector<Hit>& finish() {
        std::sort_heap(m_hits.begin(), m_hits.end());
        return m_hits;
    }
private:
    std::size_t m_limit;
    std::vector<Hit> m_hits;
};

float score_i8(const std::int8_t* v, float inverse_length, const float* query, bool scalar);
void interleave(std::uint8_t*, std::size_t count);
float fine_max(const std::uint8_t*, const Vector&, std::size_t, bool reference);

struct Stream {
    std::vector<Id> offsets, ids;
    Vector means, bank;
    std::vector<Id> bank_starts, fine_starts;
    std::vector<std::int8_t> coarse;
    Vector scales;
    Bytes fine;
    std::size_t count() const { return offsets.empty() ? 0 : offsets.size()-1; }
    std::size_t extent(Id i) const { return offsets[i+1]-offsets[i]; }
    void read(const Json&, std::size_t n, bool is_ivf, bool need_bank, bool need_ff);
    Json storage() const;
};

struct Work {
    std::size_t coarse = 0, fine = 0, model_bytes = 0;
    std::size_t probes = 0, entries = 0, collisions = 0;
    double coarse_us = 0, refine_us = 0, merge_us = 0;
};

struct Router {
    Stream ivf;
    std::array<Stream, 3> heads;
    std::array<std::vector<Hit>, 3> orders;
    std::vector<Id> seen, selected;
    std::vector<float> scores;
    agent_memory::VectorSimilarityComputer dot;
    std::function<float(Id)> representative;
    std::function<float(const Id*,std::size_t,const Vector&)> representative_group;
    std::size_t population = 0;
    bool ordered_refine = false;
    void read(const Json&, std::size_t n, bool need_ivf, bool need_bank, bool need_ff);
    Work route(const Vector&, Algorithm, std::size_t depth, std::size_t cap, bool reference);
    // Reuse the same stream priority and unique-posting cap after a joint
    // refinement pass over all three already-selected coarse prefixes.
    void merge_ranked(Algorithm, std::size_t cap, bool reference, Work&);
    void rank_seed(const Vector&, Algorithm, std::size_t depth, bool reference,
                   const Stream&, std::vector<Hit>&, Work&);
};

} // namespace screen
#endif
