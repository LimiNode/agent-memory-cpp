// Separate process per configuration; do not impute all resident bytes
// of a combined process to one router.
#include "final.hpp"
#include "../counters.hpp"
#include <iostream>
#include <immintrin.h>

namespace screen::compact {

// Preserve scalar per-document accumulation across eight arbitrary
// row addresses. Load a short column tile per row, then transpose
// in registers, not into another resident copy of the FF data.
float gather_max(const Byte* data, const Ids& index, const Id* ids, std::size_t n,
                 const Vector& query) {
    auto best=_mm256_set1_ps(-std::numeric_limits<float>::infinity());
    while (n) {
        const auto count=std::min<std::size_t>(n,8);
        const Byte* row[8];
        alignas(32) float scales[8];
        for (std::size_t j=0; j<8; ++j) {
            const auto compressed=index[ids[j<count ? j : 0]];
            row[j]=data+compressed*i8_bytes;
            scales[j]=number<float>(row[j]+dim);
        }
        const auto scale=_mm256_load_ps(scales);
        auto sum=_mm256_setzero_ps();
        for (unsigned d=0; d<dim; d+=8) {
            const auto read=[&](unsigned i) {
                return _mm_loadl_epi64(reinterpret_cast<const __m128i*>(row[i]+d));
            };
            const auto a=_mm_unpacklo_epi8(read(0),read(1));
            const auto b=_mm_unpacklo_epi8(read(2),read(3));
            const auto c=_mm_unpacklo_epi8(read(4),read(5));
            const auto e=_mm_unpacklo_epi8(read(6),read(7));
            const auto apply=[&](unsigned k,__m128i x) {
                const auto codes=_mm256_cvtepi32_ps(_mm256_cvtepi8_epi32(x));
                sum=_mm256_add_ps(sum,_mm256_mul_ps(_mm256_mul_ps(codes,scale),
                                                    _mm256_set1_ps(query[d+k])));
            };
            const auto lanes=[&](unsigned k,__m128i l,__m128i h) {
                const auto x=_mm_unpacklo_epi32(l,h), y=_mm_unpackhi_epi32(l,h);
                apply(k,x);
                apply(k+1,_mm_srli_si128(x,8));
                apply(k+2,y);
                apply(k+3,_mm_srli_si128(y,8));
            };
            lanes(0,_mm_unpacklo_epi16(a,b),_mm_unpacklo_epi16(c,e));
            lanes(4,_mm_unpackhi_epi16(a,b),_mm_unpackhi_epi16(c,e));
        }
        best=_mm256_max_ps(best,sum);
        ids+=count;
        n-=count;
    }
    alignas(32) float values[8];
    _mm256_store_ps(values,best);
    return *std::max_element(values,values+8);
}

struct Alternate {
    Bytes rows;
    Ids index;
    bool half = false;
    bool trimmed = false;

    void init(Router& router, const Json& spec, const fs::path& dir, Id width, const std::string& mode) {
        half = mode=="half";
        trimmed = mode=="trim";
        const auto prefix = "u"+std::to_string(width);
        auto n = spec.at("n").get<Id>();
        require(n==1000000 && (width==16 || width==32),"DE-only");
        const auto count=fs::file_size(dir/(prefix+".ids"))/sizeof(Id);
        require(count<=n,"more representatives than documents");
        auto members=load<Id>(dir/(prefix+".ids"),count);
        index.assign(n,invalid_id);
        for (Id i=0; i<count; ++i) {
            require(members[i]<n && index[members[i]]==invalid_id,"duplicate representative");
            index[members[i]]=i;
        }
        rows=load<Byte>(dir/(prefix+(half ? ".half" : ".codes")),count*(half ? 768 : 388));
        if (mode=="tile") {
            for (std::size_t i=0; i<count; ++i)
                for (std::size_t d=0; d<dim; ++d) {
                    auto& x=rows[i*i8_bytes+d];
                    require(x!=255,"invalid representative");
                    x=static_cast<Byte>(int(x)-127);
                }
            router.representative_group=[this](const Id* ids, std::size_t k, const Vector& q) {
                return gather_max(rows.data(),index,ids,k,q);
            };
        }
        router.population=n;
        for (Id i=0; i<3; ++i) {
            auto& stream=router.heads[i];
            const auto& seed=spec.at("seeds").at(i);
            stream.read(seed,n,false,false,false);
            stream.coarse=load<std::int8_t>(seed.at("coarse").get<std::string>(),
                                           (stream.count()+31)/32*32*dim);
            stream.scales=load<float>(seed.at("scale").get<std::string>(),dim);
            router.orders[i].reserve(stream.count());
            if (trimmed) {
                stream.fine_starts.assign(1,0);
                std::size_t required=0;
                for (Id c=0; c<stream.count(); ++c)
                    required += std::min<std::size_t>(width,stream.extent(c));
                stream.fine.reserve(required*i8_bytes);
            }
            for (Id cell=0; cell<stream.count(); ++cell) {
                const auto used=std::min<std::size_t>(width,stream.extent(cell));
                const auto start=stream.fine.size();
                for (Id j=0; j<used; ++j) {
                    const auto slot=index[stream.ids[stream.offsets[cell]+j]];
                    require(slot!=invalid_id,"incomplete representative set");
                    if (trimmed) {
                        auto begin=rows.begin()+slot*i8_bytes;
                        stream.fine.insert(stream.fine.end(),begin,begin+i8_bytes);
                    }
                }
                if (trimmed) {
                    stream.fine_starts.push_back(stream.fine_starts.back()+Id(used));
                    interleave(stream.fine.data()+start,used);
                }
            }
        }
        if (trimmed) {
            Bytes().swap(rows);
            Ids().swap(index);
        }
    }

    float score(Id id, const Vector& query) const {
        require(id<index.size(),"unexpected representative callback");
        const auto local=index[id];
        require(local!=invalid_id,"not a representative");
        if (half) return fp_score(rows.data()+768*local,query.data(),true);
        const auto* row=rows.data()+388*local;
        const float scale=number<float>(row+dim);
        float sum=0;
        for (std::size_t j=0; j<dim; ++j)
            sum += (int(row[j])-127)*scale*query[j];
        return sum;
    }
};

void memory(const Json& cfg, const fs::path& dir, std::string mode, unsigned width, Id samples,
            const fs::path& dest) {
    require(width==16 || width==32,"bad FF width");
    const auto n=cfg.at("n").get<Id>();
    require(!fs::exists(dest) && n==1000000 && samples && samples<=152,"invalid input");
    const auto q=load<float>(cfg.at("queries").get<std::string>(),152*dim);
    const auto before=Counters();
    Router r;
    Alternate alt;
    auto t=Clock::now();
    if (mode=="shared" || mode=="tile" || mode=="half" || mode=="trim") alt.init(r,cfg,dir,width,mode);
    else {
        require(mode=="ivf" || mode=="ff" || mode=="both" || mode=="bank" || mode=="idle","bad mode");
        r.read(cfg,n,mode=="ivf" || mode=="both",mode=="bank",mode=="both" || mode=="ff");
    }
    const auto load_us=elapsed(t);
    const auto loaded=Counters();
    Json report={{"load_us",load_us},{"before",before.mem.PrivateUsage},{"loaded",loaded.delta(before)},
                 {"mode",mode},{"width",width},{"unique_bytes",alt.rows.size()},
                 {"directory_bytes",alt.index.size()*4},{"ivf",r.ivf.storage()}};
    for (const auto& head : r.heads) report["heads"].push_back(head.storage());
    if (mode!="idle") for (Id i=0; i<samples; ++i) {
        const Vector query(q.begin()+i*dim,q.begin()+(i+1)*dim);
        const auto ff=width==16 ? Algorithm::Ff16 : Algorithm::Ff32;
        const auto route=mode=="ivf" ? Algorithm::Ivf : mode=="bank" ? Algorithm::Bank8 : ff;
        r.representative=[&](Id id){return alt.score(id,query);};
        t=Clock::now();
        auto work=r.route(query,route,mode=="bank" ? 65536 : 8192,5000,false);
        const auto micros=elapsed(t);
        require(r.selected.size()==5000,"short route");

        if (!i) report["first_memory"]=Counters().delta(before);
        report["calls"].push_back({{"us",micros},{"refine_us",work.refine_us},
            {"coarse",work.coarse},{"fine",work.fine},{"probes",work.probes},{"entries",work.entries},
            {"ids",r.selected}});
    }
    report["after"]=Counters().delta(before);
    std::ofstream out(dest);
    out << report.dump() << '\n';
    out.close();
    require(bool(out),"receipt");
}
} // namespace screen::compact

int main(int argc, char** argv) try {
    screen::require(argc==7,"routes DE_CONFIG UNIQUE_DIR MODE WIDTH SAMPLES NEW_JSON");
    screen::compact::memory(screen::Json::parse(std::ifstream(argv[1])),argv[2],argv[3],
                            std::stoul(argv[4]),std::stoul(argv[5]),argv[6]);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
