#ifndef AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_EXECUTE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_EXECUTE_HPP_INCLUDED

#include "storage.hpp"
#include <agent_memory/lexical/Lexical.hpp>

namespace screen {
enum class Stage { exact, quant, compact, ann, bm25, hybrid };
struct Arm {
    std::string name;
    Stage stage;
    std::size_t shortlist = 0;
    Algorithm algorithm = Algorithm::ivf;
    std::size_t depth = 0;
    std::size_t cap = 0;
    bool reference = false;
};

struct Result {
    std::array<Hit, k> hits{};
    std::size_t size = 0, pool = 0;
    bool complete = true;
    Meter meter;
    Work route;
    double prep_us = 0, route_us = 0, scan_us = 0, final_us = 0, output_us = 0, total_us = 0;
    std::size_t fp_dots = 0, reused = 0;
    void finish(const std::vector<Hit>& top) {
        size = std::min(top.size(), k);
        std::copy_n(top.begin(), size, hits.begin());
    }
};

struct Query {
    Vector values;
    std::vector<std::string> terms;
};

// Query-local, sized to the visited representatives, not to the universe of IDs.
struct Memo {
    std::vector<Id> ids;
    Vector scores;
    void reset(std::size_t capacity) {
        ids.assign(2*capacity+1, invalid_id);
        scores.resize(ids.size());
    }
    template<class F>
    float lookup(Id id, F&& fetch, Result& r) {
        std::size_t slot = id*2654435761U % ids.size();
        while (ids[slot] != id && ids[slot] != invalid_id)
            slot = slot+1 == ids.size() ? 0 : slot+1;
        if (ids[slot] != invalid_id) {
            ++r.reused;
            return scores[slot];
        }
        ids[slot] = id;
        return scores[slot] = fetch();
    }
};

struct Engine {
    Store& data;
    Router& router;
    const Adc& adc;
    Adc::Digest transform, profile;
    std::uint64_t token_count;
    agent_memory::VectorSimilarityComputer scalar{false};
    Best ten{k}, narrow{128}, wide{256}, lex{128};
    std::vector<agent_memory::ByteView> views;
    Bytes scatter;
    std::vector<Id> ids;
    Memo memo;

    Engine(Store& store, Router& r, const Adc& model, Adc::Digest space, std::uint64_t total)
        : data(store), router(r), adc(model), transform(space),
          profile(model.profile_id(space)), token_count(total) {
        views.reserve(128);
        scatter.resize(128*thq_bytes);
    }

    void lexical(const Query& q, const Tx* tx, Meter& m, Best& best) {
        std::unordered_map<Id, double> scores;
        for (const auto& term : q.terms) {
            data.word(term, tx, m, [&](const std::uint8_t* v, std::size_t bytes) {
                require(bytes && bytes%12 == 0, "malformed posting list");
                Id last = 0;
                for (std::size_t i = 0; i < bytes; i += 12) {
                    Id rec[3];
                    std::memcpy(rec, v+i, 12);
                    m.decoded += 12;
                    require(rec[0] < data.n && (i == 0 || last < rec[0]) &&
                            rec[1] > 0 && rec[1] <= rec[2], "malformed lexical posting");
                    last = rec[0];
                    scores[last] += agent_memory::bm25_term_score(
                        rec[1], bytes/12, rec[2], data.n, token_count, {1.2f, .75f});
                }
            });
        }
        for (auto item : scores) if (item.second > 0) best.offer(item.second, item.first);
    }

    void apply(const Arm& arm, const Query& q, const Tx* tx, Result& r) {
        auto& m = r.meter;
        const auto& vector = q.values;
        const auto& dot = arm.reference && arm.stage == Stage::exact ? scalar : router.dot;
        const auto start = Clock::now();
        ten.reset();
        narrow.reset();
        wide.reset();
        lex.reset();
        require(vector.size() == dim, "bad query");
        auto& compact = arm.shortlist == 256 ? wide : narrow;
        std::optional<Adc::RoutedPrepared> lut;
        if (arm.shortlist) {
            lut = adc.prepare_routed_byte_lut(vector, transform, Adc::routed_lut_bytes);
            require(bool(lut), "ADC query rejected");
        }
        const bool routed = arm.stage == Stage::ann;
        const bool use_memo = routed && !arm.reference && router.heads[0].fine.empty() &&
            (arm.algorithm == Algorithm::ff16 || arm.algorithm == Algorithm::ff32);
        if (use_memo) memo.reset(std::min<std::size_t>(data.n, 96*arm.depth+arm.cap));
        auto score = [&](const std::uint8_t* p) {
            alignas(32) float row[dim];
            std::memcpy(row, p, fp_bytes);
            m.decoded += fp_bytes;
            ++r.fp_dots;
            return dot.dot_product_values(vector.data(), row, dim);
        };
        auto exact = [&](Id id) {
            auto fetch = [&]() {
                float value = 0;
                data.one(fp, id, tx, m, [&](const std::uint8_t* v) { value = score(v); });
                return value;
            };
            return use_memo ? memo.lookup(id, fetch, r) : fetch();
        };
        r.prep_us = elapsed(start);
        if (routed) {
            auto t = Clock::now();
            router.representative = exact;
            try {
                r.route = router.route(vector, arm.algorithm, arm.depth, arm.cap, arm.reference);
            } catch (...) {
                router.representative = {};
                throw;
            }
            router.representative = {};
            r.pool = router.selected.size();
            r.complete = r.pool == arm.cap;
            r.route_us = elapsed(t);
        }

        auto t = Clock::now();
        auto adc_block = [&](const std::uint8_t* v, std::size_t count, std::size_t offset) {
            require(count <= 128 && bool(lut), "ADC tile shape");
            views.clear();
            for (std::size_t j = 0; j < count; ++j)
                views.push_back({v+j*thq_bytes, thq_bytes});
            auto values = Adc::score_routed_byte_lut(*lut, profile, views, count*thq_bytes);
            views.clear();
            require(values && values->size() == count, "short ADC tile");
            for (std::size_t j = 0; j < count; ++j) {
                const auto row = routed ? router.selected[offset+j] : static_cast<Id>(offset+j);
                compact.offer(-(*values)[j], row);
            }
        };
        if (arm.stage == Stage::compact) {
            data.scan(thq, tx, m, [&](Id first, const std::uint8_t* v, Id count) {
                adc_block(v, count, first);
            });
        } else if (arm.stage == Stage::quant) {
            const auto inv = 1/std::sqrt(dot.dot_product_values(vector.data(), vector.data(), dim));
            data.scan(i8, tx, m, [&](Id first, const std::uint8_t* v, Id count) {
                for (Id j = 0; j < count; ++j, v += i8_bytes) {
                    float inverse;
                    std::memcpy(&inverse, v+dim, sizeof(inverse));
                    m.decoded += sizeof(inverse);
                    const float value = score_i8(reinterpret_cast<const std::int8_t*>(v),
                                                 inverse, vector.data(), arm.reference);
                    ten.offer(value*inv, first+j);
                }
            });
        } else if (arm.stage == Stage::exact || arm.stage == Stage::hybrid) {
            auto& target = arm.stage == Stage::exact ? ten : narrow;
            data.scan(fp, tx, m, [&](Id first, const std::uint8_t* v, Id count) {
                for (Id j = 0; j < count; ++j)
                    target.offer(score(v+fp_bytes*j), first+j);
            });
        } else if (routed && arm.shortlist) {
            for (std::size_t i = 0; i < r.pool; i += 128) {
                const auto tile = std::min<std::size_t>(128, r.pool-i);
                for (std::size_t j = 0; j < tile; ++j) {
                    data.one(thq, router.selected[i+j], tx, m, [&](const std::uint8_t* v) {
                        std::memcpy(scatter.data()+j*thq_bytes, v, thq_bytes);
                        m.decoded += thq_bytes;
                    });
                }
                adc_block(scatter.data(), tile, i);
            }
        }
        if (arm.stage == Stage::bm25 || arm.stage == Stage::hybrid)
            lexical(q, tx, m, arm.stage == Stage::bm25 ? ten : lex);
        r.scan_us = elapsed(t);
        t = Clock::now();
        if (arm.shortlist || routed) {
            ids.clear();
            if (arm.shortlist)
                for (auto item : compact.finish()) ids.push_back(item.id);
            else ids = router.selected;
            // Keep selection fixed and gather in key order for locality.
            if (!arm.reference) std::sort(ids.begin(), ids.end());
            for (Id id : ids) ten.offer(exact(id), id);
        } else if (arm.stage == Stage::hybrid) {
            std::unordered_map<Id, double> fused;
            for (auto* engine : {&narrow, &lex}) {
                int rank = 0;
                for (auto hit : engine->finish()) fused[hit.id] += 1.0/(60 + ++rank);
            }
            for (auto hit : fused) ten.offer(hit.second, hit.first);
        }
        r.final_us = elapsed(t);
        t = Clock::now();
        r.finish(ten.finish());
        r.output_us = elapsed(t);
    }

    Result run(const Arm& arm, const Query& q) {
        const auto start = Clock::now();
        Result result;
        data.pinned(result.meter, [&](const Tx* tx) { apply(arm, q, tx, result); });
        result.total_us = elapsed(start);
        return result;
    }
};

} // namespace screen
#endif
