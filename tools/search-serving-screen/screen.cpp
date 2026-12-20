#include "execute.hpp"

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <new>
#include <thread>
#include <windows.h>
#include <psapi.h>

extern thread_local std::size_t allocations, requested;

namespace screen {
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

void controls(const fs::path& path) {
    Best best(2);
    best.offer(0, 3);
    best.offer(0, 1);
    best.offer(0, 2);
    const auto& sorted = best.finish();
    require(sorted[0].id == 1 && sorted[1].id == 2, "unstable tie");
    Policy p{Mode::automatic, Algorithm::ff32, 500, 5000};
    require(resolve(p, 300, false, false) == Mode::exact &&
            resolve(p, 500, true, true) == Mode::exact &&
            resolve(p, 501, true, true) == Mode::compact &&
            resolve(p, 5000, true, true) == Mode::compact &&
            resolve(p, 1000000, true, true) == Mode::ann, "boundary");
    rejects([&] { resolve(p, 5001, true, false); });
    rejects([&] { resolve(p, 501, false, true); });
    p.mode = Mode::ann;
    rejects([&] { resolve(p, 300, true, false); });
    p.mode = Mode::compact;
    rejects([&] { resolve(p, 300, false, true); });
    p.mode = Mode::exact;
    require(resolve(p, 1000000, true, true) == Mode::exact, "exact changed");
    auto dir = path/("controls-"+std::to_string(GetCurrentProcessId())+"-"+
                    std::to_string(Clock::now().time_since_epoch().count()));
    require(fs::create_directory(dir), "control path");
    Store store(3, 1, !SCREEN_BORROWED);
    store.open(dir, 4096);
    store.expected = "revision-no-1";
    {
        auto tx = store.conn->transaction(TxMode::WRITABLE);
        store.meta->insert_or_assign("input", store.expected, tx);
        for (auto i : {0, 2}) store.cols[fp]->insert_or_assign(key(i), std::string(fp_bytes, 'x'), tx);
        tx.commit();
    }
    Meter m;
    auto scan = [&] {
        store.pinned(m, [&](const Tx* tx) {
            store.scan(fp, tx, m, [](Id, const std::uint8_t*, Id) {});
        });
    };
    rejects(scan);
    {
        auto tx = store.conn->transaction(TxMode::WRITABLE);
        store.cols[fp]->insert_or_assign(key(1), std::string(fp_bytes, 'x'), tx);
        tx.commit();
    }
    scan();
    store.pinned(m, [&](const Tx* reader) {
        std::thread writer([&] {
            auto tx = store.conn->transaction(TxMode::WRITABLE);
            store.meta->insert_or_assign("input", "changed", tx);
            store.cols[fp]->insert_or_assign(key(1), "short", tx);
            tx.commit();
        });
        writer.join();
        store.one(fp, 1, reader, m, [](const std::uint8_t* v) { require(*v == 'x', "torn row"); });
        require(store.meta->find("input", *reader) == store.expected, "torn input");
    });
    rejects(scan);
    store.expected = "changed";
    rejects(scan);
#if SCREEN_BORROWED
    {
        Meter limited;
        limited.budget = mdbxc::ReadBudget({32, fp_bytes, 1, fp_bytes+4, 10});
        store.pinned(limited, [&](const Tx* tx) {
            store.one(fp, 0, tx, limited, [](const std::uint8_t*) {});
            rejects([&] { store.one(fp, 2, tx, limited, [](const std::uint8_t*) {}); });
        });
        require(limited.budget.exhausted(), "cumulative read cap");
    }
#endif
    std::cout << "controls: tie policy missing stale short concurrent-snapshot budget\n";
}

std::vector<Arm> arms(const Json& cfg, const std::string& suite) {
    std::vector<Arm> res{{"exact",Stage::exact}, {"int8",Stage::quant},
                         {"thq128",Stage::compact,128}, {"thq256",Stage::compact,256}};
    const auto n = cfg.at("n").get<Id>();
    const bool nf = cfg.at("nf").get<bool>();
    if (nf) {
        res.push_back({"bm25",Stage::bm25});
        res.push_back({"rrf",Stage::hybrid});
    }
    if (suite == "scan") return res;
    if (suite == "ref") {
        res.push_back({"exact_scalar",Stage::exact,0,Algorithm::ivf,0,0,true});
        res.push_back({"int8_scalar",Stage::quant,0,Algorithm::ivf,0,0,true});
    }
    const auto primary = cfg["bits"].get<int>() == 8 ? 64 : 8192;
    const bool grid = suite == "grid";
    std::vector<unsigned> limits{std::min(n, Id{528})};
    if (grid)
        limits = nf ? std::vector<unsigned>{128,528,1024}
                    : std::vector<unsigned>{128,528,1024,5000};
    for (auto cap : limits) {
        if (cap > n) continue;
        auto add = [&](std::string code, Algorithm alg, int depth) {
            if (suite == "ivf" && alg != Algorithm::ivf) return;
            std::string label = code + "-" + std::to_string(depth)+"-"+std::to_string(cap);
            Arm a{label, Stage::ann, 0, alg, std::size_t(depth), cap};
            res.push_back(a);
            if (suite == "ref") {
                a.name = label+"-ref";
                a.reference = true;
                res.push_back(a);
            } else if (grid || cap > 128) {
                a.name = label+"-thq";
                a.shortlist = 128;
                res.push_back(a);
            }
        };
        add("ivf", Algorithm::ivf, 65536);
        add("bank8", Algorithm::bank8, 65536);
        for (auto d : {primary,65536}) {
            if (d == 65536 && (!grid || !nf)) continue;
            add("ff16", Algorithm::ff16, d);
            add("ff32", Algorithm::ff32, d);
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
    require(action == "build" || action == "run", "unknown action");
    if (action == "build") {
        require(!ram && fs::create_directory(dir), "build into a fresh directory");
    } else if (!ram) {
        require(fs::is_regular_file(dir/"data.mdb"), "open requires existing fixture");
    }
    const auto pack = request.at("block").get<Id>();
    const auto page = request.at("page").get<int>();
    const auto manifest = Json::parse(std::ifstream(input/"manifest.json"));
    const auto n = manifest.at("n").get<Id>();
    const auto q = manifest.at("q").get<std::size_t>();
    const bool owning = request.value("owning", !SCREEN_BORROWED);
    require(owning || SCREEN_BORROWED, "unavailable substrate");
    Json report = {{"parameters", request}, {"population",n}, {"borrowed_build",SCREEN_BORROWED},
                   {"activation",false}};
    const auto start = Clock::now();
    Adc adc(load<Adc::Thresholds>(manifest.at("thresholds").get<std::string>(), dim));
    const auto transform = agent_memory::sha256("multilingual-e5-small:614241f6/unit-normalized/384");
    const auto profile = adc.profile_id(transform);
    auto fingerprint = agent_memory::sha256(manifest.dump()+std::to_string(page)+"/"+std::to_string(pack));
    Store store(n, pack, owning);
    store.expected.assign(reinterpret_cast<const char*>(fingerprint.data()), fingerprint.size());
    store.expected.append(reinterpret_cast<const char*>(profile.data()), profile.size());
    store.open(dir,page);
    report["open_us"] = elapsed(start);
    if (action == "build" || ram) {
        store.ingest(manifest,input,adc,report);
        if (!ram) {
            report["file_bytes"] = fs::file_size(dir/"data.mdb");
            return report;
        }
    }

    auto suite = request.at("suite").get<std::string>();
    auto grid = arms(manifest, suite);
    if (request.contains("only")) {
        const auto names = request.at("only").get<std::vector<std::string>>();
        grid.erase(std::remove_if(grid.begin(),grid.end(),[&](const auto& a) {
            return std::find(names.begin(),names.end(),a.name) == names.end();
        }), grid.end());
        require(!names.empty() && grid.size() == names.size(), "unknown arm");
    }
    const auto before_routes = Clock::now();
    Router route;
    if (std::any_of(grid.begin(),grid.end(),[](const auto& a){return a.stage == Stage::ann;})) {
        route.read(manifest,n);
        report["ivf"] = route.ivf.storage();
        for (auto& s : route.heads) report["heads"].push_back(s.storage());
    }
    report["route_load_us"] = elapsed(before_routes);
    report["backend"] = std::string(agent_memory::vector_similarity_backend_name(route.dot.backend()));
    std::vector<Query> queries;
    auto matrix = load<float>(manifest.at("queries").get<std::string>(), q*dim);
    for (std::size_t j = 0; j < q; ++j) {
        auto begin = matrix.begin()+j*dim;
        queries.push_back({Vector(begin,begin+dim),{}});
        if (manifest.contains("lexical"))
            queries.back().terms = manifest["lexical"]["terms"][j].get<std::vector<std::string>>();
    }
    const auto total = manifest.contains("lexical") ?
        manifest["lexical"]["total"].get<std::uint64_t>() : 0;
    Engine engine(store,route,adc,transform,total);
    const auto reps = request.at("reps").get<int>();
    const auto warm = request.at("warm").get<std::size_t>();
    const auto count = request.value("count",q);
    require(reps > 0 && reps <= 100 && count && count <= q && warm <= q, "query schedule");
    report["fields"] = {"query","hits","complete","pool","total","prepare","route","scan","final",
                        "output","records","bytes","owning","decoded","fp_dots","reused",
                        "coarse_dots","fine_dots","probes","entries","duplicates","coarse",
                        "refine","merge","model","allocations","allocated_bytes","writer_commits"};
    Background bg(store);
    if (request.value("writer",false)) bg.start();
    for (const auto& a : grid)
        for (std::size_t j = 0; j < warm; ++j) engine.run(a,queries[j]);
    report["warm_commits"] = bg.writes.load();
    for (int pass = 0; pass < reps; ++pass) {
        std::rotate(grid.begin(),grid.begin()+1,grid.end());
        for (const auto& arm : grid) {
            std::vector<Measurement> raw;
            raw.reserve(count);
            const auto writes = bg.writes.load();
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
