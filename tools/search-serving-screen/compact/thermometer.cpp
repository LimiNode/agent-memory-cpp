// Reuse the library's packed Hamming and #817's interval implementation.
// THQ3 ADC uses a separate research LUT. No reuse across encoding identities.
#include "final.hpp"
#include <agent_memory/index/BinarySignature.hpp>
#include <iostream>

namespace screen::compact {
namespace {
using Word=std::uint64_t;
struct Document {
    Word thermometer[18]{};
    Byte ordinal[96]{};
};

struct Geometry {
    Id levels,words;
    Vector cuts;
    Geometry(Id l,const fs::path& path)
        : levels(l),words(dim*(l-1)/64),cuts(load<float>(path,dim*(l-1))) {
        require(l==3 || l==4,"unknown geometry");
        for(Id j=0; j<dim; ++j) for(Id i=0; i<levels-1; ++i) {
            const auto idx=(levels-1)*j+i;
            require(std::isfinite(cuts[idx]) && (!i || cuts[idx]>cuts[idx-1]),"bad threshold");
        }
    }

    Document encode(const float* row) const {
        Document result;
        for(Id j=0; j<dim; ++j) {
            Id ordinal=0;
            for(Id i=0; i<levels-1; ++i) {
                const auto bit=(levels-1)*j+i;
                if(row[j]>cuts[bit]) {
                    ++ordinal;
                    result.thermometer[bit/64]|=Word(1)<<(bit%64);
                }
            }
            result.ordinal[j/4]|=Byte(ordinal<<(2*(j%4)));
        }
        return result;
    }

    // One finite entry per valid encoded byte. Reject level 3 in THQ3.
    Vector lut(const float* q) const {
        Vector costs(96*256);
        for(Id b=0;b<96;++b) for(Id value=0;value<256;++value) {
            float sum=0;
            for(Id j=0;j<4;++j) {
                const auto d=b*4+j;
                const auto code=(value>>(2*j))&3;
                if(code>=levels) {sum=std::numeric_limits<float>::infinity();break;}
                const auto* t=cuts.data()+d*(levels-1);
                float diff=0;
                if(code && q[d]<t[code-1]) diff=t[code-1]-q[d];
                if(code+1<levels && q[d]>t[code]) diff=q[d]-t[code];
                sum+=diff*diff;
            }
            costs[b*256+value]=sum;
        }
        return costs;
    }
};

float distance(const Vector& table,const Byte* src) {
    float sums[4]{};
    for(Id j=0; j<96; ++j) sums[j%4]+=table[256*j+src[j]];
    return (sums[0]+sums[1])+(sums[2]+sums[3]);
}

Id manhattan(const Byte* a,const Byte* b) {
    Id total=0;
    for(Id j=0; j<dim; ++j)
        total+=std::abs(int(thq4_packed_level(a,j))-int(thq4_packed_level(b,j)));
    return total;
}

Json emit(Best& top, double us) {
    Json js={{"us",us}};
    for(auto h:top.finish()) js["ids"].push_back(h.id);
    return js;
}

// Independent, untimed oracle for the INT8-only follow-up. Materialize
// genuine thermometer bits, never apply XOR to ordinal symbols. Save a
// bounded ranking for each complete population and the 128-row prefixes
// used by the earlier, directly accessible range control.
Json ladder(const agent_memory::HammingDistanceComputer& hamming,
            const Geometry& geo, const Document& query,
            const std::vector<Word>& packed, Id n, Id topic) {
    constexpr Id tile=512;
    std::array<std::size_t,tile> d{};
    Ids cuts;
    if(topic<32 && n==1000000)
        cuts={100,300,500,1000,1250,2000,5000,7500,10000,12500,15000,17500,
              20000,25000,50000,100000,250000,500000,750000};
    cuts.push_back(n);
    Best best(std::min(n,Id(5000)));
    Id start=0;
    Json result;
    for(Id end:cuts) {
        while(start<end) {
            const auto used=std::min(end-start,tile);
            hamming.compute_distances(query.thermometer,packed.data()+start*geo.words,used,d.data());
            for(Id i=0;i<used;++i) best.offer(-double(d[i]),start+i);
            start+=used;
        }
        Best snapshot=best;
        auto& hits=snapshot.finish();
        Ids ranking;
        for(auto hit:hits) {
            ranking.push_back(hit.id);
            if(end<n && ranking.size()==128) break;
        }
        result[std::to_string(end)]=std::move(ranking);
    }
    return result;
}

Json explore(const Json& cfg,Id levels,const fs::path& cuts,bool wide=false) {
    const auto n=cfg.at("n").get<Id>();
    const auto count=cfg.at("q").get<Id>();
    require(n>=128 && n<=1000000 && count<=2048,"invalid population");
    const auto q=load<float>(cfg.at("queries").get<std::string>(),dim*count);
    Geometry geo(levels,cuts);
    std::vector<Word> packed(std::size_t(n)*geo.words);
    Bytes ord(std::size_t(n)*96);
    std::ifstream in(cfg.at("fp").get<std::string>(),std::ios::binary);
    auto t=Clock::now();
    for(Id i=0; i<n; ++i) {
        float v[dim];
        require(bool(in.read(reinterpret_cast<char*>(v),sizeof(v))),"short training row");
        auto doc=geo.encode(v);
        std::copy_n(doc.thermometer,geo.words,packed.data()+i*geo.words);
        std::memcpy(ord.data()+i*96,doc.ordinal,96);
    }
    const auto build=elapsed(t);
    in.close();
    agent_memory::HammingDistanceComputer hamming(geo.words);
    std::optional<Filter> canonical;
    if(levels==4) {
        require(load<Byte>(cfg.at("adc").get<std::string>(),n*96)==ord,"unexpected canonical bytes");
        canonical.emplace(cfg.at("books").get<std::string>());
    }
    Json r={{"build_us",build},{"thermometer_width",geo.words*8},{"ordinal_width",96},
            {"kernel",std::string(agent_memory::hamming_distance_backend_name(hamming.backend()))}};
    constexpr Id tile=512;
    std::array<std::size_t,tile> d{};
    for(Id qi=0; qi<count; ++qi) {
        Vector query(q.begin()+dim*qi,q.begin()+dim*(qi+1));
        Json report;
        t=Clock::now();
        Best first(128);
        const auto code=geo.encode(query.data());
        if(wide) {
            r["queries"].push_back(ladder(hamming,geo,code,packed,n,qi));
            continue;
        }
        for(Id i=0; i<n; i+=tile) {
            const auto used=std::min(n-i,tile);
            hamming.compute_distances(code.thermometer,packed.data()+i*geo.words,used,d.data());
            for(Id j=0; j<used; ++j) first.offer(-double(d[j]),i+j);
        }
        report["hamming"]=emit(first,elapsed(t));
        t=Clock::now();
        Best second(128);
        auto lut=geo.lut(query.data());
        for(Id i=0; i<n; ++i)
            second.offer(-distance(lut,ord.data()+i*96),i);
        report["adc"]=emit(second,elapsed(t));
        // Scalar, ordered-level checks; timings above exclude validation.
        std::vector<agent_memory::ByteView> sample;
        std::size_t wrong=0;
        for(Id j=0; j<tile; ++j) {
            const Id i=(qi*119+787*j)%n;
            const Byte* row=ord.data()+i*96;
            const auto v=manhattan(row,code.ordinal);
            require(hamming.distance_words(code.thermometer,packed.data()+i*geo.words)==v,
                    "invalid thermometer");
            std::array<Word,12> a,b;
            std::memcpy(a.data(),row,96);
            std::memcpy(b.data(),code.ordinal,96);
            wrong+=agent_memory::HammingDistanceComputer(12).distance_words(a.data(),b.data())!=v;
            sample.push_back({row,96});
        }
        report["invalid_xor"]=wrong;
        if(canonical) {
            auto values=canonical->batch(canonical->prepare(query),sample);
            for(Id i=0; i<tile; ++i)
                require(values.at(i)==distance(lut,ord.data()+96*((qi*119+787*i)%n)),"different #817 ADC");
        }
        r["queries"].push_back(std::move(report));
    }
    return r;
}
} // namespace
} // namespace screen::compact

int main(int argc,char** argv) try {
    using namespace screen;
    require(argc==4 && !fs::exists(argv[3]),"thermometer CONFIG THREE_CUTS NEW_RECEIPT");
    auto cfg=Json::parse(std::ifstream(argv[1]));
    Json report;
    const bool wide=std::string(argv[2])=="--wide";
    if(!wide) report["3"]=compact::explore(cfg,3,argv[2]);
    report["4"]=compact::explore(cfg,4,fs::path(cfg.at("books").get<std::string>())/"thresholds",wide);
    std::ofstream out(argv[3]);
    out<<report.dump()<<'\n';
    out.close();
    require(bool(out),"receipt");
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
