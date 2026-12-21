#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_COMPACT_NEXT_STEP_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_COMPACT_NEXT_STEP_HPP_INCLUDED

#include "narrow.hpp"
#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace screen::compact::narrow {

// Same row coordinates as the validated historical fine bank. Transpose
// eight rows at a time in registers to keep the dimension reduction serial
// in each lane. The final partial group uses duplicate valid addresses but
// never writes a score for a padded lane. Input rows stay in document order.
inline void step_batch(Bank& b,const Vector& q,const Byte* column,
                       const std::array<Id,8>& ids,std::size_t count) {
    require(count>0 && count<=8,"bad step batch");
    const Byte* rows[8];
    float scale[8];
    for(std::size_t i=0;i<8;++i) {
        const auto id=ids[i<count ? i : 0];
        rows[i]=column+i8_bytes*id;
        scale[i]=number<float>(b.data.data()+4*id);
    }
    const auto steps=_mm256_loadu_ps(scale);
    auto sum=_mm256_setzero_ps();
    for(std::size_t d=0;d<dim;d+=8) {
        auto row=[&](int i) {
            return _mm_loadl_epi64(reinterpret_cast<const __m128i*>(rows[i]+d));
        };
        const auto ab=_mm_unpacklo_epi8(row(0),row(1));
        const auto cd=_mm_unpacklo_epi8(row(2),row(3));
        const auto ef=_mm_unpacklo_epi8(row(4),row(5));
        const auto gh=_mm_unpacklo_epi8(row(6),row(7));
        const auto lo0=_mm_unpacklo_epi16(ab,cd), lo1=_mm_unpacklo_epi16(ef,gh);
        const auto hi0=_mm_unpackhi_epi16(ab,cd), hi1=_mm_unpackhi_epi16(ef,gh);
        auto add=[&](__m128i signed_bytes,std::size_t k) {
            const auto digits=_mm256_cvtepi32_ps(_mm256_cvtepi8_epi32(signed_bytes));
            const auto decoded=_mm256_mul_ps(digits,steps);
            sum=_mm256_add_ps(sum,_mm256_mul_ps(decoded,_mm256_set1_ps(q[d+k])));
        };
        auto pair=[&](__m128i lanes,std::size_t k) {
            add(lanes,k);
            add(_mm_srli_si128(lanes,8),k+1);
        };
        pair(_mm_unpacklo_epi32(lo0,lo1),0);
        pair(_mm_unpackhi_epi32(lo0,lo1),2);
        pair(_mm_unpacklo_epi32(hi0,hi1),4);
        pair(_mm_unpackhi_epi32(hi0,hi1),6);
    }
    float result[8];
    _mm256_storeu_ps(result,sum);
    for(std::size_t i=0;i<count;++i) b.cache[ids[i]]=result[i];
}

// Ascending document IDs are also ascending addresses in the Q4 bank.
// Evaluate the union of all three streams once; the posting order and
// merge budget are left intact. No score is reused across queries.
inline Work ordered(Bank& b,const Vector& q,Id depth,const Byte* final8) {
    auto& r=b.router;
    Work w;
    const bool four=b.mode=="order4";
    const bool exact=b.mode=="step", scaled=b.mode=="step8";
    require((four || ((b.mode=="order" || exact || scaled) && final8)) && b.width==32 &&
            (depth==8192 || depth==16384),"bad ordered refinement");
    for(unsigned s=0; s<r.heads.size(); ++s)
        r.rank_seed(q,Algorithm::None,depth,false,r.heads[s],r.orders[s],w);
    auto t=Clock::now();
    b.cache.resize(population);
    b.valid.assign((population+63)/64,0);
    b.evaluated=0;
    auto groups=[&](auto visit) {
        for(unsigned s=0; s<r.heads.size(); ++s) {
            const auto& head=r.heads[s];
            for(auto& hit:r.orders[s]) {
                visit(hit,head.ids.data()+head.offsets[hit.id],
                      std::min<std::size_t>(b.width,head.extent(hit.id)));
            }
        }
    };
    groups([&](Hit&,const Id* ids,std::size_t count) {
        w.fine+=count;
        for(std::size_t i=0; i<count; ++i)
            b.valid[ids[i]/64]|=std::uint64_t{1}<<(ids[i]%64);
    });
    std::array<Id,8> lanes{};
    std::size_t filled=0;
    for(Id j=0; j<b.valid.size(); ++j) {
        for(auto bits=b.valid[j]; bits; bits&=bits-1) {
#if defined(_MSC_VER)
            unsigned long bit=0;
            _BitScanForward64(&bit,bits);
#else
            const auto bit=static_cast<Id>(__builtin_ctzll(bits));
#endif
            const Id id=j*64+bit;
            if(exact) {
                lanes[filled++]=id;
                if(filled==lanes.size()) {
                    step_batch(b,q,final8,lanes,filled);
                    filled=0;
                }
            } else if(scaled) {
                const auto* v=reinterpret_cast<const std::int8_t*>(final8+id*i8_bytes);
                b.cache[id]=score_i8(v,number<float>(b.data.data()+4*id),q.data(),false);
            } else if(four) {
                const auto slot=b.index[id];
                require(slot<b.unique,"missing fine row");
                b.cache[id]=dot4(b.data.data()+slot*bytes4,q);
            } else b.cache[id]=dot8(final8+id*i8_bytes,q);
            ++b.evaluated;
        }
    }
    if(filled) step_batch(b,q,final8,lanes,filled);
    groups([&](Hit& hit,const Id* ids,std::size_t count) {
        float score=-std::numeric_limits<float>::infinity();
        for(std::size_t i=0; i<count; ++i) score=std::max(score,b.cache[ids[i]]);
        require(std::isfinite(score),"ordered refinement score");
        hit.score=score;
    });
    for(auto& order:r.orders)
        std::make_heap(order.begin(),order.end(),[](Hit x,Hit y){return y<x;});
    w.refine_us+=elapsed(t);
    r.merge_ranked(Algorithm::Ff32,5000,false,w);
    return w;
}

} // namespace screen::compact::narrow
#endif
