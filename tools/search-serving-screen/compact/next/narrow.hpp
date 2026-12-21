#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_COMPACT_NEXT_NARROW_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_COMPACT_NEXT_NARROW_HPP_INCLUDED

#include "../final.hpp"
#include <agent_memory/domain/Sha256.hpp>
#include <immintrin.h>

namespace screen::compact::narrow {

constexpr Id population = 1000000;
constexpr Id bytes4 = dim/2 + 4;

// Research-only fine row. Split low and high nibbles by AVX dot lanes.
// This is neither a document codec nor a proposed durable representation.
inline float dot4(const Byte* row,const Vector& q) {
    auto lo = _mm256_setzero_ps(), hi = _mm256_setzero_ps();
    const auto mask = _mm_set1_epi8(15);
    const auto bias = _mm_set1_epi8(7);
    for(Id i=0; i<dim; i+=16) {
        const auto x = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(row+i/2));
        const auto a = _mm_sub_epi8(_mm_and_si128(x,mask),bias);
        const auto b = _mm_sub_epi8(_mm_and_si128(_mm_srli_epi16(x,4),mask),bias);
        lo = _mm256_add_ps(lo,_mm256_mul_ps(_mm256_cvtepi32_ps(_mm256_cvtepi8_epi32(a)),
                                             _mm256_loadu_ps(q.data()+i)));
        hi = _mm256_add_ps(hi,_mm256_mul_ps(_mm256_cvtepi32_ps(_mm256_cvtepi8_epi32(b)),
                                             _mm256_loadu_ps(q.data()+i+8)));
    }
    alignas(32) float sum[8];
    _mm256_store_ps(sum,_mm256_add_ps(lo,hi));
    return std::accumulate(sum,sum+8,0.0F)*number<float>(row+dim/2);
}

inline float dot8(const Byte* row,const Vector& q) {
    return score_i8(reinterpret_cast<const std::int8_t*>(row),
                    number<float>(row+dim),q.data(),false);
}

struct Bank {
    Router router;
    Bytes data;
    Ids index;
    Id width = 0;
    std::string mode;
    std::size_t visits = 0;
    std::size_t evaluated = 0;
    std::size_t postings = 0;
    std::size_t unique = 0;
    Vector cache;
    std::vector<std::uint64_t> valid;

    std::size_t active() const {
        auto bytes = [](const Stream& s) {
            return s.coarse.size()+s.fine.size()+4*(s.offsets.size()+s.ids.size()+
                s.scales.size()+s.means.size()+s.fine_starts.size()+s.bank_starts.size());
        };
        std::size_t n = data.size()+4*index.size()+bytes(router.ivf);
        for(auto& h : router.heads) n += bytes(h);
        return n;
    }

    Work run(const Vector& q, Id depth, const Byte* final8 = nullptr) {
        visits=0;
        evaluated=0;
        if(mode=="ivf") return router.route(q,Algorithm::Ivf,65536,5000,false);
        if(mode=="coarse") return router.route(q,Algorithm::None,depth,5000,false);
        if(mode=="native")
            return router.route(q,width==16 ? Algorithm::Ff16 : Algorithm::Ff32,depth,5000,false);
        const bool shared=mode=="reuse" || mode=="memo";
        const bool four=mode=="q4" || mode=="memo4";
        const bool memo=mode=="memo" || mode=="memo4";
        if(memo) {
            cache.resize(population);
            valid.assign(population/64,0);
        }
        const bool exact=mode=="serial";
        require(!shared || final8,"missing shared column");
        router.representative_group=[this,shared,four,exact,final8,memo](const Id* ids,std::size_t count,
                                                                   const Vector& query) {
            float best=-std::numeric_limits<float>::infinity();
            count=std::min<std::size_t>(width,count);
            visits+=count;
            for(std::size_t j=0; j<count; ++j) {
                const auto id=ids[j];
                const auto mask=std::uint64_t(1)<<(id%64);
                if(memo && (valid[id/64]&mask)) {
                    best=std::max(best,cache[id]);
                    continue;
                }
                ++evaluated;
                const auto slot=shared ? id : index[id];
                require(slot!=invalid_id,"missing fine row");
                const auto* row=(shared ? final8 : data.data())+(four ? bytes4 : i8_bytes)*slot;
                if(exact) {
                    const auto scale=number<float>(row+dim);
                    float sum=0;
                    for(std::size_t i=0; i<dim; ++i)
                        sum+=int(reinterpret_cast<const std::int8_t*>(row)[i])*scale*query[i];
                    best=std::max(best,sum);
                } else {
                    const auto score=four ? dot4(row,query) : dot8(row,query);
                    if(memo) {
                        cache[id]=score;
                        valid[id/64]|=mask;
                    }
                    best=std::max(best,score);
                }
            }
            return best;
        };
        auto work=router.route(q,Algorithm::Ff32,depth,5000,false);
        work.fine=visits;
        return work;
    }
};

// Digest sorted IDs outside the query timer. This tests pool membership,
// not the pre-sort enumeration order.
inline std::string checksum(const Ids& pool) {
    const auto* data=reinterpret_cast<const char*>(pool.data());
    const auto hash=agent_memory::sha256({data,pool.size()*sizeof(Id)});
    std::string text;
    constexpr char digits[]="0123456789abcdef";
    for(auto byte:hash) {
        text.push_back(digits[byte>>4]);
        text.push_back(digits[byte&15]);
    }
    return text;
}

template<class Reader>
inline Ids finish_with(Ids& pool, Reader read_row, const Vector& q, Id expected) {
    require(pool.size()==expected,"short candidate pool");
    std::sort(pool.begin(),pool.end());
    require(std::adjacent_find(pool.begin(),pool.end())==pool.end(),"duplicate ANN candidate");
    Best best(10);
    const auto inv=1.0F/std::sqrt(fp_score(reinterpret_cast<const Byte*>(q.data()),q.data(),false));
    for(auto id:pool) {
        require(id<population,"invalid candidate");
        best.offer(dot8(read_row(id),q)*inv,id);
    }
    Ids result;
    for(auto hit:best.finish()) result.push_back(hit.id);
    return result;
}

inline Ids finish(Ids& pool, const Byte* rows, const Vector& q, Id expected=5000) {
    return finish_with(pool,[rows](Id id) { return rows+id*i8_bytes; },q,expected);
}

} // namespace screen::compact::narrow
#endif
