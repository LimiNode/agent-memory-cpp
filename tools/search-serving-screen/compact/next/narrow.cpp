// Compare the same postings and downstream scorer while shrinking the FF bank.
#include "resident.hpp"
#include "step.hpp"
#include <iostream>

namespace screen::compact::narrow {

void build(Bank& b,const Json& cfg, const fs::path& dir, const std::string& mode, Id width) {
    require(cfg.at("n")==population,"wrong population");
    b.mode=mode;
    b.width=width;
    auto& r=b.router;
    if(mode=="ivf" || mode=="native") {
        require(mode=="ivf" ? !width : width==16 || width==32,"bad reference width");
        r.read(cfg,population,mode=="ivf",false,mode=="native");
        return;
    }
    const bool coarse=mode=="coarse", four=mode=="q4" || mode=="memo4" || mode=="order4";
    const bool shared=mode=="reuse" || mode=="memo" || mode=="order";
    const bool step=mode=="step" || mode=="step8";
    require(coarse || mode=="serial" || mode=="q8" || four || shared || step,
            "bad method");
    require(coarse ? !width : width && width<=32 && !(width&(width-1)),"bad prefix");
    r.population=population;
    std::vector<bool> used(population);
    for(Id j=0; j<3; ++j) {
        auto& s=r.heads[j];
        const auto& seed=cfg.at("seeds").at(j);
        s.read(seed,population,false,false,false);
        s.coarse=load<std::int8_t>(seed.at("coarse").get<std::string>(),(s.count()+31)/32*32*dim);
        s.scales=load<float>(seed.at("scale").get<std::string>(),dim);
        Ids().swap(s.fine_starts);
        Ids().swap(s.bank_starts);
        for(Id i=0; i<s.count(); ++i) {
            for(std::size_t k=0; k<std::min<std::size_t>(width,s.extent(i)); ++k) {
                used[s.ids[s.offsets[i]+k]]=true;
                ++b.postings;
            }
        }
    }
    b.unique=std::count(used.begin(),used.end(),true);
    if(coarse || shared) return;
    if(step) {
        require(width==32,"scale witness is FF32");
        b.data=load<Byte>(dir/"step.f32",4*population);
        for(Id i=0;i<population;++i) {
            const auto v=number<float>(b.data.data()+4*i);
            require(used[i] ? v>0 && std::isfinite(v) : v==0,"invalid routing scale");
        }
        return;
    }
    b.index.assign(population,invalid_id);
    const auto stride=four ? bytes4 : i8_bytes;
    b.data.resize(b.unique*stride);
    const auto ids=load<Id>(dir/"u32.ids",991442);
    const auto raw=load<Byte>(dir/"u32.codes",ids.size()*i8_bytes);
    Id next=0;
    for(std::size_t j=0; j<ids.size(); ++j) {
        const auto id=ids[j];
        require(id<population && (!j || ids[j-1]<id),"invalid representative order");
        if(!used[id]) continue;
        b.index[id]=next;
        const auto* src=raw.data()+j*i8_bytes;
        auto* dst=b.data.data()+next++*stride;
        const auto scale=number<float>(src+dim);
        require(scale>0 && std::isfinite(scale),"bad scale");
        if(!four) {
            for(Id i=0; i<dim; ++i) {
                require(src[i]!=255,"invalid INT8 representative");
                dst[i]=static_cast<Byte>(int(src[i])-127);
            }
            std::memcpy(dst+dim,src+dim,4);
        } else {
            auto digit=[](Byte x) {
                require(x!=255,"invalid nibble source");
                return int(std::round((int(x)-127)*7.0/127))+7;
            };
            for(Id i=0; i<dim; i+=16)
                for(Id k=0; k<8; ++k)
                    dst[i/2+k]=static_cast<Byte>(digit(src[i+k]) | digit(src[i+k+8])<<4);
            const float size=scale*(127.0F/7);
            std::memcpy(dst+dim/2,&size,4);
        }
    }
    require(next==b.unique,"missing historical representative");
}

// Test independent of private embeddings. Padded lanes must not write
// past the selection. Adjacent columns carry different physical scales.
void step_check() {
    constexpr Id n=67;
    Bytes docs(n*i8_bytes);
    Bank b;
    b.cache.resize(n);
    b.data.resize(n*4);
    Vector q(dim);
    for(Id i=0;i<n;++i) {
        const float scale=(i+1)*0.000317F;
        std::memcpy(b.data.data()+4*i,&scale,4);
        for(Id j=0;j<dim;++j)
            docs[i*i8_bytes+j]=static_cast<Byte>(int((i*3+j*178+i*j)%255)-127);
    }
    for(Id t=0;t<32;++t) {
        for(Id j=0;j<dim;++j) q[j]=(int((t*37+j*163)%509)-254)*0.001219F;
        std::array<Id,8> ids{};
        for(Id k=0;k<8;++k) ids[k]=(t*7+19*k)%n;
        for(Id used=1;used<=8;++used) {
            std::fill(b.cache.begin(),b.cache.end(),-9999.0F);
            Vector scalar=b.cache;
            for(Id i=0;i<used;++i) {
                const Id id=ids[i];
                const auto scale=number<float>(b.data.data()+id*4);
                float dot=0;
                for(Id j=0;j<dim;++j) {
                    const int u=docs[id*i8_bytes+j];
                    dot+=(u<128 ? u : u-256)*scale*q[j];
                }
                scalar[id]=dot;
            }
            step_batch(b,q,docs.data(),ids,used);
            require(!std::memcmp(b.cache.data(),scalar.data(),n*4),"step reduction changed");
        }
    }
}

// Optional transient guest fixture. All lengths are private to the same
// build and checked before any reserve or read in the guest.
void save(const Bank& b,const fs::path& path) {
    require(!fs::exists(path),"existing guest fixture");
    std::ofstream out(path,std::ios::binary);
    auto write=[&](auto& v) {
        const auto n=static_cast<Id>(v.size());
        out.write(reinterpret_cast<const char*>(&n),4);
        if(n) out.write(reinterpret_cast<const char*>(v.data()),n*sizeof(v[0]));
    };
    auto stream=[&](const Stream& s) {
        write(s.offsets);
        write(s.ids);
        write(s.means);
        write(s.coarse);
        write(s.scales);
    };
    stream(b.router.ivf);
    for(auto& h:b.router.heads) stream(h);
    write(b.index);
    write(b.data);
    const auto padding=(512-static_cast<std::size_t>(out.tellp())%512)%512;
    out.write(std::string(padding,'\0').data(),padding);
    out.close();
    require(bool(out),"guest export");
}

void sample(const Json& cfg,const fs::path& dir, const std::string& method,
            Id width, Id count,const fs::path& file,const fs::path& guest) {
    require(!fs::exists(file) && count>0 && count<=cfg.at("q").get<Id>() &&
            cfg.at("q").get<Id>()<=2048,"invalid sample");
    auto start=Clock::now();
    Bank b;
    const bool fp=method=="fp",l1=method=="l1",direct=fp || method=="int8";
    const bool lists=method=="lists";
    const bool baseline=l1 || direct || lists;
    std::optional<Adc> model;
    Bytes base;
    if(baseline) {
        require(guest.empty() && cfg.at("n")==population &&
                (lists ? width>=2048 && width<=population :
                 (l1 ? width>=10 && width<=2048 : width==0)),"bad baseline");
        if(lists) build(b,cfg,dir,"ivf",0);
        if(l1 || lists) model.emplace(load<Adc::Thresholds>(fs::path(cfg.at("books").get<std::string>())/
                                                    "thresholds",dim));
    } else build(b,cfg,dir,method,width);
    Json report={{"load_or_convert_us",elapsed(start)},{"method",method},{"width",width},
                 {"bytes",b.active()+(model ? 4608 : 0)},{"unique",b.unique},{"postings",b.postings}};
    if(!guest.empty()) {
        require(method=="ivf" || method=="q4" || method=="q8" || method=="coarse" || method=="step",
                "cannot export this method");
        save(b,guest);
    }
    const auto queries=load<float>(cfg.at("queries").get<std::string>(),cfg.at("q").get<Id>()*dim);
    start=Clock::now();
    const auto rows=load<Byte>(cfg.at(fp ? "fp" : "int8").get<std::string>(),
                               population*(fp ? fp_bytes : i8_bytes));
    if(l1) base=load<Byte>(cfg.at("adc").get<std::string>(),population*thq_bytes);
    if(lists) base=load<Byte>(dir/"lists.u8",population*thq_bytes);
    report["columns_us"]=elapsed(start);
    report["columns_bytes"]=rows.size()+base.size();
    for(Id i=0; i<count; ++i) {
        const Vector q(queries.begin()+i*dim,queries.begin()+(i+1)*dim);
        if(baseline) {
            double route_us=0;
            Ids ans;
            start=Clock::now();
            if(l1 || lists) {
                b.router.selected=lists ? list_scan(b,base.data(),q,*model,width,2048)
                                        : compact_scan(base.data(),q,*model,width);
                route_us=elapsed(start);
                ans=finish(b.router.selected,rows.data(),q,lists ? 2048 : width);
            } else ans=scan(rows.data(),q,!fp);
            const auto time=elapsed(start);
            report["calls"].push_back({{"q",i},{"depth",0},{"route_us",route_us},
                {"total_us",time},{"top",ans},{"set",checksum(b.router.selected)}});
            if(lists && i<4) {
                Ids selected;
                auto rerun=list_scan(b,base.data(),q,*model,width,2048,&selected);
                std::sort(rerun.begin(),rerun.end());
                require(rerun==b.router.selected,"unstable shortlist");
                b.router.route(q,Algorithm::Ivf,65536,width,false);
                require(b.router.selected==selected,"different ordered IVF population");
            }
            continue;
        }
        for(Id a:{8192,16384}) {
            if(method=="ivf" && a>8192) break;
            start=Clock::now();
            Work work=(method=="order" || method=="order4" || method=="step" || method=="step8")
                    ? ordered(b,q,a,rows.data()) : b.run(q,a,rows.data());
            auto route_us=elapsed(start);
            auto ans=finish(b.router.selected,rows.data(),q);
            auto time=elapsed(start);
            std::uint64_t check=0;
            for(Id id:b.router.selected) check=check*1000003+id;
            report["calls"].push_back({{"q",i},{"depth",method=="ivf"?0:a},
                {"route_us",route_us},{"total_us",time},{"coarse_us",work.coarse_us},
                {"fine_us",work.refine_us},{"fine",work.fine},{"probes",work.probes},
                {"visits",work.entries},{"pool_check",check},{"top",ans},
                {"set",checksum(b.router.selected)},{"evaluated",method=="native" ? work.fine : b.evaluated},
                {"memo_bytes",b.valid.size()*8+b.cache.size()*4}});
        }
    }
    std::ofstream out(file);
    out << report << '\n';
    out.close();
    require(bool(out),"receipt");
}

} // namespace screen::compact::narrow

int main(int argc,char** argv) try {
    using namespace screen;
    if(argc==2 && std::string(argv[1])=="--check-step") {
        compact::narrow::step_check();
        return 0;
    }
    require(argc==7 || argc==8,"narrow CONFIG REPRESENTATIVES METHOD PREFIX QUERIES OUTPUT [EXPORT]");
    compact::narrow::sample(Json::parse(std::ifstream(argv[1])),argv[2],argv[3],std::stoul(argv[4]),
                            std::stoul(argv[5]),argv[6],argc==8 ? argv[7] : "");
    return 0;
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
