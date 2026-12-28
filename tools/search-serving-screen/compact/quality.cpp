// Quality only: originals are loaded *only* for construction of the
// independent teacher and half rows. The serving runner is separate.
#include "final.hpp"

#include <iostream>

namespace screen::compact {
namespace {
struct Column {
    Model model;
    Bytes rows;
    Column(const fs::path& book, Shape s) : model(book,s) {}
    const Byte* at(Id i) const {
        return rows.data()+i*std::size_t(model.fmt.width);
    }
};

struct Frame {
    Id n, count;
    Vector queries;
    std::vector<Column> cols;
    Filter filter;
    Router route;

    explicit Frame(const Json& cfg) :
        n(cfg.at("n")), count(cfg.at("q")),
        filter(cfg.at("books").get<std::string>()) {
        require(n>=10 && n<=1000000 && count>0 && count<=2048,"invalid population");
        queries = load<float>(cfg.at("queries").get<std::string>(),dim*count);
        cols.reserve(shapes.size());
        for (auto s : shapes) {
            cols.emplace_back(cfg.at("books").get<std::string>(),s);
            auto& data = cols.back().rows;
            if (s.kind==Kind::Half) {
                data.resize(std::size_t(n)*s.width);
                for (Id i=0; i<n; ++i) {
                    std::array<float,dim> v;
                    std::memcpy(v.data(),cols[0].at(i),fp_bytes);
                    pack_half(v.data(),data.data()+i*s.width);
                }
            } else if (s.kind==Kind::TqIp) {
                continue; // read an exact prefix of each PQ side, never its norm
            } else {
                data = load<Byte>(cfg.at(s.name).get<std::string>(),std::size_t(n)*s.width);
            }
        }
        route.read(cfg,n,true,false,cfg.contains("seeds"));
        for (const auto& head : route.heads)
            require(!head.count() || !head.fine.empty(),"FP32 representative fallback");
    }

    Vector query(Id i) const {
        return Vector(queries.begin()+i*dim,queries.begin()+(i+1)*dim);
    }
    const Byte* at(Kind k, Id row) const {
        return cols[static_cast<std::size_t>(k==Kind::TqIp ? Kind::Pq : k)].at(row);
    }
};

void emit(std::ostream& out, Id qi, const std::string& tag, Id budget,
          std::string_view kind, const Hits& hits, double micros, Id route_kept, Id adc_kept,
          Id pool, std::size_t probes, std::size_t visits) {
    require(hits.size()>=10,"short Top-10");
    out << qi << ' ' << tag << ' ' << budget << ' ' << kind << ' ' << micros << ' '
        << route_kept << ' ' << adc_kept << ' ' << pool << ' ' << probes << ' ' << visits;
    for (unsigned j=0; j<10; ++j) out << ' ' << hits[j].id;
    out << '\n';
}

Ids order(const Hits& hits) {
    Ids out;
    for (auto h : hits) out.push_back(h.id);
    return out;
}

Id overlap(const Ids& ids, const Ids& teacher) {
    Id count=0;
    for (auto i : teacher) count += std::find(ids.begin(),ids.end(),i)!=ids.end();
    return count;
}

Hits full(const Frame& f, Kind k, const Vector& q, Id limit) {
    const auto& col = f.cols[std::size_t(k)];
    Best best(limit);
    Prepared p(col.model,q);
    for (Id i=0; i<f.n; i+=128) {
        const auto count=std::min<Id>(128,f.n-i);
        if (k==Kind::Int8) {
            for (Id j=0; j<count; ++j) best.offer(p.score(col.at(i+j)),i+j);
        } else {
            float scores[128];
            fp_batch(col.at(i),count,q.data(),k==Kind::Half,scores);
            for (Id j=0; j<count; ++j) best.offer(scores[j],i+j);
        }
    }
    return best.finish();
}

Ids screen_pool(const Frame& f, const Vector& q, const Ids& pool) {
    auto lut=f.filter.prepare(q);
    Best best(std::min<std::size_t>(5000,pool.size()));
    std::vector<agent_memory::ByteView> views;
    views.reserve(512);
    for (std::size_t i=0; i<pool.size(); i+=512) {
        views.clear();
        for (auto j=i; j<std::min(pool.size(),i+512); ++j)
            views.push_back({f.at(Kind::Adc,pool[j]),96});
        const auto values=f.filter.batch(lut,views);
        for (std::size_t j=0; j<values.size(); ++j)
            best.offer(-values[j],pool[i+j]);
    }
    return order(best.finish());
}

// For nested ADC cuts, score each unique row just once. These numbers
// are quality diagnostics, NOT timings of standalone query execution.
void rerank(const Frame& f, const Vector& q, Id qi, const std::string& tag, const Ids& teacher,
            const Ids& candidates, bool direct, const Work& w, Id routed, Id pool,
            std::ostream& out) {
    Ids widths;
    if (direct) widths.push_back(Id(candidates.size()));
    else for (Id width : {32,64,128,256,512,1024,2048,5000})
        if (widths.empty() || widths.back()<candidates.size())
            widths.push_back(std::min<Id>(width,Id(candidates.size())));
    std::vector<Id> kept;
    for (auto width : widths)
        kept.push_back(overlap(Ids(candidates.begin(),candidates.begin()+width),teacher));

    for (const auto& col : f.cols) {
        const auto fmt=col.model.fmt;
        if (fmt.kind==Kind::Adc && direct) continue;
        const auto start=Clock::now();
        Best best(10);
        std::optional<Prepared> scorer;
        if (fmt.kind!=Kind::Adc) scorer.emplace(col.model,q);
        Id cursor=0;
        for (std::size_t i=0; i<widths.size(); ++i) {
            for (; cursor<widths[i]; ++cursor) {
                const auto row=candidates[cursor];
                const auto value=fmt.kind==Kind::Adc ? -double(cursor)
                    : scorer->score(f.at(fmt.kind,row), f.at(Kind::Adc,row));
                best.offer(value,row);
            }
            auto snapshot=best;
            emit(out,qi,tag,direct ? 0 : widths[i],fmt.name,snapshot.finish(),elapsed(start),
                 routed,kept[i],pool,w.probes,w.entries);
        }
    }
}

void full_residual(const Json& cfg, Id count, std::ostream& out) {
    const Id n=cfg.at("n"), total=cfg.at("q");
    require(n && n<=1000000 && total<=2048 && count && count<=total,"wrong extent");
    const auto queries=load<float>(cfg.at("queries").get<std::string>(),dim*total);
    auto ord=load<Byte>(cfg.at("adc").get<std::string>(),n*96);
    for (auto s:shapes) {
        if(!s.residual || s.kind==Kind::TqIp) continue;
        Column col(cfg.at("books").get<std::string>(),s);
        col.rows=load<Byte>(cfg.at(s.name).get<std::string>(),n*s.width);
        for(Id qi=0; qi<count; ++qi) {
            const auto t=Clock::now();
            Vector q(queries.begin()+qi*dim,queries.begin()+(qi+1)*dim);
            Prepared prepared(col.model,q);
            Best best(10);
            for(Id i=0; i<n; ++i)
                best.offer(prepared.score(col.at(i),ord.data()+i*96),i);
            emit(out,qi,"all",0,s.name,best.finish(),elapsed(t),10,10,n,0,0);
        }
        std::cerr << "direct " << s.name << '\n';
    }
}

void sample(Frame& f, Id qi, std::ostream& out) {
    const auto q=f.query(qi);
    auto start=Clock::now();
    const auto teacher_hits=full(f,Kind::Fp,q,10);
    const auto teacher=order(teacher_hits);
    emit(out,qi,"all",0,"fp",teacher_hits,elapsed(start),10,10,f.n,0,0);
    start=Clock::now();
    auto half=full(f,Kind::Half,q,10);
    emit(out,qi,"all",0,"half",half,elapsed(start),10,10,f.n,0,0);
    start=Clock::now();
    auto quant=full(f,Kind::Int8,q,128);
    emit(out,qi,"all",0,"int8",quant,elapsed(start),10,10,f.n,0,0);
    Best exact(10);
    for (auto h : quant)
        exact.offer(fp_score(f.at(Kind::Fp,h.id),q.data(),false),h.id);
    emit(out,qi,"int8",128,"fp",exact.finish(),elapsed(start),10,overlap(order(quant),teacher),f.n,0,0);
    Ids all(f.n);
    std::iota(all.begin(),all.end(),0);
    rerank(f,q,qi,"scan",teacher,screen_pool(f,q,all),false,{},10,f.n,out);

    auto route = [&](Algorithm a, Id depth, Id cap, const std::string& tag) {
        const auto w=f.route.route(q,a,depth,cap,false);
        const auto& pool=f.route.selected;
        require(pool.size()==cap,"unexpected routing underfill");
        const auto kept=overlap(pool,teacher);
        rerank(f,q,qi,tag,teacher,screen_pool(f,q,pool),false,w,kept,cap,out);
        rerank(f,q,qi,tag,teacher,pool,true,w,kept,cap,out);
    };
    if (f.n==1000000) {
        route(Algorithm::Ff32,8192,5000,"ff8192");
        route(Algorithm::Ff32,16384,5000,"ff16384");
        route(Algorithm::Ff16,8192,5000,"ff16");
        route(Algorithm::Ivf,65536,5000,"ivf5k");
        route(Algorithm::Ivf,65536,393216,"ivf393");
    } else {
        route(Algorithm::Ivf,256,1024,"ivf1k");
    }
}
} // namespace

int quality(int argc, char** argv) {
    const bool direct=argc==5 && std::string(argv[4])=="residual";
    require(argc==3 || argc==4 || direct,"quality CONFIG NEW_FILE [COUNT [residual]]");
    require(!fs::exists(argv[2]),"output already exists");
    Json cfg=Json::parse(std::ifstream(argv[1]));
    const auto total=cfg.at("q").get<Id>();
    const auto count=argc>=4 ? std::stoul(argv[3]) : total;
    require(count>0 && count<=total,"query count");
    std::ofstream out(argv[2]);
    require(bool(out),"quality output");
    if(direct) full_residual(cfg,Id(count),out);
    else {
        Frame data(cfg);
        for (Id i=0; i<count; ++i) {
            sample(data,i,out);
            if (!(i%16)) std::cerr << "topic " << i << '\n';
        }
    }
    out.close();
    require(bool(out),"quality write");
    return 0;
}
} // namespace screen::compact

int main(int argc, char** argv) try {
    screen::compact::half_tests();
    if (argc==2 && std::string(argv[1])=="check") {
        std::cout << "63488 finite binary16 patterns, signed zeros, two ties and four rejections\n";
        return 0;
    }
    return screen::compact::quality(argc,argv);
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
