#include "screen.hpp"

#include <immintrin.h>

namespace screen {

void Stream::read(const Json& row, std::size_t n, bool is_ivf, bool need_bank, bool need_ff) {
    auto cells = row.at("cells").get<Id>();
    require(cells > 0 && cells <= 65536, "cell count");
    auto counts = load<Id>(row.at("counts").get<std::string>(), cells);
    ids = load<Id>(row.at("order").get<std::string>(), n);
    std::vector<bool> check(n);
    for (auto id : ids) {
        require(id < n && !check[id], "posting permutation");
        check[id] = true;
    }
    offsets.assign(1, 0);
    bank_starts.assign(1, 0);
    fine_starts.assign(1, 0);
    for (auto count : counts) {
        require(count <= n-offsets.back() && (count || is_ivf), "malformed posting");
        offsets.push_back(offsets.back()+count);
        bank_starts.push_back(bank_starts.back()+std::min(count, Id{8}));
        fine_starts.push_back(fine_starts.back()+std::min(count, Id{32}));
    }
    require(offsets.back() == n, "short postings");
    if (need_bank)
        bank = load<float>(row.at("bank").get<std::string>(), bank_starts.back()*dim);
    if (need_ff && row.contains("fine")) {
        coarse = load<std::int8_t>(row.at("coarse").get<std::string>(), (cells+31)/32*32*dim);
        scales = load<float>(row.at("scale").get<std::string>(), dim);
        fine = load<std::uint8_t>(row.at("fine").get<std::string>(), fine_starts.back()*i8_bytes);
        for (Id cell = 0; cell < cells; ++cell)
            interleave(fine.data()+fine_starts[cell]*i8_bytes, fine_starts[cell+1]-fine_starts[cell]);
    } else if (is_ivf || need_ff) {
        means = load<float>(row.at("mean").get<std::string>(), cells*dim);
    }
}

Json Stream::storage() const {
    return {{"cells", count()}, {"posting_bytes", (ids.size()+offsets.size())*sizeof(Id)},
            {"means_bytes", means.size()*4+coarse.size()+scales.size()*4},
            {"ff_side_bytes", fine.size()+fine_starts.size()*4},
            {"bank_bytes", bank.size()*4+bank_starts.size()*4}};
}

void Router::read(const Json& manifest, std::size_t n, bool need_ivf, bool need_bank, bool need_ff) {
    population = n;
    if (need_ivf) ivf.read(manifest.at("ivf"), n, true, false, false);
    for (std::size_t i = 0; i < heads.size(); ++i) {
        if (need_bank || need_ff)
            heads[i].read(manifest.at("seeds").at(i), n, false, need_bank, need_ff);
        orders[i].reserve(std::max(ivf.count(), heads[i].count()));
    }
}

// Preserve historical K1 integer products and their order. The vector lanes
// are independent addresses, not partial sums for one address.
static void tiled(const Stream& s, const Vector& query, float* scores, bool reference) {
    std::array<float, dim> weights{};
    for (std::size_t d = 0; d < dim; ++d) weights[d] = s.scales[d] * query[d];
    for (std::size_t first = 0; first < s.count(); first += 32) {
        const auto* tile = s.coarse.data()+first*dim;
        const auto valid = std::min<std::size_t>(32, s.count()-first);
        if (reference) {
            Vector temp(32, 0);
            for (std::size_t d = 0; d < dim; ++d) {
                for (std::size_t j = 0; j < 32; ++j)
                    temp[j] += tile[32*d+j] * weights[d];
            }
            std::copy_n(temp.begin(), valid, scores+first);
            continue;
        }
        __m256 sums[4]{};
        for (std::size_t d = 0; d < dim; ++d) {
            const auto weight = _mm256_set1_ps(weights[d]);
            for (int v = 0; v < 4; ++v) {
                __m128i x = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(tile+32*d+8*v));
                const auto f = _mm256_cvtepi32_ps(_mm256_cvtepi8_epi32(x));
                sums[v] = _mm256_add_ps(sums[v], _mm256_mul_ps(f, weight));
            }
        }
        alignas(32) float scratch[32];
        for (int v = 0; v < 4; ++v) _mm256_store_ps(scratch+8*v, sums[v]);
        std::copy_n(scratch, valid, scores+first);
    }
}

// Reorder one posting in-place at load, not on disk. A tile stops at
// row 16 so FF16 reads exactly the same representatives as FF32's first
// half. A short tile has no padding; all 384 planes precede the scales.
void interleave(std::uint8_t* src, std::size_t count) {
    std::uint8_t tmp[16*i8_bytes];
    while (count) {
        const auto n = std::min<std::size_t>(16,count);
        std::memcpy(tmp,src,n*i8_bytes);
        for (std::size_t j = 0; j < n; ++j) {
            for (std::size_t d = 0; d < dim; ++d) {
                const auto code = tmp[j*i8_bytes+d];
#if AGENT_MEMORY_SCREEN_CENTERED
                require(code != 255, "cannot re-center +128");
                src[d*n+j] = static_cast<std::uint8_t>(int(code)-127);
#else
                src[d*n+j] = code;
#endif
            }
            std::memcpy(src+dim*n+j*4,tmp+j*i8_bytes+dim,4);
        }
        src += n*i8_bytes;
        count -= n;
    }
}

float fine_max(const std::uint8_t* src, const Vector& q, std::size_t count, bool reference) {
    float maximum = -std::numeric_limits<float>::infinity();
    while (count) {
        const auto n = std::min<std::size_t>(16,count);
        alignas(32) float scales[16]{}, values[16]{};
        std::memcpy(scales,src+n*dim,n*4);
        if (reference || n == 1) {
            for (std::size_t j = 0; j < n; ++j)
                for (std::size_t d = 0; d < dim; ++d)
#if AGENT_MEMORY_SCREEN_CENTERED
                    values[j] += (src[d*n+j] < 128 ? int(src[d*n+j]) : int(src[d*n+j])-256)*scales[j]*q[d];
#else
                    values[j] += (static_cast<int>(src[d*n+j])-127)*scales[j]*q[d];
#endif
        } else {
            // At least two rows: even the final short eight-byte load
            // stays in this tile (n*4 scale bytes follow the last plane).
            // Zero scales on unused lanes; ignore them in the maximum.
            const auto update = [](const std::uint8_t* p, __m256 scale, __m256 x, __m256 sum) {
                const auto bytes = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(p));
#if AGENT_MEMORY_SCREEN_CENTERED
                const auto code = _mm256_cvtepi8_epi32(bytes);
#else
                const auto code = _mm256_sub_epi32(_mm256_cvtepu8_epi32(bytes),_mm256_set1_epi32(127));
#endif
                const auto decoded = _mm256_mul_ps(_mm256_cvtepi32_ps(code),scale);
                return _mm256_add_ps(sum,_mm256_mul_ps(decoded,x));
            };
            auto lo = _mm256_setzero_ps(), hi = _mm256_setzero_ps();
            const auto low = _mm256_load_ps(scales), high = _mm256_load_ps(scales+8);
            for (std::size_t d = 0; d < dim; ++d) {
                const auto x = _mm256_set1_ps(q[d]);
                lo = update(src+d*n,low,x,lo);
                if (n > 8) hi = update(src+d*n+8,high,x,hi);
            }
            _mm256_store_ps(values,lo);
            _mm256_store_ps(values+8,hi);
        }
        maximum = std::max(maximum, *std::max_element(values, values+n));
        src += n*i8_bytes;
        count -= n;
    }
    return maximum;
}

static bool lower_priority(const Hit& a, const Hit& b) { return b < a; }

void Router::rank_seed(const Vector& q, Algorithm alg, std::size_t depth, bool reference,
                       const Stream& s, std::vector<Hit>& list, Work& w) {
    auto t = Clock::now();
    const auto n = s.count();
    list.resize(n);
    scores.resize(n);
    if (alg == Algorithm::Bank8) {
        for (Id cell = 0; cell < n; ++cell) {
            float best = -std::numeric_limits<float>::infinity();
            for (auto i = s.bank_starts[cell]; i < s.bank_starts[cell+1]; ++i) {
                best = std::max(best, dot.dot_product_values(q.data(), s.bank.data()+dim*i, dim));
            }
            scores[cell] = best;
        }
        w.coarse += s.bank.size()/dim;
        w.model_bytes += s.bank.size()*4;
    } else {
        if (!s.coarse.empty()) {
            tiled(s, q, scores.data(), reference);
            w.model_bytes += s.coarse.size()+dim*4;
        } else {
            dot.dot_products(q.data(), s.means.data(), n, dim, scores.data());
            w.model_bytes += n*fp_bytes;
        }
        w.coarse += n;
    }
    for (Id i = 0; i < n; ++i) {
        require(std::isfinite(scores[i]), "coarse score");
        list[i] = {scores[i], i};
    }
    if (reference && depth < n && alg != Algorithm::Ivf)
        std::sort(list.begin(), list.end());
    if (depth < n && alg != Algorithm::Ivf) {
        if (!reference) std::nth_element(list.begin(), list.begin()+depth, list.end());
        list.resize(depth);
    }
    w.coarse_us += elapsed(t);
    t = Clock::now();
    if (alg == Algorithm::Ff16 || alg == Algorithm::Ff32) {
        // The winners are already fixed. Visit the resident blocks in
        // address order before building the score-then-ID heap.
        if (ordered_refine && !s.fine.empty() && !reference) {
            std::sort(list.begin(),list.end(),[](Hit a, Hit b) { return a.id < b.id; });
        }
        const std::size_t limit = alg == Algorithm::Ff16 ? 16 : 32;
        for (auto& hit : list) {
            const auto used = std::min(limit, s.extent(hit.id));
            if (s.fine.empty() && representative_group) {
                hit.score=representative_group(s.ids.data()+s.offsets[hit.id],used,q);
            } else if (s.fine.empty()) {
                double best = -std::numeric_limits<double>::infinity();
                for (std::size_t j = 0; j < used; ++j) {
                    const Id id = s.ids[s.offsets[hit.id]+j];
                    best = std::max(best, static_cast<double>(representative(id)));
                }
                hit.score = best;
            } else {
                hit.score = fine_max(s.fine.data()+i8_bytes*s.fine_starts[hit.id], q, used, reference);
                w.model_bytes += used*i8_bytes;
            }
            require(std::isfinite(hit.score), "refinement score");
            w.fine += used;
        }
    }
    if (!reference) {
        std::make_heap(list.begin(), list.end(), lower_priority);
    } else if (depth >= n || alg != Algorithm::Bank8) {
        std::sort(list.begin(), list.end());
    }
    w.refine_us += elapsed(t);
}

Work Router::route(const Vector& q, Algorithm alg, std::size_t depth, std::size_t cap,
                   bool reference) {
    Work w;
    const auto streams = alg == Algorithm::Ivf ? 1U : 3U;
    auto table = [&](unsigned s) -> const Stream& { return streams == 1 ? ivf : heads[s]; };
    require(cap && depth && q.size() == dim && cap <= population, "invalid budget");
    for (unsigned s = 0; s < streams; ++s)
        rank_seed(q, alg, depth, reference, table(s), orders[s], w);
    merge_ranked(alg, cap, reference, w);
    return w;
}

void Router::merge_ranked(Algorithm alg, std::size_t cap, bool reference, Work& w) {
    require(cap && cap <= population, "invalid merge budget");
    const auto streams = alg == Algorithm::Ivf ? 1U : 3U;
    auto table = [&](unsigned s) -> const Stream& { return streams == 1 ? ivf : heads[s]; };
    const auto start = Clock::now();
    std::array<std::size_t, 3> pos{};
    selected.clear();
    selected.reserve(cap);
    if (streams != 1) seen.assign(2*cap+1, invalid_id);
    while (selected.size() < cap) {
        unsigned which = streams;
        for (unsigned i = 0; i < streams; ++i) {
            if (pos[i] == orders[i].size()) continue;
            if (which == streams || orders[i][pos[i]].score > orders[which][pos[which]].score)
                which = i;
        }
        if (which == streams) break;
        auto& list = orders[which];
        const auto id = list[pos[which]].id;
        if (reference) {
            ++pos[which];
        } else {
            std::pop_heap(list.begin(), list.end(), lower_priority);
            list.pop_back();
        }
        ++w.probes;
        const auto& s = table(which);
        for (auto i = s.offsets[id]; i < s.offsets[id+1] && selected.size() < cap; ++i) {
            const auto row = s.ids[i];
            ++w.entries;
            if (streams != 1) {
                std::size_t h = (row*2654435761U) % seen.size();
                while (seen[h] != row && seen[h] != invalid_id)
                    h = h+1 == seen.size() ? 0 : h+1;
                if (seen[h] == row) {
                    ++w.collisions;
                    continue;
                }
                seen[h] = row;
            }
            selected.push_back(row);
        }
    }
    w.merge_us = elapsed(start);
}

} // namespace screen
