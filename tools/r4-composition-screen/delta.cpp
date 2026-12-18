// Private ArguAna event journal; never an Agent Memory serialization format.
#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/index/PackedTq1Pq8ScorerInternal.hpp>
#include <agent_memory/index/Thq4IntervalAdcInternal.hpp>
#include <mdbx.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using namespace agent_memory::detail;
using Id = std::uint32_t;
using Path = std::filesystem::path;
using Clock = std::chrono::steady_clock;
constexpr Id prefix = 6505, events = 9487, count = 8674, flush = 256;
constexpr Id insert = 1, update = 2, remove_row = 3;
constexpr Id dim = 384;
constexpr std::size_t header = 6 * sizeof(Id), proof = 32, compact = 160;

void require(bool ok, const char* text) {
    if(!ok) throw std::runtime_error(text);
}

void check(int rc) {
    if(rc != MDBX_SUCCESS) throw std::runtime_error(mdbx_strerror(rc));
}

double us(Clock::time_point start) {
    return std::chrono::duration<double, std::micro>(Clock::now()-start).count();
}

template<class T>
std::vector<T> load(const Path& file, std::size_t n) {
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    require(in && in.tellg() == static_cast<std::streamoff>(n*sizeof(T)), "invalid file size");
    std::vector<T> result(n);
    in.seekg(0);
    require(static_cast<bool>(in.read(reinterpret_cast<char*>(result.data()), n*sizeof(T))), "invalid file");
    return result;
}

Id number(std::string_view value, std::size_t offset = 0) {
    require(offset <= value.size() && value.size()-offset >= 4, "short word");
    Id result = 0;
    std::memcpy(&result, value.data()+offset, sizeof(result));
    return result;
}

std::string word(Id value) {
    return {reinterpret_cast<const char*>(&value), 4};
}

struct Db {
    MDBX_env* env = nullptr;

    explicit Db(const Path& dir) {
        check(mdbx_env_create(&env));
        try {
            check(mdbx_env_set_geometry(env, -1, -1, 128LL << 20, 1 << 20, -1, -1));
            check(mdbx_env_open(env, dir.string().c_str(), MDBX_ENV_DEFAULTS, 0644));
        } catch(...) {
            mdbx_env_close(env);
            throw;
        }
    }

    Db(const Db&) = delete;
    ~Db() { mdbx_env_close(env); }
};

struct Tx {
    MDBX_txn* txn = nullptr;
    MDBX_dbi dbi{};
    explicit Tx(Db& db, bool write = false) {
        check(mdbx_txn_begin(db.env, nullptr, write ? MDBX_TXN_READWRITE : MDBX_TXN_RDONLY, &txn));
        const auto rc = mdbx_dbi_open(txn, nullptr, MDBX_DB_DEFAULTS, &dbi);
        if(rc != MDBX_SUCCESS) {
            mdbx_txn_abort(txn);
            check(rc);
        }
    }
    Tx(const Tx&) = delete;
    ~Tx() { if(txn) mdbx_txn_abort(txn); }
    void commit() {
        auto* tx = txn;
        txn = nullptr;
        check(mdbx_txn_commit(tx));
    }

    std::string_view get(const std::string& key, bool optional = false) const {
        const MDBX_val k{const_cast<char*>(key.data()), key.size()};
        MDBX_val v{};
        const auto rc = mdbx_get(txn, dbi, &k, &v);
        if(optional && rc == MDBX_NOTFOUND) return {};
        check(rc);
        require(v.iov_len && v.iov_len <= 256, "unexpected record extent");
        return {static_cast<const char*>(v.iov_base), v.iov_len};
    }

    void put(const std::string& key, const std::string& data, bool upsert = false) {
        const MDBX_val k{const_cast<char*>(key.data()), key.size()};
        MDBX_val v{const_cast<char*>(data.data()), data.size()};
        check(mdbx_put(txn, dbi, &k, &v, upsert ? MDBX_UPSERT : MDBX_NOOVERWRITE));
    }

    Id seq() const {
        const auto frontier = get("F");
        require(frontier.size() == 4 && number(frontier) <= events, "invalid frontier");
        return number(frontier);
    }
};

struct Event {
    Id uid, kind;
    Id cells[4];
    float vector[dim];
};
static_assert(sizeof(Event) == header+dim*4);

struct Model {
    Thq4IntervalAdc thq;
    PackedTq1Pq8Model tq;
    const Thq4IntervalAdc::Digest transform = agent_memory::sha256(
        "intfloat/multilingual-e5-small:614241f622f53c4eeff9890bdc4f31cfecc418b3:passage:mean:l2:screen-v1");

    Model(const Path& thresholds, const Path& centres, const Path& pq)
        : thq(load<Thq4IntervalAdc::Thresholds>(thresholds, dim)),
          tq(load<float>(centres, dim*4), load<float>(pq, 8*256*48)) {}

    std::string encode(const Event& e) const {
        require(e.uid < count && e.kind >= insert && e.kind <= remove_row, "bad operation");
        const auto* src = reinterpret_cast<const char*>(&e);
        std::string row(src, header);
        const auto hash = agent_memory::sha256({src, sizeof(e)});
        row.append(reinterpret_cast<const char*>(hash.data()), proof);
        if(e.kind != remove_row) {
            require(e.cells[0] < 64 && e.cells[1] < 256 && e.cells[2] < 256 && e.cells[3] < 256,
                    "bad cell");
            const std::vector<float> v(e.vector, e.vector+dim);
            const auto code = thq.encode(v);
            const auto side = tq.encode_side(v, code);
            require(code.size() == 96 && side.size() == 64, "invalid encoder");
            row.append(reinterpret_cast<const char*>(code.data()), 96);
            row.append(reinterpret_cast<const char*>(side.data()), 64);
        }
        return row;
    }
};

// A sequence number refers to exactly one physical revision. All selectors
// and the visibility frontier move in the same commit, including tombstones.
void append(Tx& tx, Id id, const std::string& row) {
    const auto uid = number(row), kind = number(row, 4);
    const auto key = "H" + word(uid);
    const auto head = tx.get(key, true);
    require(head.empty() == (kind == insert), "unexpected prior head");
    if(!head.empty()) {
        require(head.size() == 4 && number(head) < id, "bad predecessor");
        const auto prior = tx.get("E" + word(number(head)));
        require(number(prior) == uid && number(prior, 4) != remove_row, "stale predecessor");
    }
    tx.put("E" + word(id), row);
    tx.put(key, word(id), kind != insert);
}

void write(Tx& tx, Id id, const std::string& row) {
    require(tx.seq()+1 == id, "non-contiguous publication");
    append(tx, id, row);
    tx.put("F", word(id), true);
}

void visible(const Tx& tx, Id id, const std::string& row) {
    require(tx.seq() == id && tx.get("E" + word(id)) == row &&
            tx.get("H" + word(number(row))) == word(id), "partial publication");
}

struct Sample {
    Id seq, attempted, scored;
    double elapsed;
};

// Concurrent probes measure the incremental part only (one 1..256-event
// segment). Complete base + delta quality is evaluated in the companion.
Sample probe(Db& db, const Model& model, const std::vector<float>& query) {
    auto t = Clock::now();
    const auto prepared = model.thq.prepare_routed_byte_lut(query, model.transform, Thq4IntervalAdc::routed_lut_bytes);
    require(prepared.has_value(), "bad probe query");
    Tx tx(db);
    const auto seq = tx.seq();
    require(seq > prefix, "no delta");
    const auto start = prefix+1+((seq-prefix-1)/flush)*flush;
    std::vector<agent_memory::ByteView> rows;
    for(Id j = start; j <= seq; ++j) {
        const auto row = tx.get("E" + word(j));
        const auto head = number(tx.get("H" + word(number(row))));
        require(head >= j && head <= seq, "inconsistent head under writer");
        if(head != j || number(row, 4) == remove_row) continue;
        require(row.size() == header+proof+compact, "bad delta extent");
        rows.push_back({reinterpret_cast<const std::uint8_t*>(row.data())+header+proof, 96});
    }
    if(rows.empty()) return {seq, seq-start+1, 0, us(t)};
    const auto result = Thq4IntervalAdc::score_routed_byte_lut(
        *prepared, model.thq.profile_id(model.transform), rows, flush*96);
    require(result && result->size() == rows.size() &&
            std::all_of(result->begin(), result->end(), [](float x) { return std::isfinite(x); }),
            "delta batch mismatch");
    return {seq, seq-start+1, static_cast<Id>(rows.size()), us(t)};
}

// Flat packed search under one transaction. For the concurrent control
// walk the whole UID space, including absent and tombstoned selectors.
// Record the selected version of *every* UID, not just winning rows.
void scan(Db& db, const Model& model, const std::vector<float>& queries,
          Id qi, Id skip, Id cold, std::ostream& out) {
    const auto t = Clock::now();
    const auto first = queries.begin()+qi*dim;
    const auto prepared = model.tq.prepare({first, first+dim});
    const auto scan_start = Clock::now();
    Tx read(db);
    const auto seq = read.seq();
    const auto limit = cold ? cold : count;
    require(cold ? seq == cold : seq > prefix, "wrong scan frontier");
    std::vector<Id> versions(limit), units;
    std::string base, side;
    base.reserve(limit*96);
    side.reserve(limit*64);
    units.reserve(limit);
    for(Id i = 0; i < limit; ++i) {
        const auto head = read.get("H"+word(i), !cold);
        if(head.empty()) continue;
        const auto id = number(head);
        require(head.size() == 4 && id && id <= seq && (!cold || id == i+1), "wrong live selector");
        versions[i] = id;
        const auto row = read.get("E"+word(id));
        require(number(row) == i, "unrelated revision");
        if(number(row, 4) == remove_row) {
            require(!cold && row.size() == header+proof, "invalid removal");
            continue;
        }
        require(row.size() == header+proof+compact, "bad packed row");
        if(i == skip) continue;
        units.push_back(i);
        base.append(row.data()+header+proof, 96);
        side.append(row.data()+header+proof+96, 64);
    }
    const auto scoring = Clock::now();
    const auto n = units.size();
    std::vector<double> scores(n);
    prepared.score_batch(model.tq.identity(), base, side, scores.data(), n, limit);
    std::vector<Id> ids(n);
    std::iota(ids.begin(), ids.end(), 0);
    const auto k = std::min<std::size_t>(n, 10);
    std::partial_sort(ids.begin(), ids.begin()+k, ids.end(), [&](Id a, Id b) {
        return scores[a] == scores[b] ? units[a] < units[b] : scores[a] > scores[b];
    });
    const auto gap = [](auto a, auto b) { return std::chrono::duration<double, std::micro>(b-a).count(); };
    const auto end = Clock::now();
    out << seq << ' ' << qi << ' ' << gap(t, scan_start) << ' ' << gap(scan_start, scoring)
        << ' ' << gap(scoring, end) << ' ' << gap(t, end);
    if(!cold) {
        const auto hash = agent_memory::sha256(
            {reinterpret_cast<const char*>(versions.data()), versions.size()*sizeof(Id)});
        out << ' ' << n << ' ';
        for(auto byte : hash) {
            constexpr char hex[] = "0123456789abcdef";
            out << hex[byte >> 4] << hex[byte & 15];
        }
    }
    for(std::size_t i = 0; i < k; ++i) out << ' ' << versions[units[ids[i]]]-1;
    out << '\n';
}

// Flat packed query, issued against real MDBX versions after
// startup. No fit or routing is needed to score the first document.
void cold_start(Db& db, const Model& model, const std::vector<Event>& stream,
                const std::vector<float>& queries, const Path& path) {
    std::ofstream out(path);
    Id old = 0;
    for(Id n : {1U, 16U, 128U, 512U, 1024U, 2048U}) {
        {
            Tx tx(db, true);
            for(Id i = old; i < n; ++i) append(tx, i+1, model.encode(stream[i]));
            tx.put("F", word(n), old != 0);
            tx.commit();
            old = n;
        }
        for(Id qi = 0; qi < 64; ++qi) scan(db, model, queries, qi, count, n, out);
    }
    require(static_cast<bool>(out.flush()), "cold output failed");
}

void bootstrap(Db& db, const Model& model, const std::vector<Event>& stream) {
    Tx tx(db, true);
    for(Id i = 1; i <= prefix; ++i) append(tx, i, model.encode(stream[i-1]));
    tx.put("F", word(prefix));
    tx.commit();
}

void interrupt(Db& db, const Model& model, const std::vector<Event>& stream, bool after) {
    Tx tx(db, true);
    const Id id = prefix+5; // First replacement.
    const auto row = model.encode(stream[id-1]);
    write(tx, id, row);
    if(after) tx.commit();
    std::_Exit(after ? 22 : 21); // No stack unwinding or close.
}

void exercise(const Path& dir, Db& db, const Model& model, const std::vector<Event>& stream,
              const std::vector<float>& query, const std::vector<Id>& skip) {
    std::ofstream timings(dir / "ops.txt"), read(dir / "read.txt");
    std::atomic<int> pinned{0};
    std::atomic<bool> stop{false};
    std::exception_ptr failure;
    std::thread reader([&] {
        try {
            // Pin the original publication before the first insert.
            {
                Tx old(db);
                require(old.seq() == prefix && old.get("E"+word(prefix+1), true).empty(), "original frontier");
                pinned = 1;
                while(!stop.load() && pinned == 1) std::this_thread::yield();
                require(old.seq() == prefix && old.get("E"+word(prefix+1), true).empty(), "pinned old read");
            }
            Id qi = 0;
            while(!stop.load()) {
                if(!skip.empty()) {
                    scan(db, model, query, qi, skip[qi], 0, read);
                    qi = (qi+1)%64;
                    continue;
                }
                const auto p = probe(db, model, query);
                read << p.seq << ' ' << p.attempted << ' ' << p.scored << ' ' << p.elapsed << '\n';
            }
        } catch(...) {
            failure = std::current_exception();
            pinned = -1;
        }
    });
    try {
        while(pinned == 0) std::this_thread::yield();
        require(pinned == 1, "reader failed to pin");
        for(Id i = prefix+1; i <= events; ++i) {
            const auto& e = stream[i-1];
            const auto start = Clock::now();
            const auto row = model.encode(e);
            const auto t = Clock::now();
            Tx wr(db, true);
            write(wr, i, row);
            struct MDBX_txn_info info{};
            check(mdbx_txn_info(wr.txn, &info, false));
            wr.commit();
            const auto committed = Clock::now();
            if(i == prefix+1) pinned = 2;
            visible(Tx(db), i, row);
            const auto end = Clock::now();
            const auto gap = [](auto a, auto b) { return std::chrono::duration<double, std::micro>(b-a).count(); };
            timings << i << ' ' << e.kind << ' ' << gap(start, t) << ' ' << gap(t, committed)
                    << ' ' << gap(committed, end) << ' ' << gap(start, end)
                    << ' ' << row.size()+5+9+5 << ' ' << info.txn_space_dirty << '\n';
        }
    } catch(...) {
        stop = true;
        reader.join();
        throw;
    }
    stop = true;
    reader.join();
    if(failure) std::rethrow_exception(failure);
    require(timings.flush() && read.flush(), "measurement output failed");
}

void batch(const Path& dir, Db& db, const Model& model, const std::vector<Event>& stream) {
    std::ofstream out(dir / "batches.txt");
    for(Id lo = prefix; lo < events; lo += 32) {
        const Id end = std::min(events, lo+32);
        const auto start = Clock::now();
        std::vector<std::string> rows;
        std::size_t puts = 5;
        for(Id j = lo; j < end; ++j) {
            rows.push_back(model.encode(stream[j]));
            puts += rows.back().size()+14;
        }
        const auto begin = Clock::now();
        Tx writer(db, true);
        require(writer.seq() == lo, "stale batch frontier");
        for(Id j = lo; j < end; ++j) append(writer, j+1, rows[j-lo]);
        writer.put("F", word(end), true);
        struct MDBX_txn_info info{};
        check(mdbx_txn_info(writer.txn, &info, false));
        writer.commit();
        const auto latency = us(begin);
        Tx reader(db);
        visible(reader, end, rows.back());
        for(Id j = lo; j < end; ++j)
            require(reader.get("E"+word(j+1)) == rows[j-lo], "partial batch");
        out << lo << ' ' << end << ' ' << latency << ' ' << us(start) << ' ' << puts
            << ' ' << info.txn_space_dirty << '\n';
    }
    require(static_cast<bool>(out.flush()), "batch report failure");
}

void audit(Db& db, const Model& model, const std::vector<Event>& stream, Id expected, const Path& output) {
    Tx tx(db);
    require(tx.seq() == expected && tx.get("E"+word(expected+1), true).empty(), "recovery frontier");
    std::ofstream file;
    if(!output.empty()) file.open(output, std::ios::binary);
    std::array<Id, count> latest{};
    for(Id i = 1; i <= expected; ++i) {
        const auto row = tx.get("E"+word(i));
        const auto& e = stream[i-1];
        require(row == model.encode(e), "unexpected recovered version");
        latest[e.uid] = i;
        if(!output.empty()) file.write(row.data(), row.size());
    }
    for(Id i = 0; i < count; ++i) {
        const auto h = tx.get("H"+word(i), true);
        require(latest[i] ? h == word(latest[i]) : h.empty(), "wrong recovered selector");
    }
    if(!output.empty()) require(static_cast<bool>(file.flush()), "dump failed");
}

} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 9, "expected mode dir thresholds centroids pq events queries skip");
        const std::string mode(argv[1]);
        const Path dir(argv[2]);
        const auto stream = load<Event>(argv[6], events);
        const Model model(argv[3], argv[4], argv[5]);
        if(mode == "run" || mode == "full" || mode == "init" || mode == "batch" || mode == "cold") {
            require(std::filesystem::create_directory(dir), "requires fresh directory");
            Db db(dir);
            if(mode == "cold") {
                cold_start(db, model, stream, load<float>(argv[7], 1401*dim), dir / "cold.txt");
                return 0;
            }
            bootstrap(db, model, stream);
            if(mode == "init") {
                for(Id i = prefix+1; i < prefix+5; ++i) {
                    Tx tx(db, true);
                    write(tx, i, model.encode(stream[i-1]));
                    tx.commit();
                }
                return 0;
            }
            if(mode == "batch") {
                batch(dir, db, model, stream);
            } else {
                auto query = load<float>(argv[7], 1401*dim);
                std::vector<Id> skip;
                if(mode == "full") skip = load<Id>(argv[8], 64);
                else query.resize(dim);
                exercise(dir, db, model, stream, query, skip);
            }
        } else {
            require(std::filesystem::is_directory(dir), "missing original database");
            Db db(dir);
            if(mode == "before" || mode == "after") interrupt(db, model, stream, mode == "after");
            require(mode == "prior" || mode == "next", "unknown mode");
            audit(db, model, stream, prefix+(mode == "prior" ? 4 : 5), {});
            return 0;
        }
        Db reopened(dir);
        audit(reopened, model, stream, events, dir / "dump");
        return 0;
    } catch(const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
