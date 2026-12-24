#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_COMPACT_NEXT_RESIDENT_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_COMPACT_NEXT_RESIDENT_HPP_INCLUDED

#include "narrow.hpp"
#include <agent_memory/index/Thq4OrdinalHammingInternal.hpp>

namespace screen::compact::narrow {

inline Ids scan(const Byte* column,const Vector& q,bool integer) {
    Best best(10);
    const auto inv=1/std::sqrt(fp_score(reinterpret_cast<const Byte*>(q.data()),q.data(),false));
    float values[256];
    for(Id i=0; i<population; i+=256) {
        auto n=std::min<Id>(256,population-i);
        if(integer) {
            for(Id j=0; j<n; ++j) values[j]=dot8(column+i8_bytes*(i+j),q)*inv;
        } else fp_batch(column+fp_bytes*i,n,q.data(),false,values);
        for(Id j=0; j<n; ++j) best.offer(values[j],i+j);
    }
    Ids ans;
    for(auto hit:best.finish()) ans.push_back(hit.id);
    return ans;
}

inline Ids compact_scan(const Byte* column,const Vector& q,const Adc& adc,Id width) {
    auto query=adc.encode(q);
    std::vector<std::uint16_t> scores;
    Best best(width);
    for(Id i=0; i<population; i+=1024) {
        const auto n=std::min<Id>(1024,population-i);
        scores.resize(n);
        const auto bytes=n*thq_bytes;
        require(thq4_ordinal_hamming({query.data(),query.size()},{column+i*thq_bytes,bytes},
                                      dim,bytes,scores)==Thq4HammingBackend::Avx2,"non-AVX2");
        for(Id j=0; j<n; ++j) best.offer(-double(scores[j]),i+j);
    }
    Ids ids;
    for(auto hit:best.finish()) ids.push_back(hit.id);
    return ids;
}


// Follow-up, not part of the frozen FF comparison: one THQ column ordered
// by the frozen IVF permutation. The final INT8 column stays in document
// order. Choose a bounded prefix *before* sorting its ranges by address.
inline Ids list_scan(Bank& b,const Byte* ivf_rows,const Vector& q,const Adc& adc,
                     Id budget,Id width,Ids* control=nullptr) {
    auto& r=b.router;
    const auto& s=r.ivf;
    require(width>=10 && width<=2048 && width<=budget && budget<=population &&
            s.count()==2048 && s.ids.size()==population, "bad IVF profile");
    Work work;
    auto& list=r.orders[0];
    r.rank_seed(q,Algorithm::Ivf,2048,true,s,list,work);
    auto query=adc.encode(q);
    std::vector<std::pair<Id,Id>> blocks;
    Id todo=budget;
    for(const auto& hit:list) {
        const Id start=s.offsets[hit.id];
        const Id rows=std::min(todo,s.offsets[hit.id+1]-start);
        if(!rows) continue;
        blocks.emplace_back(start,rows);
        if(control) control->insert(control->end(),s.ids.begin()+start,s.ids.begin()+start+rows);
        todo-=rows;
        if(!todo) break;
    }
    require(!todo,"IVF underfill");
    std::sort(blocks.begin(),blocks.end());
    Best best(width);
    std::vector<std::uint16_t> scores;
    scores.reserve(1024);
    for(const auto& block:blocks) {
        Id offset=block.first;
        const Id end=offset+block.second;
        while(offset<end) {
            const auto used=std::min<Id>(1024,end-offset);
            const auto bytes=used*thq_bytes;
            scores.resize(used);
            require(thq4_ordinal_hamming({query.data(),query.size()},{ivf_rows+offset*thq_bytes,bytes},
                    dim,bytes,scores)==Thq4HammingBackend::Avx2,"non-AVX2 list filter");
            for(Id i=0;i<used;++i) best.offer(-double(scores[i]),s.ids[offset+i]);
            offset+=used;
        }
    }
    Ids selected;
    for(auto h:best.finish()) selected.push_back(h.id);
    return selected;
}

} // namespace screen::compact::narrow
#endif
