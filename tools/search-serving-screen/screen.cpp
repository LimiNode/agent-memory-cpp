#include "execute.hpp"

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <new>
#include <thread>
#include <windows.h>
#include <psapi.h>
#include <pdh.h>
#include <pdhmsg.h>

extern thread_local std::size_t allocations, requested;

namespace screen {
// OS physical-disk counters include all users of the selected disk. They
// are deliberately not labelled as process-attributed or per-file bytes.
struct Disk {
    PDH_HQUERY query{};
    PDH_HCOUNTER bytes{}, reads{};

    explicit Disk(const std::string& instance) {
        if (instance.empty()) return;
        const auto prefix = std::string("\\PhysicalDisk(")+instance+")\\";
        require(PdhOpenQueryA(nullptr,0,&query) == ERROR_SUCCESS, "disk query");
        auto add = [&](const char* suffix, PDH_HCOUNTER* value) {
            require(PdhAddEnglishCounterA(query,(prefix+suffix).c_str(),0,value) == ERROR_SUCCESS,
                    "disk counter");
        };
        add("Disk Read Bytes/sec",&bytes);
        add("Disk Reads/sec",&reads);
    }

    std::array<LONGLONG,2> sample() {
        if (!query) return {};
        require(PdhCollectQueryData(query) == ERROR_SUCCESS, "disk data");
        auto value = [](PDH_HCOUNTER c) {
            PDH_RAW_COUNTER counter{};
            require(PdhGetRawCounterValue(c,nullptr,&counter) == ERROR_SUCCESS &&
                    (counter.CStatus == PDH_CSTATUS_VALID_DATA || counter.CStatus == PDH_CSTATUS_NEW_DATA),
                    "disk unavailable");
            return counter.FirstValue;
        };
        return {value(bytes),value(reads)};
    }

    ~Disk() { if (query) PdhCloseQuery(query); }
};

struct Counters {
    PROCESS_MEMORY_COUNTERS_EX mem{};
    IO_COUNTERS io{};
    FILETIME user{}, kernel{};

    Counters() {
        auto handle = GetCurrentProcess();
        FILETIME created{}, exit{};
        require(GetProcessMemoryInfo(handle, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem),
                                     sizeof(mem)) && GetProcessIoCounters(handle, &io) &&
                GetThreadTimes(GetCurrentThread(), &created, &exit, &kernel, &user), "counters");
    }

    std::uint64_t time() const {
        auto ticks = [](FILETIME t) {
            return (std::uint64_t(t.dwHighDateTime)<<32) + t.dwLowDateTime;
        };
        return ticks(user)+ticks(kernel);
    }
    Json delta(const Counters& before) const {
        return {{"process_read",io.ReadTransferCount-before.io.ReadTransferCount},
                {"process_write",io.WriteTransferCount-before.io.WriteTransferCount},
                {"faults",mem.PageFaultCount-before.mem.PageFaultCount},
                {"private",mem.PrivateUsage}, {"working_set",mem.WorkingSetSize},
                {"peak_ws",mem.PeakWorkingSetSize}, {"thread_cpu_us",(time()-before.time())/10}};
    }
};

template<class F>
void rejects(F fn) {
    try {
        fn();
    } catch (const std::runtime_error&) {
        return;
    }
    throw std::runtime_error("accepted a negative control");
}

static void check_fine_boundary() {
    SYSTEM_INFO sys{};
    GetSystemInfo(&sys);
    const auto page = sys.dwPageSize;
    const auto usable = (32*i8_bytes+page-1)/page*page;
    auto* memory = static_cast<std::uint8_t*>(
        VirtualAlloc(nullptr,usable+page,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    DWORD old{};
    require(memory && VirtualProtect(memory+usable,page,PAGE_NOACCESS,&old), "guard unavailable");
    const Vector query(dim, 0.125f);
    for (std::size_t n = 1; n <= 32; ++n) {
        auto* start = memory+usable-n*i8_bytes;
        for (std::size_t winner = 0; winner < n; ++winner) {
            for (std::size_t j = 0; j < n; ++j) {
                auto* row = start+j*i8_bytes;
                std::memset(row,j == winner ? 254 : 0,dim);
                const float scale = 1.0f/static_cast<float>(j+1);
                std::memcpy(row+dim,&scale,sizeof(scale));
            }
            float expected = 0;
            const float selected = 1.0f/static_cast<float>(winner+1);
            for (std::size_t d = 0; d < dim; ++d)
                expected += (127*selected)*query[d];
            interleave(start,n);
            const auto ref = fine_max(start,query,n,true);
            require(ref == expected && fine_max(start,query,n,false) == ref, "wrong FF tail maximum");
            if (n > 16 && winner >= 16)
                require(fine_max(start,query,16,false) < 0, "FF16 admitted a later winner");
        }
    }
    require(VirtualFree(memory,0,MEM_RELEASE), "guard cleanup");
}

static void check_writes(const fs::path& dir);

void controls(const fs::path& path) {
    check_fine_boundary();
#if AGENT_MEMORY_SCREEN_CENTERED
    {
        std::array<std::uint8_t,i8_bytes> invalid{};
        invalid[dim-1] = 255;
        rejects([&] { interleave(invalid.data(),1); });
    }
#endif
    {
        std::vector<Id> sorted;
        std::vector<std::uint64_t> bits;
        const std::vector<Id> source{128,0,66,65,64,63};
        gather_order(source,sorted,bits,129);
        require(sorted == std::vector<Id>({0,63,64,65,66,128}), "bitmap order");
        rejects([&] { gather_order({2,3,7,9,10,10},sorted,bits,129); });
        rejects([&] { gather_order({2,3,7,9,10,129},sorted,bits,129); });
        gather_order(source,sorted,bits,129);
        require(sorted.front() == 0 && sorted.back() == 128, "stale gather state");
    }
    Best best(2);
    best.offer(0, 3);
    best.offer(0, 1);
    best.offer(0, 2);
    const auto& sorted = best.finish();
    require(sorted[0].id == 1 && sorted[1].id == 2, "unstable tie");
    Policy p{Mode::Automatic, Algorithm::Ff32, 500, 5000};
    require(resolve(p, 300, false, false) == Mode::Exact &&
            resolve(p, 500, true, true) == Mode::Exact &&
            resolve(p, 501, true, true) == Mode::Compact &&
            resolve(p, 5000, true, true) == Mode::Compact &&
            resolve(p, 1000000, true, true) == Mode::Ann, "boundary");
    rejects([&] { resolve(p, 5001, true, false); });
    rejects([&] { resolve(p, 501, false, true); });
    rejects([&] { resolve(p, std::nullopt, true, true); });
    rejects([&] { resolve({Mode::Automatic,Algorithm::Ivf,100,10}, 1, true, true); });
    rejects([&] { resolve({Mode::Automatic,Algorithm::None,1,2}, 3, true, true); });
    require(resolve({Mode::Automatic,Algorithm::Ivf,1,2}, 3, true, true) == Mode::Ann,
            "policy tied to one router");
    p.mode = Mode::Ann;
    rejects([&] { resolve(p, 300, true, false); });
    p.mode = Mode::Compact;
    rejects([&] { resolve(p, 300, false, true); });
    p.mode = Mode::Exact;
    require(resolve(p, 1000000, true, true) == Mode::Exact &&
            resolve(p, std::nullopt, false, false) == Mode::Exact, "exact changed");
    auto dir = path/("controls-"+std::to_string(GetCurrentProcessId())+"-"+
                    std::to_string(Clock::now().time_since_epoch().count()));
    require(fs::create_directory(dir), "control path");
#if AGENT_MEMORY_SCREEN_STRICT
    check_chain(dir);
#endif
    check_writes(dir);
    Store reader(3, 1, !AGENT_MEMORY_SCREEN_BORROWED);
    reader.open(dir, 4096, TxMode::READ_ONLY);
    require(reader.conn->is_read_only(), "writable reader");
    reader.expected = "changed";
    Meter reads;
    reader.pinned(reads, [&](const Pin* tx) {
        reader.one(Fp, 0, tx, reads, [](const std::uint8_t* v) { require(*v == 'x', "lost row"); });
    });
    rejects([&] { Table missing(reader.conn, "absent"); });
    std::cout << "controls: tie policy missing stale short concurrent-snapshot budget read-only-open\n";
}

static void check_writes(const fs::path& dir) {
    Store store(3, 1, !AGENT_MEMORY_SCREEN_BORROWED);
    store.open(dir, 4096, TxMode::WRITABLE);
    store.expected = "revision-no-1";
    {
        auto tx = store.conn->transaction(TxMode::WRITABLE);
        store.meta->insert_or_assign("input", store.expected, tx);
        for (auto i : {0, 2}) store.cols[Fp]->insert_or_assign(key(i), std::string(fp_bytes, 'x'), tx);
        tx.commit();
    }
    Meter m;
    auto scan = [&] {
        store.pinned(m, [&](const Pin* tx) {
            store.scan(Fp, tx, m, [](Id, const std::uint8_t*, Id) {});
        });
    };
    rejects(scan);
    {
        auto tx = store.conn->transaction(TxMode::WRITABLE);
        store.cols[Fp]->insert_or_assign(key(1), std::string(fp_bytes, 'x'), tx);
        tx.commit();
    }
    scan();
    store.pinned(m, [&](const Pin* reader) {
        std::thread writer([&] {
            auto tx = store.conn->transaction(TxMode::WRITABLE);
            store.meta->insert_or_assign("input", "changed", tx);
            store.cols[Fp]->insert_or_assign(key(1), "short", tx);
            tx.commit();
        });
        writer.join();
        store.one(Fp, 1, reader, m, [](const std::uint8_t* v) { require(*v == 'x', "torn row"); });
        require(store.meta->find("input", reader->tx) == store.expected, "torn input");
    });
    rejects(scan);
    store.expected = "changed";
    rejects(scan);
#if AGENT_MEMORY_SCREEN_BORROWED
    {
        Meter limited;
        const auto extra = AGENT_MEMORY_SCREEN_STRICT ? store.expected.size()+5 : 0;
        limited.budget = mdbxc::ReadBudget({32, fp_bytes, 1u+AGENT_MEMORY_SCREEN_STRICT, fp_bytes+4+extra, 10});
        store.pinned(limited, [&](const Pin* tx) {
            store.one(Fp, 0, tx, limited, [](const std::uint8_t*) {});
            rejects([&] { store.one(Fp, 2, tx, limited, [](const std::uint8_t*) {}); });
        });
        require(limited.budget.exhausted(), "cumulative read cap");
    }
#endif
}

std::vector<Arm> arms(const Json& cfg, const std::string& suite) {
    std::vector<Arm> res{{"exact",Stage::Exact}, {"int8",Stage::Quant},
                         {"thq128",Stage::Compact,128}, {"thq256",Stage::Compact,256}};
    const auto n = cfg.at("n").get<Id>();
    const bool nf = cfg.at("nf").get<bool>();
    if (suite == "unpacked") {
        require(n == 1000000, "paired formats only on the historical layout");
        res.clear();
        for (auto depth : {8192u,16384u}) for (auto cap : {528u,5000u}) {
            const auto tail = "-"+std::to_string(depth)+"-"+std::to_string(cap);
            res.push_back({"ff16fp"+tail, Stage::Ann, 0, Algorithm::Ff16, depth, cap});
            res.push_back({"ff32fp"+tail, Stage::Ann, 0, Algorithm::Ff32, depth, cap});
        }
        return res;
    }
    if (nf) {
        res.push_back({"bm25",Stage::Bm25});
        res.push_back({"rrf",Stage::Hybrid});
    }
    if (suite == "scan") return res;
    if (suite == "confirm") {
        require(n == 1000000 && !nf, "full DE confirmation only");
        res.push_back({"int8x128",Stage::Quant,128});
        res.push_back({"lsq",Stage::Additive});
        res.push_back({"lsq128",Stage::Additive,128});
    }
    if (suite == "lsq") return {{"lsq",Stage::Additive}, {"lsq128",Stage::Additive,128}};
    if (suite == "filter") return {{"exact",Stage::Exact}};
    if (suite == "compact" || suite == "scope") {
        res.push_back({"int8x128",Stage::Quant,128});
        res.push_back({"int8x256",Stage::Quant,256});
        res.push_back({"thq128x8",Stage::Compact,128,Algorithm::Ivf,0,0,false,true});
        return res;
    }
    if (suite == "ref") {
        res.push_back({"exact_scalar",Stage::Exact,0,Algorithm::Ivf,0,0,true});
        res.push_back({"int8_scalar",Stage::Quant,0,Algorithm::Ivf,0,0,true});
    }
    require(suite == "primary" || suite == "grid" || suite == "ref" || suite == "conform" ||
            suite == "depth" || suite == "ivf" || suite == "quality" ||
            suite == "confirm", "unknown suite");
    const auto primary = cfg["bits"].get<int>() == 8 ? 64 : 8192;
    const bool grid = suite == "grid";
    std::vector<unsigned> limits{std::min(n, Id{528})};
    if (grid)
        limits = nf ? std::vector<unsigned>{128,528,1024}
                    : std::vector<unsigned>{128,528,1024,5000};
    if (suite == "ivf")
        limits = {128,528,1024,2048,4096,8192,16384,32768,65536,98304,131072,
                  147456,163840,180224,196608,212992,229376,245760,262144,
                  294912,327680,360448,393216,458752,524288,655360,786432};
    if (suite == "quality") limits = {128,528,1024,5000,16384};
    if (suite == "confirm") limits = {528,5000};
    if (suite == "depth") limits = {528,5000};
    if (suite == "conform") limits = {5000};
    for (auto cap : limits) {
        if (cap > n) continue;
        auto add = [&](std::string code, Algorithm alg, int depth) {
            if (suite == "ivf" && alg != Algorithm::Ivf) return;
            std::string label = code + "-" + std::to_string(depth)+"-"+std::to_string(cap);
            Arm a{label, Stage::Ann, 0, alg, std::size_t(depth), cap};
            res.push_back(a);
            if (suite == "ref" || suite == "conform") {
                a.name = label+"-ref";
                a.reference = true;
                res.push_back(a);
            } else if (grid || cap > 128) {
                a.name = label+"-thq";
                a.shortlist = 128;
                res.push_back(a);
            }
        };
        add("ivf", Algorithm::Ivf, 65536);
        add("bank8", Algorithm::Bank8, 65536);
        if (suite == "depth" || suite == "conform") {
            for (int d : {32,128,512,2048,8192,16384}) {
                if (suite == "conform" && d < 8192) continue;
                add("ff16", Algorithm::Ff16, d);
                add("ff32", Algorithm::Ff32, d);
            }
            continue;
        }
        for (auto d : {primary,65536}) {
            if (d == 65536 && (!grid || !nf)) continue;
            add("ff16", Algorithm::Ff16, d);
            add("ff32", Algorithm::Ff32, d);
        }
    }
    return res;
}

struct Background {
    Store& data;
    std::atomic<bool> stop{false};
    std::atomic<unsigned> writes{0};
    std::thread worker;
    std::exception_ptr error;
    explicit Background(Store& store) : data(store) {}
    void start() {
        require(bool(data.conn), "writer needs managed tables");
        worker = std::thread([&] {
            try {
                std::string bytes(64, 'a');
                while (!stop.load()) {
                    auto tx = data.conn->transaction(TxMode::WRITABLE);
                    bytes[0] = static_cast<char>(writes.load()%128);
                    data.meta->insert_or_assign("unrelated", bytes, tx);
                    tx.commit();
                    ++writes;
                    std::this_thread::sleep_for(std::chrono::milliseconds(8));
                }
            } catch (...) { error = std::current_exception(); }
        });
    }
    void join() {
        stop = true;
        if (worker.joinable()) worker.join();
    }
    ~Background() { join(); }
};

struct Measurement {
    Result result;
    std::size_t q, allocs, bytes, writer;
};

Json sample(const Measurement& measured) {
    const auto& r = measured.result;
    Json hits = Json::array();
    for (std::size_t j = 0; j < r.size; ++j)
        hits.push_back({r.hits[j].id, r.hits[j].score});
    const auto& m = r.meter;
    const auto& w = r.route;
    return Json::array({measured.q, hits, r.complete, r.pool,
                        r.total_us, r.prep_us, r.route_us, r.scan_us, r.final_us, r.output_us,
                        m.records, m.bytes, m.copied, m.decoded, r.fp_dots, r.reused,
                        w.coarse, w.fine, w.probes, w.entries, w.collisions,
                        w.coarse_us, w.refine_us, w.merge_us, w.model_bytes,
                        measured.allocs, measured.bytes, measured.writer});
}

Json bench(const Json& request) {
    const fs::path input = request.at("input").get<std::string>();
    const fs::path dir = request.at("database").get<std::string>();
    const bool ram = dir.empty();
    const auto action = request.at("action").get<std::string>();
    std::ifstream source(input/"manifest.json");
    require(bool(source), "missing input manifest");
    auto manifest = Json::parse(source);
    require(action == "build" || action == "run", "unknown action");
    if (action == "build") {
        require(!ram && fs::create_directory(dir), "build into a fresh directory");
    } else if (!ram) {
        require(fs::is_regular_file(dir/"data.mdb"), "open requires existing fixture");
    }
    const auto pack = request.at("block").get<Id>();
    const auto page = request.at("page").get<int>();
    const auto n = manifest.at("n").get<Id>();
    auto q = manifest.at("q").get<std::size_t>();
    const bool owning = request.value("owning", !AGENT_MEMORY_SCREEN_BORROWED);
    require(owning || AGENT_MEMORY_SCREEN_BORROWED, "unavailable substrate");
    Json report = {{"parameters", request}, {"population",n}, {"borrowed_build",AGENT_MEMORY_SCREEN_BORROWED},
                   {"activation",false}};
    // Narrow pressure control: only this process, never the system file
    // cache. This is not a substitute for a dataset larger than host RAM.
    if (request.value("limit_working_set", false)) {
        require(!ram && action == "run" && request.contains("only"), "limit scope");
        constexpr SIZE_T limit = SIZE_T{128} << 20;
        const auto process = GetCurrentProcess();
        SIZE_T low{}, high{};
        DWORD flags{};
        require(SetProcessWorkingSetSizeEx(process, 1<<20, limit, QUOTA_LIMITS_HARDWS_MAX_ENABLE) &&
                GetProcessWorkingSetSizeEx(process, &low, &high, &flags) && high == limit &&
                (flags & QUOTA_LIMITS_HARDWS_MAX_ENABLE), "process cap unavailable");
        report["process_limit_bytes"] = high;
    }
    Disk disk(request.value("disk",std::string{}));
    const auto at_open = disk.sample();
    const auto start = Clock::now();
    Adc adc(load<Adc::Thresholds>(manifest.at("thresholds").get<std::string>(), dim));
    const auto transform = agent_memory::sha256("multilingual-e5-small:614241f6/unit-normalized/384");
    const auto profile = adc.profile_id(transform);
    Store store(n, pack, owning);
    auto layout = std::to_string(page)+"/"+std::to_string(pack);
    if (request.value("packed_compact",false)) {
        require(pack == 21 && !request.contains("lsq"), "unsupported compact packing");
        store.block[I8] = 21;
        store.block[Thq] = 84;
        layout += "/21/84";
    }
    auto fingerprint = agent_memory::sha256(manifest.dump()+layout);
    store.expected.assign(reinterpret_cast<const char*>(fingerprint.data()), fingerprint.size());
    store.expected.append(reinterpret_cast<const char*>(profile.data()), profile.size());
    if (request.contains("lsq")) {
        require(manifest.contains("codes") && !manifest.at("nf").get<bool>(), "LSQ on foreign space");
        store.read_lsq(request["lsq"].get<std::string>(), ram || action == "build");
    }
    const bool writable = action == "build" || request.value("writer",false);
    const auto at_connection = Clock::now();
    store.open(dir,page,writable ? TxMode::WRITABLE : TxMode::READ_ONLY,request.value("readahead",true));
    report["connection_us"] = elapsed(at_connection);
    report["strict_tables"] = bool(AGENT_MEMORY_SCREEN_STRICT);
    report["centered_fine"] = bool(AGENT_MEMORY_SCREEN_CENTERED);
    report["open_us"] = elapsed(start);
    if (store.conn) report["connection_read_only"] = store.conn->is_read_only();
    const auto opened = disk.sample();
    report["disk_open_bytes"] = opened[0]-at_open[0];
    report["disk_open_reads"] = opened[1]-at_open[1];
    if (action == "build" || ram) {
        store.ingest(manifest,input,adc,report);
        if (!ram) {
            report["file_bytes"] = fs::file_size(dir/"data.mdb");
            return report;
        }
    }

    auto suite = request.at("suite").get<std::string>();
    auto grid = arms(manifest, suite);
    if (suite == "unpacked") {
        // Only switch how the resident router scores. Both representations
        // are bound to the same input fingerprint and managed document store.
        for (auto& seed : manifest.at("seeds")) {
            require(seed.contains("mean") && seed.erase("fine") == 1, "no paired centers");
        }
    }
    if (request.contains("only")) {
        const auto names = request.at("only").get<std::vector<std::string>>();
        grid.erase(std::remove_if(grid.begin(),grid.end(),[&](const auto& a) {
            return std::find(names.begin(),names.end(),a.name) == names.end();
        }), grid.end());
        require(!names.empty() && grid.size() == names.size(), "unknown arm");
    }
    const auto before_routes = Clock::now();
    Router route;
    route.ordered_refine = request.value("ordered_refine",false);
    if (std::any_of(grid.begin(),grid.end(),[](const auto& a){return a.stage == Stage::Ann;})) {
        auto need = [&](Algorithm a) {
            return std::any_of(grid.begin(),grid.end(),[&](const auto& arm){
                return arm.stage == Stage::Ann && arm.algorithm == a;
            });
        };
        route.read(manifest,n,need(Algorithm::Ivf),need(Algorithm::Bank8),
                   need(Algorithm::Ff16) || need(Algorithm::Ff32));
        report["ivf"] = route.ivf.storage();
        for (auto& s : route.heads) report["heads"].push_back(s.storage());
    }
    report["route_load_us"] = elapsed(before_routes);
    report["backend"] = std::string(agent_memory::vector_similarity_backend_name(route.dot.backend()));
    std::vector<Query> queries;
    auto matrix = load<float>(manifest.at("queries").get<std::string>(), q*dim);
    if (request.contains("test_b_queries")) {
        require(n == 1000000 && q == 32 && request.at("count") == 709 &&
                !request.contains("held_queries") && request.at("warm") == 0 &&
                request.at("reps") == 1 && (suite == "confirm" || suite == "ivf" || suite == "depth"),
                "transfer scope");
        q = 709;
        matrix = load<float>(request.at("test_b_queries").get<std::string>(), q*dim);
    } else if (request.contains("held_queries")) {
        require(n == 1000000 && q == 32 && request.at("count") == 152 &&
                (suite == "confirm" || suite == "ivf" || suite == "depth" || suite == "scope"),
                "confirmation scope");
        auto extended = load<float>(request.at("held_queries").get<std::string>(), 152*dim);
        require(std::equal(matrix.begin(), matrix.end(), extended.begin()), "different prefix");
        matrix.swap(extended);
        q = 152;
    }
    for (std::size_t j = 0; j < q; ++j) {
        auto begin = matrix.begin()+j*dim;
        queries.push_back({Vector(begin,begin+dim),{}});
        if (manifest.contains("lexical"))
            queries.back().terms = manifest["lexical"]["terms"][j].get<std::vector<std::string>>();
    }
    const auto total = manifest.contains("lexical") ?
        manifest["lexical"]["total"].get<std::uint64_t>() : 0;
    Engine engine(store,route,adc,transform,total);
    engine.block_adc = request.value("block_adc",false);
    engine.sweep_adc = request.value("sweep_adc",false);
    if (request.contains("stage_rows"))
        require(request.at("stage_rows").is_number_unsigned() &&
                request.at("stage_rows").get<std::uint64_t>() <= 2048, "invalid staged ADC count");
    engine.stage_rows = request.value("stage_rows",0u);
    if (engine.stage_rows) {
        require(engine.sweep_adc && (engine.stage_rows == 512 || engine.stage_rows == 2048),
                "unsupported staged ADC shape");
        engine.scatter.resize(engine.stage_rows*thq_bytes);
        engine.views.reserve(engine.stage_rows);
    }
    require(!engine.sweep_adc || engine.block_adc, "ADC sweep needs block view");
    if (engine.block_adc)
        require(!ram && !owning && std::all_of(grid.begin(),grid.end(),[](const auto& a) {
            return a.stage == Stage::Ann && a.shortlist && !a.reference;
        }), "ADC gather requires a routed shortlist");
    if (route.ordered_refine)
        require(std::all_of(grid.begin(),grid.end(),[](const auto& a) {
            return a.stage == Stage::Ann && !a.reference &&
                   (a.algorithm == Algorithm::Ff16 || a.algorithm == Algorithm::Ff32);
        }) && !route.heads[0].fine.empty(), "ordering requires resident fine blocks");
    if (suite == "scope" || suite == "filter") {
        const auto& eligible = request.at("eligible");
        require(eligible.is_number_unsigned() && eligible.get<std::uint64_t>() < n,
                "invalid eligible count");
        engine.eligible = eligible.get<Id>();
        engine.walk_all = suite == "filter";
        require(n == 1000000 && engine.eligible >= top_k &&
                (!engine.walk_all || !ram), "invalid eligible prefix");
    } else {
        require(!request.contains("eligible"), "scope unavailable");
    }
    const auto reps = request.at("reps").get<int>();
    const auto warm = request.at("warm").get<std::size_t>();
    const auto count = request.value("count",q);
    require(reps > 0 && reps <= 100 && count && count <= q && warm <= q, "query schedule");
    const auto at_prime = disk.sample();
    report["disk_index_bytes"] = at_prime[0]-opened[0];
#if AGENT_MEMORY_SCREEN_STRICT
    // Independent controls, not warm-up work silently excluded from an SLA.
    if (request.value("bind_only",false)) {
        require(!ram && !writable && grid.size() == 1 && grid[0].name == "int8x128" &&
                !warm && !request.contains("prime"), "unsupported bind-only control");
        const Counters before;
        const auto start_bind = Clock::now();
        Meter meter;
        store.pinned(meter,[&](const Pin* pin) {
            if (!pin) throw std::runtime_error("binding control requires MDBX");
            pin->table(I8);
            pin->table(Fp);
        });
        const auto bind_us = elapsed(start_bind);
        report["binding"] = Counters().delta(before);
        report["binding"]["us"] = bind_us;
        report["binding"]["records"] = meter.records;
    }
#endif
    const auto prime = request.value("prime",Id{});
    if (prime) {
        const Counters before_touch;
        const auto begin_touch = Clock::now();
        require(prime < n && grid.size() == 1 && !ram, "invalid pre-touch");
        const auto stage = grid.front().stage;
        const auto preselect = stage == Stage::Ann && grid.front().shortlist;
        const auto column = stage == Stage::Compact || preselect ? Thq :
                            stage == Stage::Quant ? I8 : stage == Stage::Additive ? Lsq : Fp;
        Meter meter;
        std::uint64_t total_touched = 0;
        store.pinned(meter,[&](const Pin* tx) {
            store.scan(column,tx,meter,[&](Id, const std::uint8_t* v, Id rows) {
                for (std::size_t j = 0; j < rows*stride[column]; j += 512)
                    total_touched += v[j];
            }, prime);
        });
        const auto touch_us = elapsed(begin_touch);
        report["pre_touch"] = Counters().delta(before_touch);
        report["pre_touch"].update({{"rows",prime},{"bytes",meter.bytes},
                                    {"sample",total_touched},{"us",touch_us}});
    }
    report["fields"] = {"query","hits","complete","pool","total","prepare","route","scan","final",
                        "output","records","bytes","owning","decoded","fp_dots","reused",
                        "coarse_dots","fine_dots","probes","entries","duplicates","coarse",
                        "refine","merge","model","allocations","allocated_bytes","writer_commits"};
    Background bg(store);
    if (request.value("writer",false)) bg.start();
    if (suite == "conform") {
        // Untimed: retain the exact ID prefixes for comparison with the
        // independently remerged historical orders, not just final hits.
        require(n == 1000000 && !bg.worker.joinable(), "historical scope");
        for (const auto& arm : grid) {
            require(arm.stage == Stage::Ann && arm.cap == 5000, "select only historical routes");
            for (std::size_t j = 0; j < count; ++j) {
                route.route(queries[j].values,arm.algorithm,arm.depth,arm.cap,arm.reference);
                report["pools"][arm.name].push_back(route.selected);
            }
        }
    }
    for (const auto& a : grid)
        for (std::size_t j = 0; j < warm; ++j) engine.run(a,queries[j]);
    report["warm_commits"] = bg.writes.load();
    report["disk_warm_bytes"] = disk.sample()[0]-at_prime[0];
    for (int pass = 0; pass < reps; ++pass) {
        std::rotate(grid.begin(),grid.begin()+1,grid.end());
        for (const auto& arm : grid) {
            std::vector<Measurement> raw;
            raw.reserve(count);
            const auto writes = bg.writes.load();
            const auto prior_disk = disk.sample();
            const Counters before;
            const auto batch = Clock::now();
            for (std::size_t j = 0; j < count; ++j) {
                const auto qi = (j+pass*7)%count;
                const auto written = bg.writes.load();
                allocations = requested = 0;
                const auto r = engine.run(arm,queries[qi]);
                raw.push_back({r,qi,allocations,requested,bg.writes.load()-written});
            }
            const auto wall = elapsed(batch);
            auto info = Counters().delta(before);
            if (disk.query) {
                const auto after = disk.sample();
                info["disk_read_bytes"] = after[0]-prior_disk[0];
                info["disk_reads"] = after[1]-prior_disk[1];
            }
            info.update({{"wall_us",wall},{"pass",pass},{"arm",arm.name},
                         {"commits",bg.writes.load()-writes}});
            for (const auto& measurement : raw) info["samples"].push_back(sample(measurement));
            report["batches"].push_back(std::move(info));
        }
    }
    bg.join();
    if (bg.error) std::rethrow_exception(bg.error);
    return report;
}

} // namespace screen

int main(int argc, char** argv) {
    try {
#if AGENT_MEMORY_SCREEN_STRICT
        if (argc == 3 && std::string(argv[1]) == "idle-reader") {
            const screen::fs::path dir(argv[2]);
            screen::require(screen::fs::is_regular_file(dir/"data.mdb"), "missing idle fixture");
            screen::Store idle(1000000,16,false);
            idle.open(dir,4096,screen::TxMode::READ_ONLY);
            screen::require(idle.conn->is_read_only(), "writable idle fixture");
            std::cout << "open without transaction" << std::endl;
            std::string command;
            return std::getline(std::cin,command) && command == "close" ? 0 : 1;
        }
#endif
        if (argc == 3 && std::string(argv[1]) == "check") {
            screen::controls(argv[2]);
            return 0;
        }
        screen::require(argc == 2, "screen request.json (or - for stdin)");
        const auto request = std::string(argv[1]) == "-" ? screen::Json::parse(std::cin)
                                                         : screen::Json::parse(std::ifstream(argv[1]));
        const auto output = request.at("output").get<std::string>();
        screen::require(!screen::fs::exists(output), "would overwrite output");
        auto result = screen::bench(request);
        std::ofstream out(output, std::ios::binary);
        out << result.dump() << '\n';
        out.close();
        screen::require(bool(out), "report failure");
        std::cout << output << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "screen: " << e.what() << '\n';
        return 1;
    }
}
