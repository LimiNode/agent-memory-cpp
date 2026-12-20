#ifndef AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_EXECUTE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_EXECUTE_HPP_INCLUDED

#include "storage.hpp"
#include <agent_memory/lexical/Lexical.hpp>

namespace screen {
enum class Stage { exact, quant, compact, ann, bm25, hybrid, additive };
struct Arm {
    std::string name;
    Stage stage;
    std::size_t shortlist = 0;
    Algorithm algorithm = Algorithm::ivf;
    std::size_t depth = 0;
    std::size_t cap = 0;
    bool reference = false;
    bool quant_final = false;
};

struct Result {
    std::array<Hit, top_k> hits{};
    std::size_t size = 0, pool = 0;
    bool complete = true;
    Meter meter;
    Work route;
    double prep_us = 0, route_us = 0, scan_us = 0, final_us = 0, output_us = 0, total_us = 0;
    std::size_t fp_dots = 0, reused = 0;
    void finish(const std::vector<Hit>& top) {
        size = std::min(top.size(), top_k);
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
    // Closed prefix fixture only. Walk-all applies the same predicate
    // before scoring but cannot seek past the non-matching rows.
    Id eligible = data.n;
    bool walk_all = false;
    Router& router;
    const Adc& adc;
    Adc::Digest transform, profile;
    std::uint64_t token_count;
    agent_memory::VectorSimilarityComputer scalar{false};
    Best ten{top_k}, narrow{128}, wide{256}, lex{128};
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
        std::optional<agent_memory::detail::PackedLsq32Query> additive;
        if (arm.stage == Stage::additive) {
            require(bool(data.model), "missing LSQ model");
            additive.emplace(data.model->prepare(vector));
        } else if (arm.shortlist && arm.stage != Stage::quant) {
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
                if (!tx) {
                    require(id < data.n, "invalid RAM row");
                    ++m.records;
                    m.bytes += fp_bytes;
                    ++r.fp_dots;
                    return dot.dot_product_values(vector.data(),data.resident.data()+dim*id,dim);
                }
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
                const auto row = routed ? ids[offset+j] : static_cast<Id>(offset+j);
                compact.offer(-(*values)[j], row);
            }
        };
        const auto inverse_q = (arm.stage == Stage::quant || arm.quant_final)
            ? 1/std::sqrt(dot.dot_product_values(vector.data(), vector.data(), dim)) : 0.0f;
        auto quantized = [&](const std::uint8_t* v) {
            float inverse;
            std::memcpy(&inverse, v+dim, sizeof(inverse));
            m.decoded += sizeof(inverse);
            return score_i8(reinterpret_cast<const std::int8_t*>(v),
                            inverse, vector.data(), arm.reference)*inverse_q;
        };
        if (arm.stage == Stage::compact) {
            data.scan(thq, tx, m, [&](Id first, const std::uint8_t* v, Id count) {
                adc_block(v, std::min(count,eligible-first), first);
            },eligible);
        } else if (arm.stage == Stage::additive) {
            data.scan(lsq, tx, m, [&](Id first, const std::uint8_t* v, Id count) {
                std::array<double,128> scores{};
                std::string_view packed(reinterpret_cast<const char*>(v),count*stride[lsq]);
                additive->score_batch(data.model->identity(),packed,scores.data(),count,scores.size());
                for (Id j = 0; j < count; ++j)
                    (arm.shortlist ? compact : ten).offer(scores[j],first+j);
            });
        } else if (arm.stage == Stage::quant) {
            data.scan(i8, tx, m, [&](Id first, const std::uint8_t* v, Id count) {
                count = std::min(count,eligible-first);
                for (Id j = 0; j < count; ++j, v += i8_bytes) {
                    (arm.shortlist ? compact : ten).offer(quantized(v), first+j);
                }
            },eligible);
        } else if (arm.stage == Stage::exact || arm.stage == Stage::hybrid) {
            auto& target = arm.stage == Stage::exact ? ten : narrow;
            if (!tx) {
                std::array<float,128> scores{};
                for (Id i = 0; i < eligible; i += 128) {
                    auto count = std::min<Id>(128, eligible-i);
                    dot.dot_products(vector.data(),data.resident.data()+dim*i,count,dim,scores.data());
                    for (Id j = 0; j < count; ++j) target.offer(scores[j],i+j);
                }
                m.records += eligible;
                m.bytes += eligible*fp_bytes;
                r.fp_dots += eligible;
            } else {
                data.scan(fp, tx, m, [&](Id first, const std::uint8_t* v, Id count) {
                    if (first >= eligible) return;
                    count = std::min(count,eligible-first);
                    for (Id j = 0; j < count; ++j) target.offer(score(v+fp_bytes*j), first+j);
                },walk_all ? 0 : eligible);
            }
        } else if (routed && arm.shortlist) {
            ids = router.selected;
            std::sort(ids.begin(), ids.end());
            data.gather(thq, ids, tx, m, [&](std::size_t offset, const std::uint8_t* v) {
                const auto lane = offset%128;
                std::memcpy(scatter.data()+lane*thq_bytes, v, thq_bytes);
                m.decoded += thq_bytes;
                if (lane == 127 || offset+1 == r.pool)
                    adc_block(scatter.data(), lane+1, offset-lane);
            });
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
            if (arm.quant_final) {
                data.gather(i8, ids, tx, m, [&](std::size_t j, const std::uint8_t* v) {
                    ten.offer(quantized(v), ids[j]);
                });
            } else if (tx && !use_memo && !arm.reference) {
                data.gather(fp, ids, tx, m, [&](std::size_t j, const std::uint8_t* v) {
                    ten.offer(score(v), ids[j]);
                });
            } else {
                for (Id id : ids) ten.offer(exact(id), id);
            }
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
