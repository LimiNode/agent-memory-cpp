#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_COMPACT_BLOCKS_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_COMPACT_BLOCKS_HPP_INCLUDED

#include "final.hpp"
#include "../storage.hpp"
#include "../counters.hpp"

// Disposable measurements, not a format. One bitmap per physical group,
// then a contiguous plane per component. No source replica in the DB.
namespace screen::compact {
struct Layout {
    Id n, page;
    Shape first, last;
    bool split;
    Id group[2];
    explicit Layout(const Json& spec)
        : n(spec.at("rows")),page(spec.at("page")),
          first(shape(spec.at("first").get<std::string>())),
          last(shape(spec.at("last").get<std::string>())),
          split(spec.at("split")),group{spec.at("a"),spec.at("b")} {
        require(n>=10 && n<=1000000 && (page==256 || page==4096),"invalid layout");
        require((first.kind==Kind::Adc || first.kind==Kind::Int8 || !pair()) &&
                (!last.residual || first.kind==Kind::Adc) && last.kind!=Kind::Adc &&
                last.kind!=Kind::TqIp && (pair() || !split),"invalid planes");
        require(group[0] && group[1] && group[0]<=256 && group[1]<=256 &&
                (split || group[0]==group[1]),"invalid group");
    }
    bool pair() const { return first.kind!=last.kind; }
    Id slots() const { return 1+split; }
    Id count(Id slot,Id start) const {
        require(slot<slots() && start<n && start%group[slot]==0,"block offset");
        return std::min(n-start,group[slot]);
    }
    Id width(Id slot) const {
        return slot==1 ? last.width : first.width+(!split && pair() ? last.width : 0);
    }
    static Id bitmap(Id count) {return (count+7)/8;}
    Id extent(Id slot, Id start) const {
        const auto size=count(slot,start);
        return bitmap(size)+size*width(slot);
    }
    Id offset(Id slot,Id start) const {
        return bitmap(count(slot,start));
    }
    Id last_offset(Id start) const {
        const auto size=count(split,start);
        return bitmap(size)+(!split && pair() ? first.width*size : 0);
    }
    static bool live(const Byte* block, Id j) {return block[j/8] & (1u<<(j%8));}
    static void set(Byte* block, Id j, bool on) {
        auto& byte=block[j/8];
        const auto mask=1u<<(j%8);
        byte=Byte(on ? (byte|mask) : (byte&~mask));
    }
};

inline std::string name(Id col) {return "col"+std::to_string(col);}

struct Blocks : Layout {
    Store store;
    fs::path file;
    Blocks(const Json& spec,const fs::path& dir,TxMode mode,bool fresh=false)
        : Layout(spec),store(n,group[0],false),file(dir/"data.mdb") {
        require(fresh ? fs::create_directory(dir) : fs::is_regular_file(file),"missing or existing fixture");
        store.expected=spec.dump();
        require(spec.at("identity").get<std::string>().size()==64,"missing binding");
        store.open(dir,page,mode,true,false);
        if(mode==TxMode::WRITABLE) {
            for(Id i=0; i<slots(); ++i)
                store.cols[i]=std::make_unique<Table>(store.conn,name(i));
            store.meta=std::make_unique<Table>(store.conn,"fixture");
        }
    }
    Table& table(Id i) {return *store.cols.at(i);}
    Tx write() {return store.conn->transaction(TxMode::WRITABLE);}
    template<class F>
    void scan(const Pin& pin,Meter& m,Id end,F&& consume) const {
        require(end && end<=n,"scan limits");
        Id pos=0;
        const auto status=pin.table(0).for_each_from_view(bytes(key(0)),m.budget,
            [&](mdbxc::MappedBytes k,mdbxc::MappedBytes v) {
                require(k.size==4 && !std::memcmp(k.data,key(pos/group[0]).data(),4) &&
                        v.size==extent(0,pos),"broken scan block");
                ++m.records;
                m.bytes+=v.size+k.size;
                const auto take=std::min(end-pos,group[0]);
                consume(pos,v.data,v.data+offset(0,pos),take);
                pos+=take;
                return pos<end;
            },pin.tx);
        require(status==mdbxc::ReadStatus::Stopped && pos==end,"short scan");
    }
    // Consecutive IDs sharing a block cause one MDBX visit. The caller
    // controls order and accounts for any sorting in the timed interval.
    template<class F>
    void read(const Pin& pin,Meter& m,Id slot,const Ids& rows,F&& consume) const {
        const auto pack=group[slot];
        std::size_t j=0;
        while(j<rows.size()) {
            const Id block=rows[j]/pack;
            const auto start=block*pack;
            require(store.point(slot,key(block),m,pin,[&](const Byte* v,std::size_t length) {
                require(length==extent(slot,start),"malformed block");
                do {
                    require(rows[j]<n,"foreign ordinal");
                    consume(j,v,start,rows[j]-start);
                    ++j;
                } while(j<rows.size() && rows[j]/pack==block);
            }),"missing block");
        }
    }

    Json info() const {
        auto tx=store.conn->transaction(TxMode::READ_ONLY);
        Json result={{"file",fs::file_size(file)},{"txn",tx.snapshot_id()}};
        require(store.conn->named_table_count(tx)==slots()+1,"unexpected DBI");
        std::uint64_t total=0;
        for(Id i=0; i<=slots(); ++i) {
            const auto id=i==slots() ? "fixture" : name(i);
            auto t=store.conn->inspect_table(id,tx,mdbxc::TableKeyOrder::Bytewise);
            const auto expected=i==slots() ? 1 : (n+group[i]-1)/group[i];
            require(t.status==mdbxc::TableStatus::FlagsMatch && t.entries==expected &&
                    t.last_modification,"wrong stats");
            total+=t.branch_pages+t.leaf_pages+t.overflow_pages;
            result[id]={{"entries",t.entries},{"branch",t.branch_pages},{"leaf",t.leaf_pages},
                        {"overflow",t.overflow_pages},{"modified",t.last_modification}};
        }
        result["active"]=total*page;
        return result;
    }
};
} // namespace screen::compact
#endif
