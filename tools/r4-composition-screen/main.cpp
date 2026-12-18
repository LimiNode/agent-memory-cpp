// Private live-query screen. No Product transport, authority or storage claim.
#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/index/SharedInt8ScoringInternal.hpp>
#include <agent_memory/index/PackedLsq32ScorerInternal.hpp>
#include <agent_memory/index/PackedTq1Pq8ScorerInternal.hpp>
#include <agent_memory/index/Thq4IntervalAdcInternal.hpp>
#include "../agent-memory-bench/Rslm1Transform.hpp"
#include "../agent-memory-bench/Tq1Transform.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numeric>
#include <optional>
#include <string_view>
#include <stdexcept>
#include <string>
#include <vector>
#include <unordered_set>

namespace screen {
using namespace agent_memory::detail;
using agent_memory::ByteView;
using Id = std::uint32_t;
using Vec = std::vector<float>;
using Bytes = std::vector<std::uint8_t>;
using Ids = std::vector<Id>;
using Path = std::filesystem::path;
using Clock = std::chrono::steady_clock;
constexpr std::size_t dim = 384;
constexpr std::size_t limit = 1024;
constexpr std::size_t target = 512;
constexpr std::size_t visit_limit = 4096;

double us(Clock::time_point start) {
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count();
}

void check(bool valid, const char* text) {
    if(!valid) throw std::runtime_error(text);
}

template<class T>
std::vector<T> load(const Path& path, std::size_t n) {
    check(n <= (std::size_t{1} << 27) / sizeof(T), "oversize file");
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if(!in || in.tellg() != static_cast<std::streamoff>(n*sizeof(T)))
        throw std::runtime_error("unexpected extent: " + path.string());
    std::vector<T> result(n);
    in.seekg(0);
    check(static_cast<bool>(in.read(reinterpret_cast<char*>(result.data()), n*sizeof(T))), "short read");
    return result;
}

template<class T>
T number(const std::uint8_t* src) {
    T value;
    std::memcpy(&value, src, sizeof(T));
    return value;
}

template<class T>
std::string bytes(const std::vector<T>& data) {
    return {reinterpret_cast<const char*>(data.data()), data.size()*sizeof(T)};
}

Vec vector_at(const Vec& vectors, Id i) {
    const auto p = vectors.data() + dim*i;
    return {p, p + dim};
}

double dot(const float* a, const float* b, std::size_t width = dim) {
    double sum = 0;
    for(std::size_t j = 0; j < width; ++j) sum += static_cast<double>(a[j])*b[j];
    return sum;
}

struct Hit {
    double score;
    Id id;
};
using Hits = std::vector<Hit>;
bool better(const Hit& a, const Hit& b) {
    return a.score != b.score ? a.score > b.score : a.id < b.id;
}

void keep(Hits& hits, std::size_t k) {
    const auto wanted = std::min(hits.size(), k);
    std::partial_sort(hits.begin(), hits.begin()+wanted, hits.end(), better);
    hits.resize(wanted);
}

struct Cell {
    Id mean;
    Id raw;
    Ids members;
};

using Stream = std::vector<Cell>;
using Topology = std::vector<Stream>;

struct Inputs {
    Id n, q;
    Vec docs, queries;
    std::vector<Ids> hidden;
    Topology ff, sign, ivf, surrogate;
    Id means = 0;

    Inputs(const Path& input, const Path& layers, const Path& route, const std::string& name) {
        std::ifstream in(route);
        auto next = [&](Id cap) {
            Id x = 0;
            check((in >> x) && x <= cap, "invalid routing input");
            return x;
        };
        n = next(10000);
        q = next(1500);
        check(n >= target && q, "empty input");
        docs = load<float>(input / (name + "-document.f32"), n*dim);
        queries = load<float>(input / (name + "-query.f32"), q*dim);
        hidden.resize(q);
        for(auto& skip : hidden) {
            skip.resize(next(n));
            for(auto& i : skip) i = next(n-1);
            check(std::is_sorted(skip.begin(), skip.end()) &&
                  std::adjacent_find(skip.begin(), skip.end()) == skip.end(), "duplicate suppression");
        }
        auto read = [&](std::size_t seeds, bool original) {
            Topology routes(seeds);
            for(auto& stream : routes) {
                std::vector<bool> used(n);
                stream.resize(next(256));
                Id previous = 0;
                for(auto& cell : stream) {
                    cell.raw = next(65535);
                    check(&cell == &stream.front() || cell.raw > previous, "unsorted address");
                    previous = cell.raw;
                    cell.mean = static_cast<Id>(docs.size()/dim);
                    docs.resize(docs.size()+dim);
                    if(original) {
                        ++means;
                    } else {
                        for(std::size_t j = 0; j < dim; ++j) {
                            auto& x = docs[cell.mean*dim + j];
                            check((in >> x) && std::isfinite(x), "bad centroid");
                        }
                    }
                    const auto size = next(n);
                    check(size > 0, "empty cell");
                    for(Id j = 0; j < size; ++j) {
                        auto id = next(n-1);
                        check(!used[id], "duplicate posting");
                        used[id] = true;
                        cell.members.push_back(id);
                    }
                }
                check(std::find(used.begin(), used.end(), false) == used.end(), "incomplete partition");
            }
            return routes;
        };
        ff = read(3, true);
        const auto values = load<float>(layers / "means", means*dim);
        std::copy(values.begin(), values.end(), docs.begin()+n*dim);
        ivf = read(1, false);
        surrogate = read(3, false);
        sign = read(3, false);
        in >> std::ws;
        check(in.eof(), "trailing routing data");
        for(const auto* values_ptr : {&docs, &queries}) {
            for(float x : *values_ptr) check(std::isfinite(x), "nonfinite source");
        }
    }
};

struct Additive {
    std::string name;
    Id splits, stages;
    Vec books;
    Bytes rows;
    Additive(const Path& root, const Path& layer, std::string kind, Id groups, Id depth, Id n)
        : name(std::move(kind)), splits(groups), stages(depth),
          books(load<float>(root / name, stages*256*dim)),
          rows(load<std::uint8_t>(layer / name, n*(splits*stages+4))) {}

    std::vector<double> prepare(const Vec& query) const {
        const auto width = dim/splits;
        std::vector<double> lut(splits*stages*256);
        for(std::size_t i = 0; i < lut.size(); ++i)
            lut[i] = dot(books.data()+i*width, query.data()+width*(i/(stages*256)), width);
        return lut;
    }
};

enum class Kind { Fp32, Int8, Thq, Tq1, TqPq, Lsq, Lsq48, Plsq4, Plsq6, Rslm, RslmCos,
                  Shared, Historical, Int8Cos, TqCos, PqCos, LsqCos, Int4, Int5, Int6, Power, MuLaw };

struct Layers {
    const Inputs& input;
    Vec centroids;
    Thq4IntervalAdc thq;
    Thq4IntervalAdc::Digest transform{};
    Thq4IntervalAdc::Digest profile;
    PackedTq1Pq8Model tq;
    PackedLsq32Model lsq;
    Bytes base, sides, lsq_sides, rslm;
    std::array<Additive, 3> other;
    Vec scales, norms, inverse;
    std::vector<double> tq_norm;
    std::vector<std::int8_t> codes;


    Layers(const Inputs& data, const Path& layer, const Path& thresholds, const Path& base_table)
        : input(data), centroids(load<float>(base_table, dim*4)),
          thq(load<Thq4IntervalAdc::Thresholds>(thresholds, dim)),
          transform(agent_memory::sha256("intfloat/multilingual-e5-small:614241f622f53c4eeff9890bdc4f31cfecc418b3:passage:mean:l2:screen-v1")),
          profile(thq.profile_id(transform)),
          tq(centroids, load<float>(layer.parent_path() / "pq", 8*256*48)),
          lsq(bytes(centroids), bytes(load<float>(layer.parent_path() / "lsq32", 32*256*dim))),
          base(load<std::uint8_t>(layer / "thq", 96*(input.n+input.means))),
          lsq_sides(load<std::uint8_t>(layer / "lsq32", 36*(input.n+input.means))),
          rslm(load<std::uint8_t>(layer / "rslm1", 52*(input.n+input.means))),
          other{{{layer.parent_path(), layer, "lsq48", 1, 48, data.n+data.means},
                 {layer.parent_path(), layer, "plsq4", 8, 4, data.n+data.means},
                 {layer.parent_path(), layer, "plsq6", 8, 6, data.n+data.means}}} {}

    void encode() {
        const auto n = input.n+input.means;
        sides.reserve(n*64);
        codes.reserve(n*dim);
        for(Id i = 0; i < n; ++i) {
            const auto v = vector_at(input.docs, i);
            const auto code = thq.encode(v);
            check(code.size() == 96 && std::equal(code.begin(), code.end(), base.data()+i*96),
                  "THQ producer mismatch");
            const auto side = tq.encode_side(v, code);
            sides.insert(sides.end(), side.begin(), side.end());
            std::array<double, dim> signs{};
            for(std::size_t j = 0; j < dim; ++j)
                signs[j] = (side[j/8] >> (j%8)) & 1U ? 0.7978846 : -0.7978846;
            const auto residual = screen_tq::inverse_rotate(signs);
            double norm = 0;
            float peak = 0;
            for(std::size_t j = 0; j < dim; ++j) {
                const auto x = centroids[j*4+thq4_packed_level(code.data(), j)] +
                    residual[j]*number<float>(side.data()+48);
                norm += x*x;
                peak = std::max(peak, std::abs(v[j]));
            }
            check(peak > 0 && norm > 0, "zero source or reconstruction");
            tq_norm.push_back(std::sqrt(norm));
            const float scale = peak/127;
            scales.push_back(scale);
            double n2 = 0;
            for(auto x : v) {
                const int q = static_cast<int>(std::nearbyint(x/scale));
                check(q >= -127 && q <= 127, "int8 range");
                n2 += q*q;
                codes.push_back(static_cast<std::int8_t>(q));
            }
            norms.push_back(static_cast<float>(std::sqrt(n2)));
            inverse.push_back(static_cast<float>(1.0/std::sqrt(n2)));
        }
    }
};

struct Prepared {
    const Layers& data;
    Vec q;
    double norm;
    float inverse_query = 0;
    std::array<float, dim> rslm_q{};
    std::vector<double> base_lut, sign_lut;
    std::array<std::vector<double>, 3> other_lut;
    std::optional<Thq4IntervalAdc::RoutedPrepared> thq;
    std::optional<PackedTq1Pq8Query> tq;
    std::optional<PackedLsq32Query> lsq;
    std::array<double, 9> timings{};

    Prepared(const Layers& layers, Id i) : data(layers), q(vector_at(layers.input.queries, i)),
        norm(std::sqrt(dot(q.data(), q.data()))) {
        check(norm > 0, "zero query");
        float squared = 0;
        for(float x : q) squared += x*x;
        inverse_query = 1.0F/std::sqrt(squared);
        auto t = Clock::now();
        thq.emplace(data.thq.prepare_routed_byte_lut(q, data.transform, Thq4IntervalAdc::routed_lut_bytes).value());
        check(thq.has_value(), "THQ prepare");
        timings[0] = us(t);
        t = Clock::now();
        tq.emplace(data.tq.prepare(q));
        timings[1] = us(t);
        t = Clock::now();
        lsq.emplace(data.lsq.prepare(q));
        timings[2] = us(t);
        t = Clock::now();
        base_lut.resize(96*256);
        for(std::size_t b = 0; b < 96; ++b) for(unsigned v = 0; v < 256; ++v) {
            for(unsigned lane = 0; lane < 4; ++lane) {
                const auto j = b*4+lane;
                base_lut[b*256+v] += static_cast<double>(q[j])*data.centroids[j*4+((v>>(2*lane))&3U)];
            }
        }
        timings[3] = us(t);
        t = Clock::now();
        const auto rotated = screen_tq::rotate(q.data());
        sign_lut.resize(48*256);
        for(std::size_t b = 0; b < 48; ++b) for(unsigned v = 0; v < 256; ++v)
            for(unsigned bit = 0; bit < 8; ++bit)
                sign_lut[b*256+v] += ((v >> bit) & 1 ? 0.7978846 : -0.7978846)*rotated[b*8+bit];
        timings[4] = us(t);
        t = Clock::now();
        std::copy(q.begin(), q.end(), rslm_q.begin());
        rslm_q = screen_rslm::rotate_forward(rslm_q);
        timings[5] = us(t);
        for(std::size_t k = 0; k < other_lut.size(); ++k) {
            t = Clock::now();
            other_lut[k] = data.other[k].prepare(q);
            timings[k+6] = us(t);
        }
    }

    static double lookup(const std::vector<double>& lut, const std::uint8_t* row, std::size_t n) {
        double sum = 0;
        for(std::size_t i = 0; i < n; ++i) sum += lut[256*i + row[i]];
        return sum;
    }

    double scalar(Kind kind, Id id) const {
        if(kind == Kind::Fp32) return dot(q.data(), data.input.docs.data()+dim*id);
        const auto* base = data.base.data()+96*id;
        // Scalar policy of native-full-corpus-codec-benchmark.cpp:
        // code, float scale (cancels), float inverse norm; FP32 order.
        if(kind == Kind::Historical) {
            float sum = 0;
            const auto* row = data.codes.data()+dim*id;
            for(std::size_t j = 0; j < dim; ++j) sum += static_cast<float>(row[j])*q[j];
            return sum*data.inverse[id]*inverse_query;
        }
        if(kind == Kind::Int8 || kind == Kind::Int8Cos) {
            double sum = 0;
            const auto* row = data.codes.data()+dim*id;
            for(std::size_t j = 0; j < dim; ++j) sum += static_cast<double>(row[j])*q[j];
            return kind == Kind::Int8 ? sum*data.scales[id] : sum/(norm*data.norms[id]);
        }
        if(kind == Kind::Tq1 || kind == Kind::TqCos) {
            const auto* side = data.sides.data()+64*id;
            const auto value = lookup(base_lut, base, 96) + lookup(sign_lut, side, 48)*number<float>(side+48);
            return kind == Kind::Tq1 ? value : value/(norm*data.tq_norm[id]);
        }
        if(kind == Kind::Rslm || kind == Kind::RslmCos) {
            const auto* side = data.rslm.data()+52*id;
            const auto inner = number<std::uint16_t>(side+48);
            const auto outer = screen_rslm::ue7m9(number<std::uint16_t>(side+50));
            check(outer > 0, "RSLM1 outer scale");
            if(kind == Kind::RslmCos)
                return screen_rslm::direct_score(side, inner, base, data.centroids.data(), q.data(), rslm_q, norm);
            double sum = lookup(base_lut, base, 96);
            const auto scale = screen_rslm::ue7m9(inner);
            for(unsigned i = 0; i < 96; ++i) {
                unsigned v = (side[i/2] >> ((i % 2) ? 0 : 4)) & 15;
                for(unsigned j = 0; j < 4; ++j)
                    sum += static_cast<double>(screen_rslm::C4[v*4+j]*scale)*rslm_q[i*4+j];
            }
            return sum*outer;
        }
        const auto i = static_cast<std::size_t>(kind)-static_cast<std::size_t>(Kind::Lsq48);
        const auto& model = data.other.at(i);
        const auto depth = model.splits*model.stages;
        const auto* side = model.rows.data()+id*(depth+4);
        const auto denom = number<float>(side+depth);
        check(denom > 0 && std::isfinite(denom), "invalid split norm");
        return (lookup(base_lut, base, 96) + lookup(other_lut[i], side, depth))/(norm*denom);
    }

    std::vector<double> score(Kind kind, const Ids& ids) const {
        std::vector<double> out(ids.size());
        if(ids.empty()) return out;
        if(kind == Kind::Thq) {
            std::vector<ByteView> refs;
            refs.reserve(ids.size());
            for(auto i : ids) refs.push_back({data.base.data()+96*i, 96});
            const auto result = Thq4IntervalAdc::score_routed_byte_lut(*thq, data.profile, refs, ids.size()*96);
            check(result && result->size() == ids.size(), "THQ batch");
            for(std::size_t j = 0; j < ids.size(); ++j) out[j] = -(*result)[j];
        } else if(kind == Kind::TqPq || kind == Kind::PqCos || kind == Kind::Lsq || kind == Kind::LsqCos) {
            // The benchmark explicitly charges gathering. LSQ32 expects a
            // combined row but no second persistent THQ copy is created.
            const bool pq = kind == Kind::TqPq || kind == Kind::PqCos;
            const auto& sides = pq ? data.sides : data.lsq_sides;
            const auto width = pq ? 64 : 36;
            std::string packed, separate;
            packed.reserve(ids.size()*(pq ? 96 : 132));
            if(pq) separate.reserve(ids.size()*64);
            for(auto i : ids) {
                packed.append(reinterpret_cast<const char*>(data.base.data()+i*96), 96);
                (pq ? separate : packed).append(reinterpret_cast<const char*>(sides.data()+i*width), width);
            }
            if(pq) tq->score_batch(data.tq.identity(), packed, separate, out.data(), ids.size(), ids.size());
            else lsq->score_batch(data.lsq.identity(), packed, out.data(), ids.size(), ids.size());
            if(kind == Kind::TqPq || kind == Kind::Lsq)
                for(std::size_t j = 0; j < ids.size(); ++j)
                    out[j] *= norm*number<float>(sides.data()+ids[j]*width+width-4);
        } else {
            for(std::size_t j = 0; j < ids.size(); ++j) out[j] = scalar(kind, ids[j]);
        }
        check(std::all_of(out.begin(), out.end(), [](double x) {return std::isfinite(x);}), "nonfinite scores");
        return out;
    }
};

// Bit-packed, row-major control, independent of lane blocking.
struct ScalarRows {
    unsigned bits, top, stride;
    Vec peaks;
    std::array<float, 256> table{};
    Bytes payload;

    ScalarRows(const Inputs& data, unsigned depth, double power = 1, double mu = 0)
        : bits(depth), top((1U << (bits-1))-1), stride(dim*bits/8) {
        for(unsigned j = 0; j <= 2*top; ++j) {
            double v = (static_cast<double>(j)-top)/top;
            table[j] = static_cast<float>(std::copysign(mu ? std::expm1(std::abs(v)*std::log1p(mu))/mu :
                                                       std::pow(std::abs(v), 1.0/power), v));
        }
        for(Id i = 0; i < data.n+data.means; ++i) {
            auto values = vector_at(data.docs, i);
            float peak = 0;
            for(float x : values) peak = std::max(peak, std::abs(x));
            check(peak > 0, "zero scalar row");
            peaks.push_back(peak);
            unsigned block = 0, shift = 0;
            for(float x : values) {
                double v = std::abs(x/peak);
                v = mu ? std::log1p(mu*v)/std::log1p(mu) : std::pow(v, power);
                const int code = static_cast<int>(std::nearbyint(std::copysign(v, x)*top)) + static_cast<int>(top);
                block |= static_cast<unsigned>(code) << shift;
                shift += bits;
                if(shift >= 8) {
                    payload.push_back(static_cast<std::uint8_t>(block));
                    shift -= 8;
                    block >>= 8;
                }
            }
            check(!shift, "row padding");
        }
    }

    std::vector<double> score(const Vec& query, const Ids& ids) const {
        std::vector<double> scores;
        scores.reserve(ids.size());
        for(auto id : ids) {
            const auto* src = payload.data()+stride*id;
            unsigned block = 0, left = 0;
            double sum = 0;
            for(auto x : query) {
                if(left < bits) {
                    block |= static_cast<unsigned>(*src++) << left;
                    left += 8;
                }
                const auto code = block & ((1U << bits)-1);
                sum += static_cast<double>(x)*table[code];
                block >>= bits;
                left -= bits;
            }
            scores.push_back(sum*peaks[id]);
        }
        return scores;
    }
};

struct Access {
    // Measured alternatives, not additional production copies. Prefix copies
    // are indexed by stream and occupied-cell rank, never by a text ID.
    Bytes packed;
    std::vector<std::vector<std::size_t>> offsets;

    Access(const Topology& routes, const Bytes& base, std::size_t prefix) {
        for(const auto& stream : routes) {
            offsets.emplace_back();
            for(const auto& cell : stream) {
                offsets.back().push_back(packed.size());
                for(std::size_t j = 0; j < std::min(prefix, cell.members.size()); ++j) {
                    const auto* row = base.data()+96*cell.members[j];
                    packed.insert(packed.end(), row, row+96);
                }
            }
        }
    }
};

struct Config {
    const char* name;
    Kind coarse, fine;
    const Topology& routes;
    Id prefix = 32;
    const ScalarRows* scalar = nullptr;
    const Access* cache = nullptr;
    Id cached = 0;
    bool all = false;
};

struct Route {
    std::vector<Hits> streams;
    std::size_t fine_rows = 0;
    std::size_t memo_dots = 0;
    double coarse_us = 0;
    double fine_us = 0;
};

Route rank(const Prepared& query, const Config& cfg, Hits* paid = nullptr, bool memo = false) {
    Route result;
    std::vector<double> reused;
    if(memo) {
        check(cfg.fine == Kind::Fp32 && !cfg.scalar, "memo requires FP32 prefixes");
        reused.assign(query.data.input.n, std::numeric_limits<double>::quiet_NaN());
    }
    for(std::size_t s = 0; s < cfg.routes.size(); ++s) {
        auto start = Clock::now();
        const auto& stream = cfg.routes[s];
        auto& heads = result.streams.emplace_back();
        Ids rows;
        for(const auto& cell : stream) rows.push_back(cell.mean);
        if(!cfg.all) {
            const auto scores = cfg.scalar ? cfg.scalar->score(query.q, rows) : query.score(cfg.coarse, rows);
            for(Id i = 0; i < stream.size(); ++i) heads.push_back({scores[i], i});
            keep(heads, cfg.prefix == 0 ? 32 : 64);
        } else {
            for(Id i = 0; i < stream.size(); ++i) heads.push_back({0., i});
        }
        result.coarse_us += us(start);
        if(cfg.prefix == 0) continue;
        start = Clock::now();
        rows.clear();
        std::vector<ByteView> refs;
        for(auto head : heads) {
            const auto& list = stream[head.id].members;
            for(Id j = 0; j < std::min<std::size_t>(list.size(), cfg.prefix); ++j) {
                rows.push_back(list[j]);
                if(cfg.fine == Kind::Thq) {
                    const auto* row = j < cfg.cached
                        ? cfg.cache->packed.data()+cfg.cache->offsets[s][head.id]+96*j
                        : query.data.base.data()+96*list[j];
                    refs.push_back({row, 96});
                }
            }
        }
        std::vector<double> scores;
        if(memo) {
            scores.reserve(rows.size());
            for(Id id : rows) {
                auto& value = reused[id];
                if(std::isnan(value)) {
                    value = query.scalar(Kind::Fp32, id);
                    check(std::isfinite(value), "invalid representative");
                    ++result.memo_dots;
                    if(paid) paid->push_back({value, id});
                }
                scores.push_back(value);
            }
        } else if(!refs.empty()) {
            auto batch = Thq4IntervalAdc::score_routed_byte_lut(
                *query.thq, query.data.profile, refs, refs.size()*96);
            check(batch && batch->size() == rows.size(), "THQ representative scoring");
            scores.reserve(rows.size());
            for(float x : *batch) scores.push_back(-x);
        } else {
            scores = cfg.scalar ? cfg.scalar->score(query.q, rows) : query.score(cfg.fine, rows);
        }
        if(paid && !memo) {
            for(std::size_t j = 0; j < rows.size(); ++j) paid->push_back({scores[j], rows[j]});
        }
        result.fine_rows += rows.size();
        std::size_t offset = 0;
        for(auto& head : heads) {
            const auto used = std::min<std::size_t>(stream[head.id].members.size(), cfg.prefix);
            head.score = *std::max_element(scores.begin()+offset, scores.begin()+offset+used);
            offset += used;
        }
        std::sort(heads.begin(), heads.end(), better);
        result.fine_us += us(start);
    }
    return result;
}

struct Selection {
    Ids docs;
    Id visited = 0, postings = 0;
    bool refused = false;
    double elapsed = 0;
};

Selection gather(const Config& cfg, const Route& route, Id n, const Ids& skip,
                 std::size_t seeds = 3, bool ascending = false, bool round_robin = false) {
    auto t = Clock::now();
    Selection selection;
    std::array<std::size_t, 3> cursor{};
    std::unordered_set<Id> seen(skip.begin(), skip.end());
    seen.reserve(std::min<std::size_t>(n, limit+skip.size()));
    const auto streams = std::min(seeds, route.streams.size());
    while(selection.docs.size() < target) {
        auto winner = streams;
        for(std::size_t s = 0; s < streams; ++s) {
            if(cursor[s] == route.streams[s].size()) continue;
            if(winner == streams || (round_robin ? cursor[s] < cursor[winner] :
                route.streams[s][cursor[s]].score > route.streams[winner][cursor[winner]].score))
                winner = s;
        }
        if(winner == streams) break;
        const auto row = route.streams[winner][cursor[winner]++].id;
        const auto& cell = cfg.routes[winner][row];
        if(cell.members.size() > visit_limit-selection.visited) {
            selection.refused = true;
            break;
        }
        Ids sorted;
        if(ascending) {
            sorted = cell.members;
            std::sort(sorted.begin(), sorted.end());
        }
        ++selection.postings;
        for(Id id : ascending ? sorted : cell.members) {
            ++selection.visited;
            if(seen.count(id)) continue;
            if(selection.docs.size() == limit) {
                selection.refused = true;
                break;
            }
            seen.insert(id);
            selection.docs.push_back(id);
        }
        if(selection.refused) break;
    }
    if(selection.refused) selection.docs.clear();
    selection.elapsed = us(t);
    return selection;
}

// The existing private ranker accepts at most 8192 rows. Inputs have
// already been deduplicated and partitioned. A global winner must be a
// local winner under the same total order in its own shard.
Hits shared_int8(const Prepared& query, const Ids& ids, std::size_t k) {
    using namespace agent_memory;
    Hits hits;
    const Embedding embedding{query.q};
    for(std::size_t start = 0; start < ids.size(); start += 8192) {
        const auto stop = std::min(start+8192, ids.size());
        std::vector<index_detail::SharedInt8Row> rows;
        rows.reserve(stop-start);
        for(std::size_t j = start; j < stop; ++j) {
            const auto* code = query.data.codes.data()+ids[j]*dim;
            rows.push_back({KnowledgeUnitId{ids[j]+1}, {reinterpret_cast<const std::uint8_t*>(code), dim}});
        }
        const auto best = index_detail::rank_shared_int8(embedding, rows, k, rows.size()*dim);
        check(best && best->size() == std::min(k, rows.size()), "shared INT8 refusal");
        for(auto hit : *best) hits.push_back({hit.score, static_cast<Id>(hit.unit.value()-1)});
    }
    keep(hits, k);
    return hits;
}

Hits ranked(const Prepared& query, Kind method, const Ids& ids, std::size_t k) {
    if(method == Kind::Shared) return shared_int8(query, ids, k);
    const auto scores = query.score(method, ids);
    Hits hits;
    hits.reserve(scores.size());
    for(std::size_t j = 0; j < scores.size(); ++j) hits.push_back({scores[j], ids[j]});
    keep(hits, k);
    return hits;
}

struct Method {
    const char* name;
    Kind kind;
};

constexpr Method finals[] = {
    {"fp", Kind::Fp32}, {"pq", Kind::PqCos}, {"tq", Kind::TqCos},
    {"lsq32", Kind::LsqCos}, {"lsq48", Kind::Lsq48},
    {"plsq4", Kind::Plsq4}, {"plsq6", Kind::Plsq6},
    {"direct384", Kind::Shared}, {"historical392", Kind::Historical},
    {"int8", Kind::Int8Cos}, {"ip8", Kind::Int8}, {"rslm1", Kind::Rslm},
    {"rslm1cos", Kind::RslmCos}, {"thq", Kind::Thq}
};

struct Reporter {
    std::ostream& out;
    Id q;
    const Prepared& prepared;

    void run(const std::string& tag, const Ids& docs, bool full) const {
        for(auto cutoff : {0U, 64U, 128U, 256U}) {
            if(cutoff && !full) continue;
            const auto t = Clock::now();
            Ids selected;
            if(cutoff) {
                for(const auto& hit : ranked(prepared, Kind::Thq, docs, cutoff))
                    selected.push_back(hit.id);
                out << "S " << q << ' ' << tag << ' ' << cutoff << ' ' << us(t);
                for(auto id : selected) out << ' ' << id;
                out << '\n';
            }
            const auto& input = cutoff ? selected : docs;
            for(const auto& method : finals) {
                if(!full && method.kind != Kind::PqCos && method.kind != Kind::Fp32) continue;
                if(cutoff && method.kind == Kind::Thq) continue;
                const auto k = (method.kind == Kind::PqCos || method.kind == Kind::Fp32) && full ? 100 : 10;
                const auto start = Clock::now();
                const auto top = ranked(prepared, method.kind, input, k);
                const auto elapsed = us(start);
                out << "F " << q << ' ' << tag << ' ' << cutoff << ' ' << method.name << ' ' << elapsed;
                for(auto& hit : top) out << ' ' << hit.id;
                out << '\n';
            }
        }
    }
};

unsigned coarse_hits(const Config& cfg, const Route& route, const Hits& truth, std::size_t seeds = 3) {
    std::unordered_set<Id> expected;
    for(const auto& hit : truth) expected.insert(hit.id);
    // Diagnostic only: reads the reference membership, never fed to search.
    for(std::size_t s = 0; s < std::min(seeds, route.streams.size()); ++s)
        for(auto head : route.streams[s])
            for(auto id : cfg.routes[s][head.id].members) expected.erase(id);
    return static_cast<unsigned>(truth.size() - expected.size());
}

// Separate from the native whole-posting protocol. Both policies stop at
// 512 unique candidates / 640 visits; tails can reuse 64 paid scores.
Selection bounded(const Config& cfg, const Route& route, Id n, const Ids& skip, Hits* paid) {
    Selection result;
    Bytes seen(n);
    for(auto id : skip) seen[id] = 1;
    auto& ids = result.docs;
    ids.reserve(target);
    if(paid) {
        std::size_t end = 0;
        for(auto hit : *paid) {
            if(seen[hit.id]) continue;
            seen[hit.id] = 1;
            (*paid)[end++] = hit;
        }
        paid->resize(end);
        keep(*paid, 64);
        std::fill(seen.begin(), seen.end(), 0);
        for(auto id : skip) seen[id] = 1;
        for(auto hit : *paid) {
            seen[hit.id] = 1;
            ids.push_back(hit.id);
        }
    }
    std::array<std::size_t, 3> cursor{};
    while(ids.size() < target && result.visited < 640) {
        auto winner = cursor.size();
        for(std::size_t s = 0; s < cursor.size(); ++s) {
            if(cursor[s] == route.streams[s].size()) continue;
            if(winner == cursor.size() ||
               route.streams[s][cursor[s]].score > route.streams[winner][cursor[winner]].score)
                winner = s;
        }
        if(winner == cursor.size()) break;
        const auto row = route.streams[winner][cursor[winner]++].id;
        const auto& group = cfg.routes[winner][row].members;
        for(std::size_t j = paid ? cfg.prefix : 0; j < group.size(); ++j) {
            const auto id = group[j];
            ++result.visited;
            if(!seen[id]) {
                ids.push_back(id);
                seen[id] = 1;
            }
            if(ids.size() == target || result.visited == 640) break;
        }
    }
    return result;
}

// Run all four combinations per topology. The pure scan never retains
// scores. Rotate order by query; keep output and common preparation untimed.
void selection_audit(const Layers& data, std::ostream& out) {
    const auto& input = data.input;
    const Config alternatives[] = {
        {"r4", Kind::Fp32, Kind::Fp32, input.ff},
        {"ivf", Kind::Fp32, Kind::Fp32, input.surrogate}
    };
    constexpr Kind methods[] = {Kind::Fp32, Kind::Int8Cos, Kind::PqCos, Kind::LsqCos};
    for(Id i = 0; i < input.q; ++i) {
        const Prepared query(data, i);
        for(unsigned j = 0; j < 8; ++j) {
            const auto code = (i+j)%8;
            const auto& cfg = alternatives[code/4];
            const bool tails = (code & 2) != 0, memo = (code & 1) != 0;
            const auto start = Clock::now();
            Hits paid;
            const auto route = rank(query, cfg, tails ? &paid : nullptr, memo);
            const auto dots = memo ? route.memo_dots : route.fine_rows;
            const auto ranked_us = us(start);
            const auto post = Clock::now();
            const auto cut = bounded(cfg, route, input.n, input.hidden[i], tails ? &paid : nullptr);
            const auto select_us = us(post);
            const auto filter = Clock::now();
            Ids shortlist;
            for(auto hit : ranked(query, Kind::Thq, cut.docs, 128)) shortlist.push_back(hit.id);
            const auto filter_us = us(filter);
            std::array<Hits, 4> top;
            std::array<double, 4> elapsed{};
            for(unsigned k = 0; k < top.size(); ++k) {
                const auto index = (i+k)%top.size();
                const auto final = Clock::now();
                top[index] = ranked(query, methods[index], shortlist, 10);
                elapsed[index] = us(final);
            }
            out << i << ' ' << cfg.name << ' ' << tails << ' ' << memo << ' '
                << route.fine_rows << ' ' << dots << ' ' << cut.visited << ' '
                << ranked_us << ' ' << select_us << ' ' << filter_us;
            for(double t : elapsed) out << ' ' << t;
            for(auto id : cut.docs) out << ' ' << id;
            for(auto id : shortlist) out << ' ' << id;
            for(const auto& rows : top)
                for(auto hit : rows) out << ' ' << hit.id;
            out << '\n';
        }
    }
}

void run(const Layers& data, std::ostream& out) {
    using K = Kind;
    const auto& input = data.input;
    const auto& ff = input.ff;
    Access dense(ff, data.base, 32), hot(ff, data.base, 8);
    const ScalarRows int4(input, 4), int5(input, 5), int6(input, 6), power(input, 5, 0.75), mu(input, 5, 1, 15);
    const std::vector<Config> configs{
        {"ivf", K::Fp32, K::Fp32, input.ivf, 0},
        {"r4", K::Fp32, K::Fp32, ff},
        {"k16", K::Fp32, K::Fp32, ff, 16},
        {"all16", K::Fp32, K::Fp32, ff, 16, nullptr, nullptr, 0, true},
        {"k8", K::Fp32, K::Fp32, ff, 8},
        {"r4_ivf", K::Fp32, K::Fp32, input.surrogate},
        {"rp5", K::Fp32, K::Fp32, input.sign},
        {"r4int8", K::Int8, K::Int8, ff},
        {"cos8", K::Int8Cos, K::Int8Cos, ff},
        {"int4", K::Fp32, K::Fp32, ff, 32, &int4},
        {"int5", K::Fp32, K::Fp32, ff, 32, &int5},
        {"int6", K::Fp32, K::Fp32, ff, 32, &int6},
        {"power5", K::Fp32, K::Fp32, ff, 32, &power},
        {"mu5", K::Fp32, K::Fp32, ff, 32, &mu},
        {"thq", K::Thq, K::Thq, ff},
        {"thq_dense", K::Thq, K::Thq, ff, 32, nullptr, &dense, 32},
        {"thq_hot", K::Thq, K::Thq, ff, 32, nullptr, &hot, 8},
        {"tq", K::Tq1, K::Tq1, ff},
        {"pq", K::TqPq, K::TqPq, ff},
        {"lsq", K::Lsq, K::Lsq, ff},
        {"tq_cos", K::TqCos, K::TqCos, ff},
        {"pq_cos", K::PqCos, K::PqCos, ff},
        {"lsq_cos", K::LsqCos, K::LsqCos, ff},
        {"coarse_thq", K::Thq, K::Fp32, ff},
        {"coarse_tq", K::Tq1, K::Fp32, ff},
        {"coarse_pq", K::TqPq, K::Fp32, ff},
        {"coarse_lsq", K::Lsq, K::Fp32, ff},
        {"fine_thq", K::Fp32, K::Thq, ff},
        {"fine_tq", K::Fp32, K::Tq1, ff},
        {"fine_pq", K::Fp32, K::TqPq, ff},
        {"fine_lsq", K::Fp32, K::Lsq, ff},
        {"fine_thq16", K::Fp32, K::Thq, ff, 16},
        {"fine_pq16", K::Fp32, K::TqPq, ff, 16}
    };
    out << "B " << dense.packed.size() << ' ' << hot.packed.size() << '\n';
    for(Id i = 0; i < input.q; ++i) {
        const Prepared query(data, i);
        const auto& skip = input.hidden[i];
        Reporter report{out, i, query};
        Ids rows;
        for(Id j = 0; j < input.n; ++j)
            if(!std::binary_search(skip.begin(), skip.end(), j)) rows.push_back(j);
        const auto truth = ranked(query, Kind::Fp32, rows, 10);
        out << "P " << i;
        for(double elapsed : query.timings) out << ' ' << elapsed;
        out << '\n';
        report.run("flat", rows, true);
        std::array<Ids, 3> layouts;
        // Rotate test order; never use gold to choose a route.
        for(std::size_t z = 0; z < configs.size(); ++z) {
            const auto idx = (i+z)%configs.size();
            const auto& cfg = configs[idx];
            const auto route = rank(query, cfg);

            const auto emit = [&](const std::string& tag, const Selection& result, bool full) {
                const auto high = coarse_hits(cfg, route, truth, tag == "one" ? 1 : tag == "two" ? 2 : 3);
                out << "R " << i << ' ' << tag << ' ' << route.coarse_us << ' ' << route.fine_us
                    << ' ' << result.elapsed << ' ' << route.fine_rows << ' ' << result.postings
                    << ' ' << result.visited << ' ' << result.refused << ' ' << high;
                for(auto id : result.docs) out << ' ' << id;
                out << '\n';
                report.run(tag, result.docs, full);
            };
            const auto main = gather(cfg, route, input.n, skip);
            const std::string_view tag = cfg.name;
            if(tag == "thq") layouts[0] = main.docs;
            if(tag == "thq_dense") layouts[1] = main.docs;
            if(tag == "thq_hot") layouts[2] = main.docs;
            emit(cfg.name, main, tag == "r4" || tag == "ivf" || tag == "k16" || tag == "pq" || tag == "r4int8");
            if(tag == "r4") {
                emit("one", gather(cfg, route, input.n, skip, 1), false);
                emit("two", gather(cfg, route, input.n, skip, 2), false);
                emit("ordinal", gather(cfg, route, input.n, skip, 3, true), false);
                emit("round", gather(cfg, route, input.n, skip, 3, false, true), false);
            }
        }
        check(layouts[0] == layouts[1] && layouts[0] == layouts[2], "layout drift");
        if(i%50 == 0) std::cerr << "completed " << i+1 << '/' << input.q << '\n';
    }
}

// Dense score control over the sorted union of *already frozen* windows.
// The union is not a candidate generator. No judgments enter this path.
void score_union(const Path& input, const Path& stats, const Path& centroids,
                 const Path& books, const Path& ordinals, const Path& pq,
                 const Path& additive, const Path& output) {
    constexpr Id n = 1'000'000;
    constexpr Id codes = 20 + 4*n, model = codes + 32*n;
    constexpr Id table = model + 12582912, norms = table + 6144;
    const auto thq_rows = load<std::uint8_t>(ordinals, 96*n);
    const auto tq_rows = load<std::uint8_t>(pq, 64*n);
    const auto lsq = bytes(load<std::uint8_t>(additive, norms + n*4));
    const auto common = load<float>(centroids, dim*4);
    check(lsq.substr(table, 6144) == bytes(common), "unrelated centroid table");
    const Thq4IntervalAdc thq(load<Thq4IntervalAdc::Thresholds>(stats, dim));
    const auto transform = agent_memory::sha256("DE-E5-384-v1");
    const auto profile = thq.profile_id(transform);
    const PackedTq1Pq8Model tq(common, load<float>(books, 8*256*48));
    const PackedLsq32Model lsq32(lsq.substr(table, 6144), lsq.substr(model, 12582912));
    const auto queries = load<float>(input / "queries", 152*dim);
    const auto offsets = load<Id>(input / "offsets", 153);
    check(offsets.front() == 0 && offsets.back() <= 152U * 131072, "union shape");
    const auto slots = load<Id>(input / "slots", offsets.back());
    check(!std::filesystem::exists(output), "fresh union output required");
    std::ofstream out(output, std::ios::binary);
    for(Id i = 0; i != 152; ++i) {
        const auto first = offsets[i], last = offsets[i+1];
        check(first < last && last <= slots.size() && last-first <= 131072, "union offset");
        const auto count = last-first;
        std::string base, side, packed;
        base.reserve(96*count);
        side.reserve(64*count);
        packed.reserve(132*count);
        std::vector<ByteView> views;
        views.reserve(count);
        for(Id j = first; j < last; ++j) {
            const auto id = slots[j];
            check(id < n && (j == first || id > slots[j-1]), "union ordinal");
            check(number<Id>(reinterpret_cast<const std::uint8_t*>(lsq.data())+20+4*id) == id,
                  "LSQ ordinal");
            const auto* row = thq_rows.data()+id*96;
            views.push_back({row, 96});
            base.append(reinterpret_cast<const char*>(row), 96);
            side.append(reinterpret_cast<const char*>(tq_rows.data()+id*64), 64);
            packed.append(reinterpret_cast<const char*>(row), 96);
            packed.append(lsq, codes+id*32, 32);
            packed.append(lsq, norms+id*4, 4);
        }
        const auto q = vector_at(queries, i);
        const auto lut = thq.prepare_routed_byte_lut(q, transform, Thq4IntervalAdc::routed_lut_bytes);
        check(lut.has_value(), "THQ preparation");
        const auto costs = Thq4IntervalAdc::score_routed_byte_lut(*lut, profile, views, count*96);
        check(costs && costs->size() == count, "THQ interval");
        std::vector<double> scores(count);
        out.write(reinterpret_cast<const char*>(costs->data()), count*sizeof(float));
        tq.prepare(q).score_batch(tq.identity(), base, side, scores.data(), count, count);
        out.write(reinterpret_cast<const char*>(scores.data()), count*sizeof(double));
        lsq32.prepare(q).score_batch(lsq32.identity(), packed, scores.data(), count, count);
        out.write(reinterpret_cast<const char*>(scores.data()), count*sizeof(double));
    }
    check(static_cast<bool>(out.flush()), "write union scores");
}

// Controlled full K1 score matrices, not a latency or production route.
// Cap inputs and output blocks; no refinement or teacher IDs enter this arm.
void score_k1(const Path& input, const Path& stats, const Path& centroids,
              const Path& books, const Path& output, bool encode_only) {
    const auto extent = std::filesystem::file_size(input / "means");
    check(extent && extent % (dim*4) == 0 && extent <= 65536*dim*4, "K1 mean extent");
    const auto n = static_cast<Id>(extent / (dim*4));
    const auto means = load<float>(input / "means", n*dim);
    const Thq4IntervalAdc thq(load<Thq4IntervalAdc::Thresholds>(stats, dim));
    const auto transform = agent_memory::sha256("DE-E5-384-v1:mean-K16:raw-dot:v1");
    const auto profile = thq.profile_id(transform);
    const PackedTq1Pq8Model tq(load<float>(centroids, dim*4), load<float>(books, 8*256*48));
    std::string base, side;
    base.reserve(n*96);
    side.reserve(n*64);
    for(Id i = 0; i < n; ++i) {
        const auto v = vector_at(means, i);
        const auto code = thq.encode(v);
        const auto refinement = tq.encode_side(v, code);
        check(code.size() == 96 && refinement.size() == 64, "K1 row extent");
        base.append(reinterpret_cast<const char*>(code.data()), code.size());
        side.append(reinterpret_cast<const char*>(refinement.data()), refinement.size());
    }
    check(!std::filesystem::exists(output), "fresh K1 output required");
    std::ofstream out(output, std::ios::binary);
    out.write(base.data(), base.size());
    out.write(side.data(), side.size());
    if(encode_only) {
        check(static_cast<bool>(out.flush()), "write document rows");
        return;
    }
    const auto queries = load<float>(input / "queries", 152*dim);
    std::vector<ByteView> rows;
    for(Id i = 0; i < n; ++i)
        rows.push_back({reinterpret_cast<const std::uint8_t*>(base.data())+i*96, 96});
    std::vector<double> scores(n);
    Vec costs(n);
    for(Id i = 0; i != 152; ++i) {
        const auto q = vector_at(queries, i);
        const auto prepared = thq.prepare_routed_byte_lut(q, transform, Thq4IntervalAdc::routed_lut_bytes);
        check(prepared.has_value(), "THQ K1 query");
        const auto distance = Thq4IntervalAdc::score_routed_byte_lut(*prepared, profile, rows, n*96);
        check(distance && distance->size() == n, "THQ K1 batch");
        tq.prepare(q).score_batch(tq.identity(), base, side, scores.data(), n, n);
        const double norm = std::sqrt(dot(q.data(), q.data()));
        for(Id j = 0; j < n; ++j) {
            costs[j] = -(*distance)[j];
            scores[j] *= norm*number<float>(reinterpret_cast<const std::uint8_t*>(side.data())+j*64+60);
            check(std::isfinite(costs[j]) && std::isfinite(scores[j]), "nonfinite K1");
        }
        out.write(reinterpret_cast<const char*>(costs.data()), n*sizeof(float));
        out.write(reinterpret_cast<const char*>(scores.data()), n*sizeof(double));
    }
    check(static_cast<bool>(out.flush()), "write K1 scores");
}
} // namespace screen

int main(int argc, char** argv) {
    using namespace screen;
    try {
        if(argc == 10 && std::string_view(argv[1]) == "--score-union") {
            score_union(argv[2], argv[3], argv[4], argv[5], argv[6], argv[7], argv[8], argv[9]);
            return 0;
        }
        if(argc == 7 && (std::string_view(argv[1]) == "--score-k1" ||
                         std::string_view(argv[1]) == "--encode-rows")) {
            score_k1(argv[2], argv[3], argv[4], argv[5], argv[6],
                     std::string_view(argv[1]) == "--encode-rows");
            return 0;
        }
        const bool audit = argc == 9 && std::string_view(argv[8]) == "--selection-audit";
        check(argc == 8 || audit,
              "expected: source layers name routes thresholds centroids output [--selection-audit]");
        const auto start = Clock::now();
        const Path layer = Path(argv[2])/argv[3];
        const Inputs data(argv[1], layer, argv[4], argv[3]);
        const auto input_us = us(start);
        const auto models = Clock::now();
        Layers store(data, layer, argv[5], argv[6]);
        const auto model_us = us(models);
        const auto encoding = Clock::now();
        store.encode();
        const auto encode_us = us(encoding);
        const Path out = argv[7];
        check(std::filesystem::create_directory(out), "new output directory required");
        if(audit) {
            std::ofstream file(out / "selection.txt");
            file << std::setprecision(10);
            selection_audit(store, file);
            check(static_cast<bool>(file.flush()), "selection output failed");
            return 0;
        }
        std::ofstream side(out / "side64.bin", std::ios::binary);
        side.write(reinterpret_cast<const char*>(store.sides.data()), store.sides.size());
        check(static_cast<bool>(side.flush()), "side output failed");
        std::ofstream rows(out / "rows.txt");
        rows << std::setprecision(10) << "M " << input_us << ' ' << model_us << ' ' << encode_us << '\n';
        run(store, rows);
        check(static_cast<bool>(rows.flush()), "screen output failed");
        std::cout << data.q << " live queries, " << data.n << " documents, " << data.means << " K1\n";
        return 0;
    } catch(const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
