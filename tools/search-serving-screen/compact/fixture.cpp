// Standalone importer and mutation probe for disposable research databases.
#include "blocks.hpp"
#include <atomic>
#include <future>
#include <iostream>

namespace screen::compact {
namespace {
struct Input {
    Shape fmt;
    std::ifstream file;
    Input(const Json& cfg,Shape s) : fmt(s) {
        const auto src=std::string(s.kind==Kind::Half ? "fp" : s.name);
        const auto path=cfg.at(src).get<std::string>();
        const auto len=cfg.at("n").get<Id>();
        require(len && len<=1000000 && fs::file_size(path)==std::size_t(len)*shape(src).width,
                "invalid producer extent");
        file.open(path,std::ios::binary);
        require(bool(file),"unavailable source");
    }
    void copy(char* dst,Id n) {
        if(fmt.kind==Kind::Half) {
            std::array<float,dim> floats;
            for(Id i=0; i<n; ++i) {
                require(bool(file.read(reinterpret_cast<char*>(floats.data()),fp_bytes)),"short fp");
                pack_half(floats.data(),reinterpret_cast<Byte*>(dst+i*fmt.width));
            }
        } else {
            require(bool(file.read(dst,n*fmt.width)),"short payload");
        }
    }
};

void ingest(Blocks& db, const Json& src,Json& report) {
    require(src.at("n").get<Id>()>=db.n,"short population");
    std::size_t blocks=0,logical=0;
    for(Id slot=0; slot<db.slots(); ++slot) {
        Input first(src,slot ? db.last : db.first);
        std::optional<Input> extra;
        if(!db.split && db.pair()) extra.emplace(src,db.last);
        auto pack=db.group[slot];
        Id pos=0;
        while(pos<db.n) {
            auto tx=db.write();
            std::size_t batch=0;
            while(batch<(8u<<20) && pos<db.n) {
                const auto size=db.count(slot,pos);
                std::string row(db.extent(slot,pos),0);
                for(Id i=0; i<size; ++i) Layout::set(reinterpret_cast<Byte*>(row.data()),i,true);
                first.copy(row.data()+db.bitmap(size),size);
                if(extra) extra->copy(row.data()+db.last_offset(pos),size);
                require(db.table(slot).insert(key(pos/pack),row,tx),"duplicate block");
                batch+=4+row.size();
                ++blocks;
                pos+=size;
            }
            logical+=batch;
            tx.commit();
        }
    }
    auto tx=db.write();
    require(db.store.meta->insert("input",db.store.expected,tx),"duplicate marker");
    tx.commit();
    report["blocks"]=blocks;
    report["keys_and_values"]=logical;
    report["bytes_per_document"]=db.first.width+(db.pair() ? db.last.width : 0);
    report["initial"]=db.info();
}

struct Stripe {
    bool live=true;
    std::array<std::string,2> parts;
    bool operator==(const Stripe& b) const {return live==b.live && parts==b.parts;}
};

Stripe get(const Blocks& db,Id id,const Pin& pin,Meter& m) {
    Stripe x;
    for(Id slot=0; slot<db.slots(); ++slot) {
        db.read(pin,m,slot,{id},[&](std::size_t,const Byte* block,Id start,Id j) {
            const auto used=db.live(block,j);
            if(!slot) x.live=used;
            require(x.live==used,"torn deletion");
            if(slot==0) x.parts[0]=str(block+db.offset(slot,start)+j*db.first.width,db.first.width);
            if(db.pair() && slot==Id(db.split))
                x.parts[1]=str(block+db.last_offset(start)+j*db.last.width,db.last.width);
        });
    }
    return x;
}

Stripe snapshot(const Blocks& db,Id id) {
    Meter m;
    Stripe result;
    db.store.pinned(m,[&](const Pin* pin){result=get(db,id,*pin,m);});
    return result;
}

// One ordinary synchronous writer, updating both live masks and planes.
// This measures COW at fixed capacity, not free-list reuse or publication.
std::size_t update(Blocks& db,Id id,const Stripe& value,std::uint64_t& serial) {
    auto tx=db.write();
    serial=tx.snapshot_id();
    std::size_t payload=0;
    for(Id slot=0; slot<db.slots(); ++slot) {
        auto group=db.group[slot];
        const auto start=id-id%group, j=id-start;
        auto k=key(id/group);
        auto block=db.table(slot).find(k,tx).value();
        require(block.size()==db.extent(slot,start),"bad mutation block");
        db.set(reinterpret_cast<Byte*>(block.data()),j,value.live);
        auto store=[&](Id pos,Id width,Id p) {
            if(value.live) {
                require(value.parts[p].size()==width,"source width");
                std::memcpy(block.data()+pos,value.parts[p].data(),width);
            } else std::memset(block.data()+pos,0,width);
        };
        if(!slot) store(db.offset(slot,start)+j*db.first.width,db.first.width,0);
        if(db.pair() && slot==Id(db.split)) store(db.last_offset(start)+j*db.last.width,db.last.width,1);
        db.table(slot).insert_or_assign(k,block,tx);
        payload+=k.size()+block.size();
    }
    tx.commit();
    return payload;
}

void mutate(Blocks& db,Id reps,Json& report) {
    require(reps && reps<=512,"mutation reps");
    report["before"]=db.info();
    std::uint64_t previous=report.at("before").at("txn");
    const std::string options=mdbx_build.options;
    report["options"]=options;
    auto verify=[&](std::uint64_t serial) {
        const auto info=db.info(); // fresh reader, not the concurrent pinned view
        const std::uint64_t after=info.at("txn");
        // On this 64-bit build, there is no intervening writer in the fixture.
        // GC can split a retire list across txn IDs within one physical commit.
        require(serial==previous+1 && after>=serial &&
                (after==serial || options.find("BIGFOOT=1")!=std::string::npos),
                "unexplained transaction change");
        for(Id slot=0; slot<db.slots(); ++slot)
            require(info.at(name(slot)).at("modified")==serial,"unattributed write");
        report["writers"].push_back({serial,after});
        previous=after;
    };
    for(Id i=0; i<reps; ++i) {
        const Id id=i ? (i*7919u)%db.n : db.n-1;
        auto old=snapshot(db,id), alt=snapshot(db,(id+1)%db.n);
        Stripe gone;
        gone.live=false;
        for(Id j=0; j<2; ++j) gone.parts[j]=std::string(old.parts[j].size(),0);
        require(old.live && alt.live && !(old==alt),"need distinct vectors");
        auto event=[&](const char* label,const Stripe& to) {
            const Counters b;
            auto now=Clock::now();
            std::uint64_t serial=0;
            auto written=update(db,id,to,serial);
            auto us=elapsed(now);
            auto data=Counters().delta(b);
            data.update({{"us",us},{"bytes",written},{"id",id},{"size",fs::file_size(db.file)}});
            report[label].push_back(data);
            verify(serial);
            require(snapshot(db,id)==to,"wrong update");
        };
        event("update",alt);
        event("delete",gone);
        event("reinsert",old);
    }

    const Id id=db.n/2;
    const auto old=snapshot(db,id), alt=snapshot(db,id+1), neighbor=snapshot(db,id-1);
    require(!(old==alt),"no distinct concurrent vectors");
    const auto rounds=std::min(reps,Id(12));
    for(Id i=0; i<rounds; ++i) {
        Meter meter;
        db.store.pinned(meter,[&](const Pin* pin) {
            require(get(db,id,*pin,meter)==old,"incorrect before update");
            std::uint64_t serial=0;
            auto f=std::async(std::launch::async,[&] {
                auto start=Clock::now();
                update(db,id,alt,serial);
                auto elapsed_us=elapsed(start);
                verify(serial);
                return elapsed_us;
            });
            auto us=f.get();
            auto start=Clock::now();
            require(get(db,id,*pin,meter)==old && get(db,id-1,*pin,meter)==neighbor,
                    "changed under view");
            report["pinned"].push_back({{"write_us",us},{"reread_us",elapsed(start)}});
        });
        require(snapshot(db,id)==alt,"commit not visible");
        std::uint64_t serial=0;
        update(db,id,old,serial);
        verify(serial);
        require(snapshot(db,id)==old && snapshot(db,id-1)==neighbor,"did not restore");
    }
    report["after"]=db.info();
    require(report.at("writers").size()==3*reps+2*rounds &&
            report.at("after").at("txn")==previous,"txn count");
}
} // namespace
} // namespace screen::compact

int main() try {
    using namespace screen;
    using namespace screen::compact;
    auto args=Json::parse(std::cin);
    auto action=args.at("action").get<std::string>();
    require(action=="create" || action=="mutate","invalid action");
    const auto path=args.at("dir").get<std::string>();
    if(action=="mutate") {
        // Check the existing fixture before any writable open can create a DBI.
        Blocks probe(args.at("spec"),path,TxMode::READ_ONLY);
        Meter meter;
        probe.store.pinned(meter,[](const Pin*){});
        (void)probe.info();
    }
    const auto start=Clock::now();
    Json report;
    {
        Blocks db(args.at("spec"),path,TxMode::WRITABLE,action=="create");
        if(action=="create") ingest(db,args.at("input"),report);
        else mutate(db,args.at("reps"),report);
    }
    report["total_us"]=elapsed(start);
    std::cout << report.dump() << '\n' << std::flush;
    screen::require(bool(std::cout),"receipt write");
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"fixture: "<<e.what()<<'\n';
    return 1;
}
