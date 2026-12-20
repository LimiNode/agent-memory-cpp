// Standalone source and workspace timing fixture. No cross-database snapshot.
#include "blocks.hpp"
#include <iostream>

namespace screen::compact {
namespace {
constexpr Id sources=3, local_limit=256;
enum ModeId { ExactAll, Mixed, Heterogeneous };

struct Shard {
    Id slot;
    Ids members;
    Store db;
    Router route;
    Model scorer;

    Shard(Id i,const Json& item,const fs::path& books,bool build)
        : slot(i),members(item.at("members").get<Ids>()),
          db(Id(members.size()),21,false),
          scorer(books,shape(i==0 ? "int8" : i==1 ? "pq" : "fp")) {
        require(db.n>=local_limit && db.n<=3633 && members.back()<3633 &&
                std::adjacent_find(members.begin(),members.end(),std::greater_equal<Id>())==members.end(),
                "invalid shard");
        db.expected=item.at("envelope").get<std::string>();
        const fs::path path=item.at("path").get<std::string>();
        require(build ? fs::create_directory(path) : fs::is_regular_file(path/"data.mdb"),
                "missing or pre-existing shard");
        db.open(path,4096,build ? TxMode::WRITABLE : TxMode::READ_ONLY,true,false);
        if(!build && slot!=2) route.read(item,db.n,true,false,false);
    }

    // Common FP32 and INT8 are paid-for alternative controls in this
    // benchmark only. They are NOT required of a compact product shard.
    void create(const Json& inputs) {
        auto column=[&](Column col,const Bytes& data,Id width,Id group) {
            db.cols[col]=std::make_unique<Table>(db.conn,name(col));
            require(data.size()==std::size_t(width)*3633,"wrong materialization");
            auto tx=db.conn->transaction(TxMode::WRITABLE);
            for(Id i=0; i<db.n; i+=group) {
                std::string bytes;
                for(Id j=i; j<std::min(db.n,i+group); ++j)
                    bytes.append(str(data.data()+members[j]*width,width));
                require(db.cols[col]->insert(key(i/group),bytes,tx),"nonempty shard");
            }
            tx.commit();
        };
        column(Fp,load<Byte>(inputs.at("fp").get<std::string>(),3633*fp_bytes),fp_bytes,db.block[Fp]);
        column(I8,load<Byte>(inputs.at("int8").get<std::string>(),3633*i8_bytes),i8_bytes,db.block[I8]);
        if(slot==1) {
            const auto base=load<Byte>(inputs.at("adc").get<std::string>(),3633*96);
            const auto side=load<Byte>(inputs.at("pq").get<std::string>(),3633*64);
            Bytes native;
            for(Id i=0; i<3633; ++i) {
                native.insert(native.end(),base.begin()+96*i,base.begin()+96*(i+1));
                native.insert(native.end(),side.begin()+64*i,side.begin()+64*(i+1));
            }
            column(Thq,native,160,1);
        }
        db.meta=std::make_unique<Table>(db.conn,"fixture");
        auto tx=db.conn->transaction(TxMode::WRITABLE);
        require(db.meta->insert("input",db.expected,tx),"duplicate frontier");
        tx.commit();
    }

    Hits produce(const Vector& q,ModeId mode,Json& receipt) {
        const auto start=Clock::now();
        Best best(local_limit);
        Meter reads;
        Id considered=db.n;
        db.pinned(reads,[&](const Pin* pin) {
            receipt["pin"]=pin->tx.snapshot_id();
            if(mode==ExactAll || slot==2) {
                const bool different=mode==Heterogeneous && slot==2;
                db.scan(Fp,pin,reads,[&](Id pos,const Byte* data,Id size) {
                    if(!different) {
                        float scores[21];
                        fp_batch(data,size,q.data(),false,scores);
                        for(Id i=0; i<size; ++i) best.offer(scores[i],members[pos+i]);
                    } else {
                        // Explicitly incompatible 96-dimensional projection.
                        for(Id i=0; i<size; ++i) {
                            double num=0,xx=0,yy=0;
                            for(Id j=0; j<96; ++j) {
                                double v=number<float>(data+i*fp_bytes+j*4);
                                num+=q[j]*v;
                                xx+=v*v;
                                yy+=double(q[j])*q[j];
                            }
                            best.offer(num/std::sqrt(xx*yy),members[pos+i]);
                        }
                    }
                });
                return;
            }
            considered=slot==0 ? 640 : 384;
            route.route(q,Algorithm::Ivf,256,considered,false);
            auto& ids=route.selected;
            require(ids.size()==considered,"local IVF underfill");
            std::sort(ids.begin(),ids.end());
            Prepared p(scorer,q);
            if(!slot) {
                db.gather(I8,ids,pin,reads,[&](std::size_t j,const Byte* b) {
                    best.offer(p.score(b),members[ids[j]]);
                });
            } else {
                for(auto id:ids) {
                    require(db.point(Thq,key(id),reads,*pin,[&](const Byte* b,std::size_t size) {
                        require(size==160,"short PQ row");
                        best.offer(p.score(b+96,b),members[id]);
                    }),"absent PQ row");
                }
            }
        });
        auto hits=best.finish();
        receipt.update({{"us",elapsed(start)},{"rows",considered},{"bytes",reads.bytes},
                        {"records",reads.records}});
        for(const auto& hit:hits) receipt["ranked"].push_back({hit.id,hit.score});
        return hits;
    }
};

using Stores=std::array<std::unique_ptr<Shard>,sources>;
using Union=std::array<Hits,sources>;

struct Candidate {
    Id id,source,row;
    double score;
};
struct Workspace {
    Ids rows[sources],ids;
    Bytes payload;
    double fusion_us=0;

    Workspace(const Stores& db,const Union& ranks,Id depth,Id budget) {
        const auto start=Clock::now();
        std::vector<Candidate> pool;
        pool.reserve(depth*sources);
        for(Id s=0; s<sources; ++s) {
            require(depth<=ranks[s].size(),"local depth");
            const auto& order=db[s]->members;
            for(Id i=0; i<depth; ++i) {
                auto k=ranks[s][i].id;
                auto it=std::lower_bound(order.begin(),order.end(),k);
                require(it!=order.end() && *it==k,"foreign hit");
                pool.push_back({k,s,Id(it-order.begin()),1./(61+i)});
            }
        }
        // Sorted by document ID then source: replicas merge by canonical
        // key. All sources use the frozen revision 1 in the timing fixture.
        std::sort(pool.begin(),pool.end(),[](auto a,auto b) {
            return a.id!=b.id ? a.id<b.id : a.source<b.source;
        });
        Id kept=0;
        for(auto hit:pool) {
            if(kept && pool[kept-1].id==hit.id) pool[kept-1].score+=hit.score;
            else pool[kept++]=hit;
        }
        pool.resize(kept);
        if(kept>budget) {
            std::sort(pool.begin(),pool.end(),[](auto a,auto b) {
                return a.score!=b.score ? a.score>b.score : a.id<b.id;
            });
            pool.resize(budget);
        }
        for(const auto& item:pool) rows[item.source].push_back(item.row);
        for(Id i=0; i<sources; ++i) {
            std::sort(rows[i].begin(),rows[i].end());
            for(auto local:rows[i]) ids.push_back(db[i]->members[local]);
        }
        fusion_us=elapsed(start);
    }

    Json rerank(const Stores& db,const Vector& q,const Model& common,
                const std::array<std::uint64_t,sources>& expected,ModeId mode) {
        require(mode==Mixed,"incompatible common workspace");
        const auto col=common.fmt.kind==Kind::Fp ? Fp : I8;
        Meter m;
        const auto start=Clock::now();
        Id off=0;
        payload.resize(ids.size()*stride[col]);
        for(Id s=0; s<sources; ++s) if(!rows[s].empty()) {
            db[s]->db.pinned(m,[&](const Pin* pin) {
                // A fixed lab input. Each envelope and per-space pin must
                // match its own producer; never compare DB txn IDs across stores.
                require(pin->tx.snapshot_id()==expected[s],"stale source generation");
                db[s]->db.gather(col,rows[s],pin,m,[&](std::size_t,const Byte* b) {
                    std::memcpy(payload.data()+off*stride[col],b,stride[col]);
                    ++off;
                });
            });
        }
        require(off==ids.size(),"short workspace");
        const auto reads=elapsed(start);
        const auto t=Clock::now();
        Best best(10);
        Prepared scorer(common,q);
        for(std::size_t i=0; i<ids.size(); ++i)
            best.offer(scorer.score(payload.data()+i*stride[col]),ids[i]);
        Ids top;
        for(auto r:best.finish()) top.push_back(r.id);
        const auto duration=elapsed(t);
        Bytes().swap(payload);
        return {{"read_us",reads},{"score_us",duration},{"top",top},{"bytes",m.bytes},
                {"records",m.records},{"workspace",ids.size()*stride[col]}};
    }
};

Json process(const Json& cfg) {
    const bool build=cfg.at("build");
    const fs::path books=cfg.at("books").get<std::string>();
    require(build==cfg.contains("input") && cfg.at("shards").size()==sources,"bad federation input");
    Stores db;
    Json report;
    const auto start=Clock::now();
    for(Id s=0; s<sources; ++s) {
        db[s]=std::make_unique<Shard>(s,cfg.at("shards").at(s),books,build);
        if(build) db[s]->create(cfg.at("input"));
    }
    report["open_us"]=elapsed(start);
    if(build) return report;
    auto q=load<float>(cfg.at("queries").get<std::string>(),323*dim);
    Model exact(books,shape("fp")),approx(books,shape("int8"));
    Counters before;
    for(Id i=0; i<323; ++i) {
        Vector query(q.begin()+i*dim,q.begin()+(i+1)*dim);
        Json result;
        for(auto mode:{ExactAll,Mixed,Heterogeneous}) {
            Union ranks;
            std::array<std::uint64_t,sources> pin{};
            for(Id s=0; s<sources; ++s) {
                Json info;
                ranks[s]=db[s]->produce(query,mode,info);
                pin[s]=info.at("pin");
                result[mode==ExactAll ? "exact" : mode==Mixed ? "mixed" : "hetero"].push_back(std::move(info));
            }
            if(mode!=Mixed) continue;
            for(Id depth:{10,16,32,64,128,256}) {
                for(Id budget:{Id(3*depth), Id(64)}) {
                    if(budget==64 && depth<=16) continue;
                    Workspace pool(db,ranks,depth,budget);
                    Json row={{"ids",pool.ids},{"depth",depth},{"limit",budget},{"fusion_us",pool.fusion_us}};
                    row["fp"]=pool.rerank(db,query,exact,pin,mode);
                    row["int8"]=pool.rerank(db,query,approx,pin,mode);
                    result["workspace"].push_back(std::move(row));
                }
            }
        }
        report["queries"].push_back(std::move(result));
    }
    report["process_with_report"]=Counters().delta(before);
    return report;
}
} // namespace
} // namespace screen::compact

int main() try {
    auto output=screen::compact::process(screen::Json::parse(std::cin));
    std::cout << output.dump() << '\n' << std::flush;
    screen::require(bool(std::cout),"receipt write");
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"federation: "<<e.what()<<'\n';
    return 1;
}
