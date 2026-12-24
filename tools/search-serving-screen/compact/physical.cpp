// Full-touch layout controls and process-local residency. No global cache changes.
#include "blocks.hpp"
#include "mapping.hpp"
#include <immintrin.h>
#include <iostream>
#include <random>

namespace screen::compact {
namespace {
struct Hash {
    __m256i sums=_mm256_setzero_si256();
    std::uint64_t rest=0;
    void add(const Byte* src,std::size_t n) {
        while(n>=32) {
            sums=_mm256_add_epi64(sums,_mm256_loadu_si256(reinterpret_cast<const __m256i*>(src)));
            src+=32;
            n-=32;
        }
        for(std::size_t i=0; i<n; ++i) rest+=(i+1)*src[i];
    }
    std::uint64_t value() const {
        std::uint64_t v[4];
        std::memcpy(v,&sums,32);
        return rest+v[0]+3*v[1]+5*v[2]+7*v[3];
    }
};


Json probe(const Blocks& db,Id reps,const Ids& widths,Disk& drive) {
    require(reps && reps<=512,"invalid reps");
    Json result;
    std::mt19937 rng(358);
    Ids seq(db.n);
    std::iota(seq.begin(),seq.end(),0);
    for(Id i=0; i<reps; ++i) {
        auto timed=[&](const std::string& tag,auto&& call) {
            Meter m;
            Hash hash;
            const auto prior=drive.sample();
            const auto base=Counters();
            const auto start=Clock::now();
            db.store.pinned(m,[&](const Pin* pin) {call(*pin,m,hash);});
            const auto us=elapsed(start);
            auto info=Counters().delta(base);
            const auto after=drive.sample();
            info.update({{"us",us},{"checksum",hash.value()},{"bytes",m.bytes},{"records",m.records},
                         {"drive_read",after[0]-prior[0]},{"drive_ops",after[1]-prior[1]}});
            result[tag].push_back(info);
            return hash.value();
        };
        auto scan=timed("scan",[&](const Pin& pin,Meter& m,Hash& hash) {
            db.scan(pin,m,db.n,[&](Id,const Byte* b,const Byte* data,Id size) {
                for(Id j=0; j<size; ++j) require(db.live(b,j),"unexpected deletion");
                hash.add(data,db.first.width*size);
            });
        });
        require(i==0 || result.at("scan")[0].at("checksum")==scan,"moving scan");
        if(!i) result["post_scan"]=pages(db);
        // Keep the permutation independent of geometry, include sorting
        // inside the grouped measurement. Verify identical selected bytes.
        std::shuffle(seq.begin(),seq.end(),rng);
        for(Id width : widths) {
            require(width && width<=db.n,"invalid sample");
            Ids sample(seq.begin(),seq.begin()+width);
            auto retrieve=[&](bool sorted) {
                return timed((sorted ? "group" : "random")+std::to_string(width),
                    [&](const Pin& pin,Meter& m,Hash& hash) {
                        auto ids=sample;
                        if(sorted) std::sort(ids.begin(),ids.end());
                        for(Id s=0; s<db.slots(); ++s)
                            db.read(pin,m,s,ids,[&](std::size_t,const Byte* data,Id start,Id j) {
                                require(db.live(data,j),"missing sampled row");
                                if(!s) hash.add(data+db.offset(s,start)+j*db.first.width,db.first.width);
                                if(db.pair() && s==Id(db.split))
                                    hash.add(data+db.last_offset(start)+j*db.last.width,db.last.width);
                            });
                    });
            };
            auto a=retrieve((i&1)!=0);
            auto b=retrieve((i&1)==0);
            require(a==b,"gather checksum");
        }
    }
    result["post_gather"]=pages(db);
    return result;
}
} // namespace
} // namespace screen::compact

int main() try {
    using namespace screen;
    using namespace screen::compact;
    auto args=Json::parse(std::cin);
    require(!args.contains("input"),"no source on read path");
    limit_ws(args.value("limit",0u));
    Disk drive(args.value("disk",std::string{}));
    auto t=Clock::now();
    Blocks db(args.at("spec"),args.at("dir").get<std::string>(),TxMode::READ_ONLY);
    Json report={{"open_us",elapsed(t)}};
    report["initial"]=db.info();
    report["before"]=pages(db);
    report["runs"]=probe(db,args.at("reps"),args.at("widths").get<Ids>(),drive);
    require(report.at("initial")==db.info(),"read advanced snapshot");
    std::cout << report.dump() << '\n' << std::flush;
    screen::require(bool(std::cout),"receipt write");
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"physical: "<<e.what()<<'\n';
    return 1;
}
