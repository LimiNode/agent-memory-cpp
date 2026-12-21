// Actual pinned serving, one isolated router per process. No document file,
// encoder, fallback or database population operation on this path.
#include "mapping.hpp"
#ifdef SCREEN_QUALIFY_PACKED_ORDINAL
#include <agent_memory/index/Thq4OrdinalHammingInternal.hpp>
#endif
#include "../gather.hpp"
#include <immintrin.h>
#include <iostream>

namespace screen::compact {
namespace {
struct Route {
    Algorithm algo;
    Id depth,cap;
};
Route route_spec(const std::string& tag,Id n) {
    if(tag=="none") return {Algorithm::None,0,0};
    if(tag=="ivf5k") return {Algorithm::Ivf,65536,5000};
    if(tag=="ivf393") return {Algorithm::Ivf,65536,393216};
    if(tag=="ivf39" || tag=="ivf125") require(n>=5000 && n<=1000000,"prefix size");
    if(tag=="ivf39") return {Algorithm::Ivf,65536,Id(std::uint64_t(n)*393216/1000000)};
    if(tag=="ivf125") return {Algorithm::Ivf,65536,n/8};
    if(tag=="ivf1k") return {Algorithm::Ivf,256,1024};
    if(tag=="ff16") return {Algorithm::Ff16,8192,5000};
    if(tag=="ff8192") return {Algorithm::Ff32,8192,5000};
    if(tag=="ff16384") return {Algorithm::Ff32,16384,5000};
    throw std::invalid_argument("unsupported route");
}
struct Query {
    Id eligible,limit;
    bool sweep, stage, ordinal_l1, trace;
};

// For ordered levels a and b, exactly |a-b| thresholds disagree.
// This computes thermometer Hamming without storing the thermometer.
// Neither raw ordinal XOR nor interval ADC has this interpretation.
struct OrderedLevels {
    __m256i query[3][4];

    template<int Shift>
    static __m256i plane(__m256i packed) {
        return _mm256_and_si256(_mm256_srli_epi16(packed,Shift),_mm256_set1_epi8(3));
    }

    explicit OrderedLevels(const Bytes& codes) {
        require(codes.size()==96,"ordinal query width");
        for(unsigned j=0; j<3; ++j) {
            const auto v=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(codes.data()+32*j));
            query[j][0]=plane<0>(v);
            query[j][1]=plane<2>(v);
            query[j][2]=plane<4>(v);
            query[j][3]=plane<6>(v);
        }
    }

    Id distance(const Byte* row) const {
        auto total=_mm256_setzero_si256();
        for(unsigned j=0; j<3; ++j) {
            const auto v=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(row+32*j));
            const auto low=_mm256_add_epi64(_mm256_sad_epu8(query[j][0],plane<0>(v)),
                                            _mm256_sad_epu8(query[j][1],plane<2>(v)));
            const auto high=_mm256_add_epi64(_mm256_sad_epu8(query[j][2],plane<4>(v)),
                                             _mm256_sad_epu8(query[j][3],plane<6>(v)));
            total=_mm256_add_epi64(total,_mm256_add_epi64(low,high));
        }
        // 384 symbols * 3 disagreeing thresholds fits even in 16 bits.
        auto half=_mm_add_epi64(_mm256_castsi256_si128(total),_mm256_extracti128_si256(total,1));
        return Id(_mm_cvtsi128_si32(_mm_add_epi64(half,_mm_srli_si128(half,8))));
    }
};

struct Result {
    Ids top, shortlist_trace;
    Work route;
    Meter access;
    double prep=0, routing=0, filter=0, score=0, total=0;
    std::size_t lut=0, intermediate=0, records=0, base_bytes=0;
    std::size_t tiles=0, tile_bytes=0;
};

struct Pipeline {
    const Blocks& db;
    const Route method;
    Router r;
    Model final;
    std::optional<Model> quant;
    std::optional<Filter> adc;

    Pipeline(const Blocks& b,const Route& a,const Json& inputs,const fs::path& dir,bool filter)
        : db(b),method(a),final(dir,b.last) {
        const bool ivf=a.algo==Algorithm::Ivf;
        const bool ff=a.algo==Algorithm::Ff16 || a.algo==Algorithm::Ff32;
        require(a.cap<=b.n && (!a.cap || (ivf && inputs.contains("ivf")) ||
                    (ff && inputs.contains("seeds"))),"missing route");
        if(a.cap) {
            r.read(inputs,b.n,ivf,false,ff);
            if(ff) for(const auto& head:r.heads)
                require(!head.fine.empty() && head.means.empty(),"disabled FP32 fallback");
        }
        if(filter && db.first.kind==Kind::Adc) adc.emplace(dir);
        if(db.first.kind==Kind::Int8 && db.pair()) quant.emplace(dir,db.first);
    }

    Json models() const {
        Json info={{"codec",final.model_bytes()},{"thresholds",adc ? 4608 : 0},
                   {"ivf",r.ivf.storage()}};
        for(const auto& s:r.heads) info["heads"].push_back(s.storage());
        return info;
    }

    // Consume a tile while the borrowed bytes are valid. Routed sparse
    // gather copies a bounded tile before crossing to a different block.
    Ids shortlist(const Vector& q,const Query& plan,const Pin& pin,Result& x) {
        const auto start=Clock::now();
        Best best(std::min(plan.limit,plan.eligible));
        if(quant) {
            Prepared p(*quant,q);
            x.prep+=elapsed(start);
            db.scan(pin,x.access,plan.eligible,[&](Id pos,const Byte* b,const Byte* v,Id take) {
                for(Id j=0; j<take; ++j) if(db.live(b,j))
                    best.offer(p.score(v+j*db.first.width),pos+j);
            });
        } else if(plan.ordinal_l1) {
#ifdef SCREEN_QUALIFY_PACKED_ORDINAL
            const auto code=adc->engine.encode(q);
            std::vector<std::uint16_t> distances;
            distances.reserve(256);
            x.intermediate+=distances.capacity()*sizeof(std::uint16_t)+code.capacity();
            x.prep+=elapsed(start);
            db.scan(pin,x.access,plan.eligible,[&](Id pos,const Byte* b,const Byte* data,Id size) {
                require(size<=256,"large filter block");
                distances.resize(size);
                const std::size_t bytes=size*thq_bytes;
                const auto used=thq4_ordinal_hamming({code.data(),code.size()},{data,bytes},
                                                       dim,bytes,distances);
                require(used==Thq4HammingBackend::Avx2,"expected AVX2");
                for(Id j=0; j<size; ++j) {
                    require(db.live(b,j),"unexpected hole");
                    best.offer(-double(distances[j]),pos+j);
                }
            });
#else
            OrderedLevels levels(adc->engine.encode(q));
            x.intermediate+=sizeof(levels);
            x.prep+=elapsed(start);
            db.scan(pin,x.access,plan.eligible,[&](Id pos,const Byte* b,const Byte* data,Id size) {
                for(Id j=0; j<size; ++j) {
                    require(db.live(b,j),"unexpected hole");
                    best.offer(-double(levels.distance(data+96*j)),pos+j);
                }
            });
#endif
        } else {
            auto lut=adc->prepare(q);
            x.lut+=Adc::routed_lut_bytes;
            std::vector<agent_memory::ByteView> views;
            constexpr Id tile=512;
            views.reserve(tile);
            x.tile_bytes=views.capacity()*sizeof(agent_memory::ByteView);
            x.prep+=elapsed(start);
            auto submit=[&](const Id* ids,Id pos) {
                const auto scores=adc->batch(lut,views);
                ++x.tiles;
                require(scores.size()==views.size(),"short ADC result");
                for(Id i=0; i<scores.size(); ++i)
                    best.offer(-scores[i],ids ? ids[i] : pos+i);
                views.clear();
            };
            auto accept=[&](Id pos,const Byte* b,const Byte* data,Id size) {
                for(Id j=0; j<size; ++j) {
                    require(db.live(b,j),"unexpected hole");
                    views.push_back({data+j*96,96});
                }
                submit(nullptr,pos);
            };
            if(plan.stage) {
                // Bounded copy control. Never keep a mapped pointer past the
                // callback, even when multiple blocks share a score batch.
                Bytes scratch(tile*96);
                x.intermediate+=scratch.size();
                db.scan(pin,x.access,plan.eligible,[&](Id pos,const Byte* b,const Byte* data,Id size) {
                    for(Id j=0; j<size; ++j) {
                        require(db.live(b,j),"unexpected hole");
                        auto* dest=scratch.data()+views.size()*96;
                        std::memcpy(dest,data+j*96,96);
                        x.access.copied+=96;
                        views.push_back({dest,96});
                        if(views.size()==tile || pos+j+1==plan.eligible)
                            submit(nullptr,Id(pos+j+1-views.size()));
                    }
                });
            } else if(!method.cap) {
                db.scan(pin,x.access,plan.eligible,accept);
            } else {
                Ids sorted;
                std::vector<std::uint64_t> bits;
                gather_order(r.selected,sorted,bits,db.n);
                Bytes scratch(tile*96);
                x.intermediate+=scratch.size()+sorted.capacity()*4+bits.capacity()*8;
                auto append=[&](std::size_t k,const Byte* src) {
                    auto* dest=scratch.data()+views.size()*96;
                    std::memcpy(dest,src,96);
                    x.access.copied+=96;
                    views.push_back({dest,96});
                    if(views.size()==tile || k+1==sorted.size())
                        submit(sorted.data()+k+1-views.size(),0);
                };
                if(plan.sweep) {
                    std::size_t k=0;
                    db.scan(pin,x.access,db.n,[&](Id pos,const Byte* b,const Byte* data,Id count) {
                        while(k<sorted.size() && sorted[k]<pos+count) {
                            auto j=sorted[k]-pos;
                            require(j<count && db.live(b,j),"sweep outside population");
                            append(k,data+j*96);
                            ++k;
                        }
                    });
                    require(k==method.cap,"missed ADC candidates");
                } else {
                    db.read(pin,x.access,0,sorted,[&](std::size_t k,const Byte* b,Id start,Id j) {
                        require(db.live(b,j),"missing candidate");
                        append(k,b+db.offset(0,start)+j*96);
                    });
                }
            }
        }
        Ids selected;
        auto& hits=best.finish();
        for(auto hit:hits) selected.push_back(hit.id);
        x.intermediate+=hits.capacity()*sizeof(Hit);
        x.base_bytes=x.access.bytes;
        x.records=x.access.records;
        return selected;
    }

    void finalists(const Pin& pin,const Prepared& p,const Ids& source,Best& best,Result& x) {
        Ids ids;
        std::vector<std::uint64_t> bits;
        gather_order(source,ids,bits,db.n);
        x.intermediate+=ids.capacity()*4+bits.capacity()*8;
        // Bound temporary storage even when reranking the full IVF pool.
        constexpr Id tile=2048;
        Bytes ord;
        if(db.last.residual && db.split)
            ord.resize(std::min(ids.size(),std::size_t(tile))*96);
        x.intermediate+=ord.size();
        for(std::size_t first=0; first<ids.size(); first+=tile) {
            Ids window(ids.begin()+first,ids.begin()+std::min(first+tile,ids.size()));
            if(!ord.empty()) {
                db.read(pin,x.access,0,window,[&](std::size_t k,const Byte* b,Id start,Id j) {
                    require(db.live(b,j),"missing base");
                    std::memcpy(ord.data()+96*k,b+db.offset(0,start)+96*j,96);
                    x.access.copied+=96;
                });
            }
            db.read(pin,x.access,db.split,window,[&](std::size_t k,const Byte* b,Id start,Id j) {
                require(db.live(b,j),"missing final");
                const Byte* base=nullptr;
                if(db.last.residual) base=ord.empty() ? b+db.offset(0,start)+96*j : ord.data()+96*k;
                auto row=b+db.last_offset(start)+db.last.width*j;
                best.offer(p.score(row,db.last.residual ? base : nullptr),window[k]);
            });
        }
    }

    Result run(const Vector& q,Query plan) {
        bool wide_final=db.last.kind==Kind::Int8;
#ifdef SCREEN_QUALIFY_PACKED_ORDINAL
        wide_final=wide_final || db.last.kind==Kind::Half || db.last.kind==Kind::Pq;
#endif
        require(plan.eligible>=10 && plan.eligible<=db.n && (!method.cap || plan.eligible==db.n) &&
                plan.limit<=5000 && (!plan.limit || (db.pair() && plan.limit>=10)) &&
                (!plan.sweep || (plan.limit && method.cap && adc)) &&
                (!plan.stage || (plan.limit && !method.cap && adc)) &&
                (!(plan.ordinal_l1 || plan.trace) || (plan.limit && adc &&
                 !method.cap && !plan.stage && !plan.sweep &&
                 ((plan.limit==128 && plan.eligible==db.n) ||
                  (plan.ordinal_l1 && !plan.trace && wide_final)))) &&
                (method.cap || plan.limit || !db.pair() || (db.last.residual && !db.split)) &&
                (!quant || !method.cap),
                "unsupported query shape");
        const auto start=Clock::now();
        Result x;
        db.store.pinned(x.access,[&](const Pin* handle) {
            const Pin& pin=*handle;
            if(method.cap) {
                auto t=Clock::now();
                x.route=r.route(q,method.algo,method.depth,method.cap,false);
                require(r.selected.size()==method.cap,"router underfill");
                x.routing=elapsed(t);
            }
            Ids ids;
            if(plan.limit) {
                auto t=Clock::now();
                ids=shortlist(q,plan,pin,x);
                x.filter=elapsed(t);
                require(ids.size()==std::min(plan.limit,method.cap ? method.cap : plan.eligible),
                        "shortlist underfill");
            }
            auto t=Clock::now();
            Best best(10);
            Prepared scorer(final,q);
            x.lut+=scorer.table_bytes();
            x.prep+=elapsed(t);
            if(plan.limit || method.cap) {
                finalists(pin,scorer,plan.limit ? ids : r.selected,best,x);
                if(plan.trace) x.shortlist_trace=std::move(ids);
            } else {
                db.scan(pin,x.access,plan.eligible,[&](Id pos,const Byte* b,const Byte* data,Id size) {
                    const auto fmt=db.first.kind;
                    if(fmt==Kind::Fp || fmt==Kind::Half) {
                        float scores[256];
                        fp_batch(data,size,q.data(),fmt==Kind::Half,scores);
                        for(Id i=0; i<size; ++i) if(db.live(b,i)) best.offer(scores[i],pos+i);
                    } else if(db.last.residual) {
                        // Exhaustive: the base is a reconstruction input,
                        // not a filter. Both planes share this one block.
                        const auto* side=b+db.last_offset(pos);
                        for(Id i=0; i<size; ++i) require(db.live(b,i),"unexpected hole");
                        if(scorer.pq) {
                            std::array<double,256> out;
                            scorer.pq->score_batch(final.pq->identity(),str(data,size*96),
                                                   str(side,size*64),out.data(),size,out.size());
                            for(Id i=0; i<size; ++i) best.offer(out[i],pos+i);
                        } else {
                            for(Id i=0; i<size; ++i)
                                best.offer(scorer.score(side+i*db.last.width,data+i*96),pos+i);
                        }
                    } else {
                        for(Id i=0; i<size; ++i) if(db.live(b,i))
                            best.offer(scorer.score(data+i*db.first.width),pos+i);
                    }
                });
            }
            for(const auto& hit:best.finish()) x.top.push_back(hit.id);
            require(x.top.size()==10,"incomplete output");
            x.score=elapsed(t);
        });
        x.total=elapsed(start);
        return x;
    }
};

Json result(const Result& x) {
    return {{"top",x.top},{"us",x.total},{"prep_us",x.prep},{"route_us",x.routing},
            {"adc_or_int8_us",x.filter},{"final_us",x.score},{"lut",x.lut},
            {"listed_buffers",x.intermediate},{"bytes",x.access.bytes},{"records",x.access.records},
            {"adc_tiles",x.tiles},{"adc_views",x.tile_bytes},
            {"filter_bytes",x.base_bytes},{"filter_records",x.records},{"copied",x.access.copied},
            {"probes",x.route.probes},{"visits",x.route.entries}};
}

// Session-wide host activity only. This includes other processes; it is
// neither a per-query attribution nor a reason to discard a slow sample.
struct Activity {
    std::uint64_t total, idle;
    Activity() {
        FILETIME i{}, k{}, u{};
        require(GetSystemTimes(&i,&k,&u)!=0,"host times");
        auto ticks=[](FILETIME t) {
            return (std::uint64_t(t.dwHighDateTime)<<32)+t.dwLowDateTime;
        };
        total=ticks(k)+ticks(u);
        idle=ticks(i);
    }
    Json since(const Activity& start) const {
        // Windows updates these cumulative counters at tick granularity.
        // Very short jobs can see no ticks, or an adjacent update.
        return {{"total_ticks",total-start.total},{"idle_ticks",idle-start.idle}};
    }
};

Json time_session(Pipeline& engine,const Vector& queries,const Json& item,Disk& drive) {
    Query plan{item.at("eligible"),item.at("limit"),item.at("sweep"),item.value("stage",false),
               item.value("ordinal_l1",false),item.value("trace",false)};
    const auto count=item.at("count").get<Id>();
    const auto repetitions=item.at("reps").get<Id>();
    require(count && count<=queries.size()/dim && repetitions && repetitions<=512 &&
            repetitions*count<=8192,"query bounds");
    Json series;
    const Activity host;
    const auto before=Counters();
    const auto initial=drive.sample();
    for(Id i=0; i<count*repetitions; ++i) {
        const auto offset=i%count*dim;
        const Vector query(queries.begin()+offset,queries.begin()+offset+dim);
        const auto prev=drive.sample();
        const auto base=Counters();
        auto x=engine.run(query,plan);
        auto counters=Counters().delta(base);
        const auto after=drive.sample();
        counters.update(result(x));
        if(plan.trace) counters["shortlist"]=x.shortlist_trace;
        counters["drive_read"]=after[0]-prev[0];
        counters["drive_ops"]=after[1]-prev[1];
        series.push_back(std::move(counters));
    }
    const auto end=drive.sample();
    return {{"params",item},{"samples",std::move(series)},{"process",Counters().delta(before)},
            {"host",Activity().since(host)},
            {"drive_read",end[0]-initial[0]},{"drive_ops",end[1]-initial[1]}};
}

Json serve(const Json& args) {
    for(const auto& item:args.items()) {
        const auto& k=item.key();
        require(k=="dir" || k=="spec" || k=="queries" || k=="q" || k=="books" ||
                k=="disk" || k=="pressure" || k=="route" || k=="index" || k=="jobs",
                "unexpected serving input");
    }
    auto spec=args.at("spec");
    const auto route=route_spec(args.at("route"),spec.at("rows"));
    const auto queries=args.at("q").get<Id>();
    require(queries && queries<=2048 && !args.at("jobs").empty(),"missing query");
    limit_ws(args.value("pressure",0u));
    const auto inputs=args.at("index");
    require(inputs.size()==(route.cap ? 1u : 0u),"unexpected index");
    auto q=load<float>(args.at("queries").get<std::string>(),queries*dim);
    const auto disk=args.value("disk",std::string{});
    Disk drive(disk);
    const auto prior=drive.sample();
    const auto before=Counters();
    auto t=Clock::now();
    Blocks db(spec,args.at("dir").get<std::string>(),TxMode::READ_ONLY);
    Json report={{"open_us",elapsed(t)},{"initial",db.info()}};
    const auto after_open=Counters();
    report["open"]=after_open.delta(before);
    const auto opened=drive.sample();
    report["open_drive_bytes"]=opened[0]-prior[0];
    t=Clock::now();
    const auto& jobs=args.at("jobs");
    const bool filter=std::any_of(jobs.begin(),jobs.end(),
        [](const Json& j){return j.at("limit").get<Id>()!=0;});
    Pipeline engine(db,route,inputs,args.at("books").get<std::string>(),filter);
    report["load_us"]=elapsed(t);
    report["load"]=Counters().delta(after_open);
    report["models"]=engine.models();
    report["load_drive_bytes"]=drive.sample()[0]-opened[0];
    for(const auto& item:args.at("jobs"))
        report["series"].push_back(time_session(engine,q,item,drive));
    report["after"]=pages(db);
    require(report.at("initial")==db.info(),"moved fixture");
    return report;
}
} // namespace
} // namespace screen::compact

int main() try {
    auto output=screen::compact::serve(screen::Json::parse(std::cin));
    std::cout << output.dump() << '\n' << std::flush;
    screen::require(bool(std::cout),"receipt write");
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"serve: "<<e.what()<<'\n';
    return 1;
}
