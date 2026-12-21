// Held-out quality, not query latency. Reuse each top-2049 filter ranking
// for nested cuts and expose its boundary ties before applying the final.
#include "../final.hpp"
#include <agent_memory/index/Thq4OrdinalHammingInternal.hpp>

#include <iostream>

namespace screen::compact {
namespace {

struct Source {
    Id n, count;
    Vector queries;
    Bytes fp, half, adc, i8, pq;
    Filter filter;
    Model quant, residual;

    explicit Source(const Json& cfg) :
        n(cfg.at("n")), count(cfg.at("q")),
        filter(cfg.at("books").get<std::string>()),
        quant({}, shape("int8")), residual(cfg.at("books").get<std::string>(), shape("pq")) {
        require(n>=2049 && n<=1000000 && count>0 && count<=2048, "invalid dimensions");
        queries = load<float>(cfg.at("queries").get<std::string>(), count*dim);
        fp = load<Byte>(cfg.at("fp").get<std::string>(), n*fp_bytes);
        i8 = load<Byte>(cfg.at("int8").get<std::string>(), n*i8_bytes);
        pq = load<Byte>(cfg.at("pq").get<std::string>(), n*64);
        adc = load<Byte>(cfg.at("adc").get<std::string>(), n*thq_bytes);
        half.resize(n*2*dim);
        std::array<float,dim> row{};
        for(Id i=0; i<n; ++i) {
            std::memcpy(row.data(), fp.data()+i*fp_bytes, fp_bytes);
            pack_half(row.data(), half.data()+i*2*dim);
        }
    }
};

void emit(std::ostream& out, Id qi, const char* method, Id width, const char* kind,
          Best best, bool tied = false) {
    auto hits = best.finish();
    require(hits.size()==11, "top-10 boundary missing");
    out << qi << ' ' << method << ' ' << width << ' ' << kind << ' ' << tied
        << ' ' << (hits[9].score==hits[10].score);
    for(Id j=0; j<10; ++j) out << ' ' << hits[j].id;
    out << '\n';
}

void evaluate(const Source& s, Id qi, std::ostream& out, std::ostream& ranks) {
    Vector q(s.queries.begin()+qi*dim, s.queries.begin()+(qi+1)*dim);
    Prepared quant(s.quant,q), residual(s.residual,q);
    auto at = [&](Id row) { return s.adc.data()+row*thq_bytes; };
    auto integer = [&](Id row) { return quant.score(s.i8.data()+i8_bytes*row); };
    auto packed = [&](Id row) { return residual.score(s.pq.data()+64*row,at(row)); };
    const auto lut = s.filter.prepare(q);
    const auto query = s.filter.engine.encode(q);
    Best full(11), half(11), i8(11), l1(2049), adc(2049);
    std::vector<std::uint16_t> h;
    std::vector<agent_memory::ByteView> views;
    constexpr Id tile=512;
    float a[tile], b[tile];
    for(Id pos=0; pos<s.n; pos+=tile) {
        const Id size = std::min(tile,s.n-pos);
        fp_batch(s.fp.data()+pos*fp_bytes,size,q.data(),false,a);
        fp_batch(s.half.data()+pos*dim*2,size,q.data(),true,b);
        views.clear();
        for(Id j=0; j<size; ++j) views.push_back({at(pos+j),thq_bytes});
        const auto costs = s.filter.batch(lut,views);
        h.resize(size);
        const auto bytes = size*thq_bytes;
        const auto backend = thq4_ordinal_hamming({query.data(),query.size()},{at(pos),bytes},
                                                  dim,bytes,h);
        require(backend && costs.size()==size,"invalid filter batch");
        for(Id j=0; j<size; ++j) {
            const Id row=pos+j;
            full.offer(a[j],row);
            half.offer(b[j],row);
            i8.offer(integer(row),row);
            adc.offer(-costs[j],row);
            l1.offer(-double(h[j]),row);
        }
    }
    emit(out,qi,"all",0,"fp",full);
    emit(out,qi,"all",0,"half",half);
    emit(out,qi,"all",0,"int8",i8);
    auto cut = [&](const char* method, const Hits& hits) {
        require(hits.size()==2049,"short ranking");
        Best exact(11), reduced(11), final_i8(11), pq(11);
        Id cursor=0;
        for(Id width : {128,512,1024,2048}) {
            for(; cursor<width; ++cursor) {
                const auto row=hits[cursor].id;
                ranks.write(reinterpret_cast<const char*>(&row),sizeof(row));
                exact.offer(fp_score(s.fp.data()+row*fp_bytes,q.data(),false),row);
                reduced.offer(fp_score(s.half.data()+row*dim*2,q.data(),true),row);
                final_i8.offer(integer(row),row);
                pq.offer(packed(row),row);
            }
            const auto tie=hits[width-1].score==hits[width].score;
            emit(out,qi,method,width,"fp",exact,tie);
            emit(out,qi,method,width,"half",reduced,tie);
            emit(out,qi,method,width,"int8",final_i8,tie);
            emit(out,qi,method,width,"pq",pq,tie);
        }
    };
    cut("l1",l1.finish());
    cut("adc",adc.finish());
}

} // namespace

int holdout(int argc, char** argv) {
    require(argc==4, "holdout CONFIG OUTPUT RANKS");
    require(!fs::exists(argv[2]) && !fs::exists(argv[3]) &&
            fs::absolute(argv[2]).lexically_normal()!=fs::absolute(argv[3]).lexically_normal(),
            "need fresh output files");
    Source data(Json::parse(std::ifstream(argv[1])));
    std::ofstream out(argv[2]), ranks(argv[3],std::ios::binary);
    require(out && ranks,"cannot open outputs");
    for(Id i=0; i<data.count; ++i) {
        evaluate(data,i,out,ranks);
        if(i%32==0) std::cerr << "topic " << i << '\n';
    }
    out.close();
    ranks.close();
    require(out && ranks,"write failure");
    return 0;
}
} // namespace screen::compact

int main(int argc, char** argv) try {
    return screen::compact::holdout(argc,argv);
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
