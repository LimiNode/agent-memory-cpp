#include <agent_memory/infrastructure/mdbx/MdbxCompactDirectoryInternal.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include "../../support/allocation_failure.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <utility>

using namespace agent_memory;
using namespace agent_memory::compact_directory;

namespace {

void require(bool ok, const char* msg) {
    if(!ok) throw std::runtime_error(msg);
}

template<class Fn>
void refuse(Fn f) {
    try { f(); } catch(const std::exception&) { return; }
    throw std::runtime_error("invalid operation accepted");
}

std::string code(Id layer, Id ordinal) {
    return std::string(layer ? 64 : 96, static_cast<char>(ordinal % 251));
}

Layout layout() {
    return {sha256("index-v1"), sha256("db-A"), 8195, 3,
        {{sha256("coarse"), 96, 2}, {sha256("fine"), 64, 4}}};
}

using Kv = mdbxc::KeyValueTable<std::string, std::string>;
using Mode = mdbxc::TransactionMode;
const std::string table_name = "trial_compact_directory_exp1";

struct Scratch {
    std::filesystem::path dir;
    Scratch() {
        dir = std::filesystem::temp_directory_path() / ("managed_compact_" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        require(std::filesystem::create_directory(dir), "unique scratch");
    }
    std::string path() const { return (dir / "directory.db").string(); }
    ~Scratch() {
        std::error_code ec;
        std::filesystem::remove(dir / "directory.db", ec);
        std::filesystem::remove(dir / "directory.db-lck", ec);
        std::filesystem::remove(dir, ec);
    }
};

void evidence_controls() {
    Scratch disk;
    auto ctx = MdbxStorageContext::open(disk.path());
    auto repeated = layout();
    repeated.layers[1].representation = repeated.layers[0].representation;
    refuse([&] { Directory invalid(ctx, "trial", repeated); });
    Directory store(ctx, "trial", layout());
    Kv raw(ctx->connection(), table_name);
    Work w;
    // The producer can stream from a separately maintained source. Do not
    // hold the single MDBX writer across arbitrary source callbacks.
    Kv marker(ctx->connection(), "other_owner");
    refuse([&] {
        store.stage([&](Id l, Id i) {
            if(l == 0 && i == 2) {
                marker.insert_or_assign("producer", "committed");
                throw std::runtime_error("interrupted producer");
            }
            return code(l, i);
        }, w);
    });
    require(marker.find("producer") == "committed" && raw.empty(),
            "producer joined a failed staging batch");
    const auto staged = store.stage([&](Id l, Id i) {
        if(l == 0 && i == 2) marker.insert_or_assign("stream", "live");
        return code(l, i);
    }, w);
    require(marker.find("stream") == "live", "producer could not write");
    require(w.largest_batch <= 512 * 1024 && w.batches > 1, "unbounded stage");
    auto wrong = staged;
    wrong.roots[1].digest[5] ^= 0x80;
    refuse([&] { store.certify(wrong, code, w); });
    refuse([&] {
        store.certify(staged, [](Id l, Id i) { return code(l, i == 54 ? 55 : i); }, w);
    });
    auto proof = store.certify(staged, code, w);
    raw.insert_or_assign("extra", "one");
    refuse([&] { store.activate(proof); });
    refuse([&] { store.certify(staged, code, w); });
    raw.erase("extra");
    const auto fresh = store.certify(staged, code, w);
    const auto current = store.activate(fresh);
    refuse([&] { store.activate(fresh); });
    require(current.generation == 1, "invalid initial generation");
}

void tampering_controls() {
    Scratch disk;
    auto ctx = MdbxStorageContext::open(disk.path());
    Directory store(ctx, "trial", layout());
    Kv raw(ctx->connection(), table_name);
    Work w;
    auto submitted = store.stage(code, w);
    const auto original = submitted;
    const auto proof = store.certify(submitted, [&](Id l, Id i) {
        if(l == 1 && i == 17) submitted.roots.front().digest[1] ^= 1;
        return code(l, i);
    }, w);
    const auto approved = store.activate(proof);
    require(approved.roots.front().digest == original.roots.front().digest,
            "mutable input substituted a certified root");

    Cache cache(65536);
    std::string key, payload;
    const auto lookup = [&] {
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        return store.read(tx, approved, 0, {0, 1}, budget, w, &cache);
    };
    require(lookup() == code(0, 0) + code(0, 1) && cache.entries(), "cold cache");
    {
        std::vector<Id> slots;
        std::string expected;
        const auto capacity = layout().capacity;
        for(Id i = 0; i < capacity; ++i) {
            slots.push_back(i);
            expected += code(0, i);
        }
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        {
            std::string probe;
            {
                ScopedGate count_only(0);
                probe.reserve(expected.size());
            }
            require(probe.capacity() >= expected.size() && g_gate.largest >= expected.size(),
                    "std::string allocation not observed");
        }
        for(const auto leaves : {0U, 1U}) {
            mdbxc::ReadLimits limits;
            limits.max_bytes = 124 + leaves * (52 + 192);
            mdbxc::ReadBudget shortfall(limits);
            Work attempt;
            try {
                ScopedGate count_only(0);
                (void)store.read(tx, approved, 0, slots, shortfall, attempt, &cache);
                throw std::logic_error("partial read returned");
            } catch(const std::runtime_error&) {
                require(shortfall.exhausted() && shortfall.usage().bytes == limits.max_bytes &&
                        attempt.reads == leaves, "unexpected refusal");
            }
            std::cerr << "admitted leaves " << leaves << ", largest allocation " << g_gate.largest << '\n';
            require(g_gate.largest && g_gate.largest < 65536, "reserved unverified output");
        }
        mdbxc::ReadBudget funded({});
        require(store.read(tx, approved, 0, slots, funded, w) == expected, "full retry");
    }
    {
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        const auto status = raw.for_each_prefix_view({}, budget, [&](auto k, auto v) {
            if(v.size == 192 && key.empty()) {
                key.assign(reinterpret_cast<const char*>(k.data), k.size);
                payload.assign(reinterpret_cast<const char*>(v.data), v.size);
            }
            return true;
        }, tx);
        require(status == mdbxc::ReadStatus::Complete && payload == code(0, 0) + code(0, 1),
                "missing physical leaf");
    }
    auto corrupted = payload;
    corrupted[0] ^= 1;
    raw.insert_or_assign(key, corrupted);
    refuse([&] { (void)lookup(); });
    refuse([&] { (void)store.revalidate(approved, w); });
    raw.erase(key);
    refuse([&] { (void)lookup(); });
    raw.insert_or_assign(key, payload);
    require(lookup() == payload, "restored exact leaf");
}

void consecutive_edits() {
    Scratch disk;
    auto ctx = MdbxStorageContext::open(disk.path());
    auto shape = layout();
    shape.capacity = 193;
    shape.retained = 257;
    Directory store(ctx, "series", shape);
    Kv foreign(ctx->connection(), "observer");
    Work w;
    const auto staged = store.stage(code, w);
    const auto stale = store.certify(staged, code, w);
    foreign.insert_or_assign("unrelated", "gap");
    refuse([&] { (void)store.activate(stale); });
    auto now = store.activate(store.certify(staged, code, w));
    for(Id i = 0; i != 256; ++i) {
        Work change;
        const auto old_publication = now.publication;
        const auto replacement = code(0, 40 + i);
        const auto prior_side = now.roots[1];
        now = store.replace(now, 0, {replacement, code(1, 0)}, change);
        require(now.publication > old_publication && now.generation == i + 2 &&
                now.roots[1].digest == prior_side.digest && now.roots[1].epoch == 1,
                "generation ordering or reuse");
        require(change.reads < 12 && change.writes < 12, "non-local update");
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        require(store.read(tx, now, 0, {0}, budget, w) == replacement, "series value");
    }
}

void visibility_controls() {
    Scratch disk;
    Work w;
    Seal initial{}, updated{};
    const std::vector<Id> ids{0, 7, 8194};
    const std::string expected = code(0, 0) + code(0, 7) + code(0, 8194);
    {
        // A map resize can itself require draining all Windows readers.
        // Keep this test about MVCC, not dynamic mapping policy.
        mdbxc::Config config;
        config.pathname = disk.path();
        config.relative_to_exe = false;
        config.no_subdir = true;
        config.max_dbs = kDefaultMdbxMaxDbs;
        config.size_now = config.size_lower = 16 * 1024 * 1024;
        auto ctx = MdbxStorageContext::attach(mdbxc::Connection::create(config));
        Directory store(ctx, "trial", layout());
        const auto staged = store.stage(code, w);
        initial = store.activate(store.certify(staged, code, w));
        auto reader = ctx->connection()->transaction(Mode::READ_ONLY);
        Cache cache(65536);
        mdbxc::ReadBudget budget({});
        require(store.read(reader, initial, 0, ids, budget, w, &cache) == expected, "initial");
        const auto start = w.reads;
        require(store.read(reader, initial, 0, ids, budget, w, &cache) == expected &&
                w.hits && w.reads - start == 3, "cache must still read all leaves");
        refuse([&] { (void)store.read(reader, initial, 0, {7, 7}, budget, w); });
        refuse([&] { (void)store.read(reader, initial, 0, {7, 0}, budget, w); });
        refuse([&] { (void)store.read(reader, initial, 0, {8195}, budget, w); });
        mdbxc::ReadLimits limits;
        limits.max_bytes = 520;
        mdbxc::ReadBudget tight(limits);
        refuse([&] { (void)store.read(reader, initial, 0, ids, tight, w, &cache); });
        std::exception_ptr failure;
        std::promise<void> done;
        auto finished = done.get_future();
        std::thread editor([&] {
            try {
                Work edit;
                updated = store.replace(initial, 7, {code(0, 9), code(1, 7)}, edit);
                require(edit.writes < 12 && edit.reads < 12, "non-local change");
            } catch(...) { failure = std::current_exception(); }
            done.set_value();
        });
        if(finished.wait_for(std::chrono::seconds(90)) != std::future_status::ready) {
            reader.commit();
            editor.join();
            throw std::runtime_error("point edit stalled with pinned reader");
        }
        editor.join();
        if(failure) std::rethrow_exception(failure);
        require(updated.generation == 2 && updated.roots[1].epoch == 1, "unrelated layer");
        require(store.read(reader, initial, 0, ids, budget, w, &cache) == expected, "lost pin");
        refuse([&] { (void)store.read(reader, updated, 0, ids, budget, w); });
        reader.commit();
        refuse([&] { (void)store.read(reader, initial, 0, ids, budget, w); });
        refuse([&] { store.replace(initial, 7, {code(0, 3), code(1, 7)}, w); });
    }
    auto ctx = MdbxStorageContext::open(disk.path());
    Directory store(ctx, "trial", layout());
    mdbxc::ReadBudget budget({});
    {
        auto reader = ctx->connection()->transaction(Mode::READ_ONLY);
        require(store.read(reader, updated, 0, ids, budget, w) ==
                code(0, 0) + code(0, 9) + code(0, 8194), "reopen");
        require(store.read(reader, updated, 1, {7}, budget, w) == code(1, 7), "layer bleed");
        refuse([&] { (void)store.read(reader, initial, 0, ids, budget, w); });
    }
    Kv other(ctx->connection(), "other");
    other.insert_or_assign("unrelated", "gap");
    refuse([&] { store.replace(updated, 3, {code(0, 9), code(1, 9)}, w); });
    Cache warm(65536);
    const auto probe = [&](const Seal& seal) {
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget limit({64, 4096, 32, 8192, 32});
        Work sample;
        const auto row = store.read(tx, seal, 0, {3}, limit, sample, &warm);
        require(row == code(0, 3) && limit.usage().probes == sample.reads + 1,
                "read bypassed selector or changed bytes");
        return std::make_pair(sample, limit.usage().bytes);
    };
    const auto cold = probe(updated);
    const auto hot = probe(updated);
    require(cold.first.hits == 0 && hot.first.hits > 0 && hot.first.reads == 1 &&
            cold.second > hot.second, "cache must only remove interior page reads");
    Work refresh;
    const auto admitted = store.revalidate(updated, refresh);
    require(refresh.writes == 1 && refresh.reads > 0 && admitted.generation == updated.generation &&
            admitted.publication > updated.publication, "revalidation must publish exactly one selector");
    // Equal roots and generation cannot justify reuse across a new selector.
    refuse([&] { (void)probe(updated); });
    const auto reset = probe(admitted);
    require(reset.first.hits == 0 && reset.first.reads == cold.first.reads &&
            reset.second == cold.second && probe(admitted).second == hot.second,
            "revalidation carried a stale cache across publications");
    refuse([&] { store.replace(admitted, 3, {code(0, 9)}, w); });
    Work aborted;
    refuse([&] { store.replace(admitted, 3, {code(0, 9), ""}, aborted); });
    require(aborted.writes > 0 && probe(admitted).second == hot.second,
            "failed second layer did not exercise rollback of the first");
    // The failed edit must not consume the next block keys or generation.
    const auto third = store.replace(admitted, 3, {code(0, 9), code(1, 9)}, w);
    require(third.generation == 3 && third.roots[0].epoch == 3 &&
            third.roots[1].epoch == 3, "layer bundle torn");
    {
        auto check = ctx->connection()->transaction(Mode::READ_ONLY);
        for(Id layer : {0U, 1U})
            require(store.read(check, third, layer, {3}, budget, w) == code(layer, 9),
                    "layer bundle stale");
    }
    refuse([&] { store.replace(third, 1, {code(0, 3), code(1, 3)}, w); });
}

// Optional measurement. A read, a republished selector and a point update
// have different progress conditions. Never count unrelated errors as gaps.
void continuous_writer_benchmark(bool fail_writer, bool burst) {
    using Clock = std::chrono::steady_clock;
    const auto ms = [](auto start) {
        return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    };
    Scratch disk;
    mdbxc::Config config;
    config.pathname = disk.path();
    config.relative_to_exe = false;
    config.no_subdir = true;
    config.max_dbs = kDefaultMdbxMaxDbs;
    config.size_now = config.size_lower = 16 * 1024 * 1024;
    auto ctx = MdbxStorageContext::attach(mdbxc::Connection::create(config));
    auto shape = layout();
    shape.capacity = 193;
    shape.retained = 257;
    Directory store(ctx, "benchmark", shape);
    Kv foreign(ctx->connection(), "benchmark_writer");
    Work initial;
    auto seal = store.activate(store.certify(store.stage(code, initial), code, initial));
    std::atomic<bool> stop{false};
    std::atomic<unsigned> commits{0};
    std::vector<double> accepted, refused, cold, warm;
    unsigned overlaps = 0, crossings = 0, streak = 0, longest = 0;
    std::uint64_t cold_bytes = 0, warm_bytes = 0, scanned = 0;
    const std::vector<Id> ids{0, 7, 192};
    auto writer = std::async(std::launch::async, [&] {
        while(!stop.load()) {
            require(!fail_writer, "injected writer failure");
            foreign.insert_or_assign("tick", std::to_string(commits.load() + 1));
            ++commits;
            if(!burst) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    });
    try {
        const auto await_commit = [&](unsigned before) {
            const auto deadline = Clock::now() + std::chrono::seconds(30);
            while(commits.load() == before) {
                if(writer.wait_for(std::chrono::milliseconds(1)) == std::future_status::ready) {
                    writer.get();
                    throw std::runtime_error("writer stopped early");
                }
                require(Clock::now() < deadline, "no writer progress");
            }
        };
        await_commit(0);
        for(unsigned attempt = 0; attempt < 128; ++attempt) {
            auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
            const auto before = commits.load();
            Cache cache(65536);
            const auto probe = [&](bool cached) {
                Work w;
                mdbxc::ReadBudget budget({});
                const auto started = Clock::now();
                const auto data = store.read(tx, seal, 0, ids, budget, w, &cache);
                (cached ? warm : cold).push_back(ms(started));
                require(data == code(0, 0)+code(0, 7)+code(0, 192) &&
                        (cached ? w.hits && w.reads == ids.size() : !w.hits),
                        "wrong pinned bytes or cache work");
                return budget.usage().bytes;
            };
            cold_bytes += probe(false);
            // The first commit could have finished before acquiring this pin
            // but not yet incremented its counter. Require a second one.
            if(attempt % 16 == 0) {
                await_commit(before);
                await_commit(commits.load());
            }
            warm_bytes += probe(true);
            tx.commit();
            const auto after_read = commits.load();
            crossings += after_read != before;

            Work work;
            const auto prior = commits.load();
            const auto started = Clock::now();
            try {
                auto next = store.revalidate(seal, work);
                accepted.push_back(ms(started));
                require(next.generation == seal.generation && next.publication > seal.publication &&
                        work.writes == 1, "invalid revalidation");
                seal = std::move(next);
                streak = 0;
            } catch(const CommitGap&) {
                refused.push_back(ms(started));
                require(work.writes == 0, "gap published a selector");
                longest = std::max(longest, ++streak);
            }
            const auto after_refresh = commits.load();
            overlaps += after_refresh != prior;
            scanned += work.reads;
            std::cout << std::setprecision(10) << "attempt," << attempt << ',' << before << ','
                      << after_read << ',' << prior << ',' << after_refresh << ',' << cold.back()
                      << ',' << warm.back() << ',' << work.writes << ',' << work.reads << ','
                      << work.values << ',' << (work.writes ? accepted.back() : refused.back()) << '\n';
        }
    } catch(...) {
        stop = true;
        if(writer.valid()) writer.get();
        throw;
    }
    stop = true;
    writer.get();
    require(crossings >= 8 && cold_bytes > warm_bytes && accepted.size()+refused.size() == 128,
            "incomplete writer evidence");

    // Progress after quiescence is not equivalent to progress under contention.
    Work recovery;
    const auto fresh = store.revalidate(seal, recovery);
    Work edit;
    const auto changed = store.replace(fresh, 7, {code(0, 9), code(1, 7)}, edit);
    auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
    mdbxc::ReadBudget budget({});
    Work verify;
    require(changed.generation == fresh.generation + 1 &&
            changed.roots[1].epoch == fresh.roots[1].epoch &&
            store.read(tx, changed, 0, {7}, budget, verify) == code(0, 9) &&
            store.read(tx, changed, 1, {7}, budget, verify) == code(1, 7),
            "failed to recover after writer stopped");
    std::cout << std::fixed << std::setprecision(4)
              << "continuous_writer burst=" << burst << " commits=" << commits.load()
              << " read_crossings=" << crossings << " revalidation_crossings=" << overlaps
              << " accepted=" << accepted.size() << " refused=" << refused.size()
              << " longest_gap=" << longest << " blocks_checked=" << scanned
              << " cold_bytes=" << cold_bytes << " warm_bytes=" << warm_bytes
              << " recovery_reads=" << recovery.reads << " edit_writes=" << edit.writes;

    const auto report = [](const char* name, std::vector<double>& times) {
        std::sort(times.begin(), times.end());
        for(unsigned p : {50U, 95U, 99U}) {
            std::cout << ' ' << name << "_p" << p << "_ms=";
            if(times.empty()) std::cout << "NA";
            else std::cout << times[(p*times.size()+99)/100-1];
        }
    };
    report("pinned_cold", cold);
    report("pinned_warm", warm);
    report("republish", accepted);
    report("gap", refused);
    std::cout << '\n';
}

// The parent retains the approved seal outside the interrupted database.
void crash_case(const std::string& phase, const std::string& path) {
    auto ctx = MdbxStorageContext::open(path);
    auto shape = layout();
    shape.capacity = 4099;
    Directory store(ctx, "trial", shape);
    Kv raw(ctx->connection(), table_name);
    Work w;
    if(phase == "absent") {
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        require(!raw.contains("selector", tx) && !raw.empty(tx), "published partial stage");
        return;
    }
    if(phase == "read") {
        Seal approved{};
        unsigned byte;
        std::cin >> approved.generation >> approved.publication;
        approved.roots.resize(2);
        for(auto& d : approved.layout) {
            require(bool(std::cin >> byte) && byte <= 255, "layout");
            d = static_cast<std::uint8_t>(byte);
        }
        for(auto& root : approved.roots) {
            std::cin >> root.epoch;
            for(auto& d : root.digest) {
                require(bool(std::cin >> byte) && byte <= 255, "root");
                d = static_cast<std::uint8_t>(byte);
            }
        }
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        require(store.read(tx, approved, 0, {3}, budget, w) == code(0, approved.generation == 2 ? 19 : 3)
             && store.read(tx, approved, 1, {4}, budget, w) == code(1, 4), "lost committed seal");
        return;
    }
    const auto staged = store.stage([&](Id l, Id i) {
        if(phase == "stage" && w.batches && i > 100 && l == 1) std::_Exit(42);
        return code(l, i);
    }, w);
    const auto proof = store.certify(staged, code, w);
    if(phase == "certified") std::_Exit(42);
    auto approved = store.activate(proof);
    if(phase == "edited") approved = store.replace(approved, 3, {code(0, 19), code(1, 3)}, w);
    std::cout << approved.generation << ' ' << approved.publication;
    for(auto byte : approved.layout) std::cout << ' ' << unsigned(byte);
    for(const auto& root : approved.roots) {
        std::cout << ' ' << root.epoch;
        for(auto byte : root.digest) std::cout << ' ' << unsigned(byte);
    }
    std::cout << std::endl;
    std::_Exit(42);
}

} // namespace

int main(int argc, char** argv) try {
    if(argc == 3) {
        crash_case(argv[1], argv[2]);
        return 0;
    }
    if(argc == 2 && (std::string(argv[1]) == "--writer-benchmark" ||
                     std::string(argv[1]) == "--writer-burst" ||
                     std::string(argv[1]) == "--writer-failure")) {
        continuous_writer_benchmark(std::string(argv[1]) == "--writer-failure",
                                    std::string(argv[1]) == "--writer-burst");
        return 0;
    }
    tampering_controls();
    evidence_controls();
    visibility_controls();
    consecutive_edits();
    std::cout << "managed compact directory: PASS\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
