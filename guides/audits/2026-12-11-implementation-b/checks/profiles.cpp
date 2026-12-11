// This probe uses two independently issued histories, one host and identical local IDs.
#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <mdbx_containers/common.hpp>
#include <iostream>
#include <stdexcept>
#include <future>
namespace am = agent_memory;
namespace ex = am::experimental;
using Store = ex::MdbxDurableRecordStore;
using Mode = ex::RecordProfileOpenMode;
using Status = am::RecordReadStatus;
const am::ScopeId scope{"common"};
const am::RecordStreamId stream{scope, std::string("x\0\xff",3)};
const am::RecordBatchId batch{scope, std::string("b\0\x80",3)};
const am::RecordRef local{stream,1};
void check(bool b, const char* reason) { if (!b) throw std::runtime_error(reason); }
am::RecordBatch make(unsigned char c) {
    const am::ByteBuffer data{0,c,255};
    auto digest=am::digest_record_payload({std::string("p\0z",3),1},{data.data(),data.size()});
    return {batch,{{stream,1,{}}},{{local,digest,data,{}}}};
}
int main(int argc, char** argv) {
    if(argc!=2) return 2;
    mdbxc::Config cfg;
    cfg.pathname=argv[1];
    cfg.relative_to_exe=false;
    cfg.no_subdir=true;
    cfg.page_size=4096;
    cfg.max_dbs=40;
    am::RecordFrontier old;
    for(int pass=0;pass<2;++pass) {
        ex::MdbxDurableRecordOptions a;
        a.context=am::MdbxStorageContext::attach(mdbxc::Connection::create(cfg));
        a.table_prefix="west";
        a.companion_peak_dbis=3;
        a.limits.scope=scope;
        a.identity={{"fixture","localhost","tests","memory",std::nullopt,{std::uint64_t{1}}},{1}};
        auto b=a;
        b.table_prefix="east";
        b.identity.incarnation[0]=2;
        const auto mode=pass ? Mode::ExistingOnly : Mode::CreateOnly;
        std::promise<void> release;
        const auto start=release.get_future().share();
        auto open=[&](auto options){
            start.wait();
            return std::make_unique<Store>(std::move(options),mode);
        };
        auto left=std::async(std::launch::async,open,a);
        auto right=std::async(std::launch::async,open,b);
        release.set_value();
        auto x=left.get(), y=right.get();
        if(!pass) {
            auto f=std::async(std::launch::async,[&]{return x->append_batch(make(11));});
            const auto other=y->append_batch(make(22));
            check(f.get()==am::RecordMutationStatus::Committed &&
                other==am::RecordMutationStatus::Committed,"append");
        }
        auto pin=x->capture_frontier();
        check(pin.status==Status::Found && pin.frontier,"pin");
        if(!pass) old=*pin.frontier;
        else check(x->read_exact(local,{},&old).status==Status::InvalidFrontier,"old pin");
        check(y->read_exact(local,{},&*pin.frontier).status==Status::InvalidFrontier,"foreign pin");
        check(x->read_qualified({b.identity,local}).status==Status::ForeignStore,"foreign identity");
        check(y->resolve_frontier({a.identity,batch,1}).status==Status::ForeignStore,"foreign anchor");
        auto own=x->resolve_frontier({a.identity,batch,1});
        check(own.status==Status::Found && own.frontier,"own anchor");
        const auto first=x->read_qualified({a.identity,local},{},&*own.frontier);
        const auto second=y->read_qualified({b.identity,local});
        check(first.status==Status::Found && second.status==Status::Found && first.record && second.record &&
              first.record->envelope.canonical_payload==make(11).appends[0].canonical_payload &&
              second.record->envelope.canonical_payload==make(22).appends[0].canonical_payload,"payload");
        std::cout<<(pass ? "reopen" : "create")<<" profiles distinct, foreign references and pins refused\n";
    }
}
