// Isolated MDBX mechanism experiment. Keys, page shape and marker bytes are
// private to this process; never open a product environment with this tool.
#include <agent_memory/domain/ByteView.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <mdbx.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using Bytes = agent_memory::ByteBuffer;
using View = agent_memory::ByteView;
using Digest = std::array<std::uint8_t, 32>;
using Id = std::uint32_t;
using Clock = std::chrono::steady_clock;
using Trace = std::vector<Id>;
constexpr Id maximum = 1000001;
constexpr Id layers = 2;
constexpr Id ref_width = 36;
constexpr Id widths[layers] = {96, 64};

void require(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}
void check(int rc) {
    if(rc != MDBX_SUCCESS) throw std::runtime_error(mdbx_strerror(rc));
}
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
View view(const Bytes& data) { return {data.data(), data.size()}; }
void append(Bytes& out, Id x) {
    for(int s = 24; s >= 0; s -= 8) out.push_back(static_cast<std::uint8_t>(x >> s));
}
Id number(const std::uint8_t* src) {
    Id n = 0;
    for(int i = 0; i < 4; ++i) n = (n << 8) | src[i];
    return n;
}
void feed(agent_memory::Sha256Accumulator& sha, View bytes) {
    sha.update({reinterpret_cast<const char*>(bytes.data), bytes.size});
}
Digest hash(const Bytes& key, View data) {
    agent_memory::Sha256Accumulator sha;
    feed(sha, view(key));
    feed(sha, data);
    return sha.finish();
}
struct Ref { Id epoch; Digest digest; };
void encode(Bytes& out, const Ref& ref) {
    append(out, ref.epoch);
    out.insert(out.end(), ref.digest.begin(), ref.digest.end());
}
Ref decode(View data, Id slot, Id latest) {
    require(slot < data.size / ref_width, "bad reference slot");
    const auto* p = data.data + slot * ref_width;
    Ref ref{number(p), {}};
    require(ref.epoch && ref.epoch <= latest, "future or zero block epoch");
    std::copy_n(p + 4, ref.digest.size(), ref.digest.begin());
    return ref;
}

struct Shape {
    Id capacity, fanout, incarnation = 42, profile = 17, layout = 2, group = 1;
    // Leave the single-slot domain unchanged. The high byte describes
    // packing; the low byte describes the schema or the physical layout.
    Id tag(Id version) const { return version | ((group - 1) << 8); }
    Id count(Id level) const {
        Id n = (capacity + group - 1) / group;
        for(Id i = 0; i < level; ++i) n = (n + fanout - 1) / fanout;
        return n;
    }
    Id height() const {
        require(capacity >= 2 && capacity <= maximum && fanout >= 2 &&
                (fanout <= 512 || (fanout == capacity && group == 1)) &&
                (layout == 2 || (layout == 1 && group == 1)) && group < capacity &&
                (group == 1 || group == 2 || group == 4 || group == 8 || group == 64), "invalid shape");
        Id level = 1;
        while(count(level) > 1) ++level;
        return level;
    }
    std::size_t width(Id layer, Id level, Id index) const {
        require(layer < layers && level <= height() && index < count(level), "address outside shape");
        if(level == 0) return (widths[layer] + 1) * std::min(group, capacity - index * group);
        return ref_width * std::min(fanout, count(level - 1) - index * fanout);
    }
    // Generation is NOT in the immutable block identity. The physical block
    // epoch is retained on reuse. Every edge authenticates epoch and hash.
    Bytes identity(Id epoch, Id layer, Id level, Id index) const {
        Bytes k;
        k.reserve(32);
        for(Id n : {incarnation, profile, tag(1), epoch, level ? Id{2} : Id{1}, layer, level, index})
            append(k, n);
        if(group != 1) {
            append(k, capacity);
            append(k, fanout);
        }
        return k;
    }
    // Same physical address space, alternate key ordering for append locality.
    // The logical hash still binds the original family, level and index.
    Bytes key(Id epoch, Id layer, Id level, Id index) const {
        if(layout == 1) return identity(epoch, layer, level, index);
        require(layout == 2 && level <= height(), "invalid layout or depth");
        std::uint64_t end = std::uint64_t(index) + 1;
        const Id leaves = count(0);
        for(Id i = 0; i < level && end < leaves; ++i) end *= fanout;
        Bytes k;
        k.reserve(32);
        for(Id n : {incarnation, profile, tag(layout), epoch, layer,
                    static_cast<Id>(std::min<std::uint64_t>(leaves, end)), level, index})
            append(k, n);
        return k;
    }
};
struct Seal {
    Id generation;
    std::array<Ref, layers> roots{};
    Bytes encode_root(const Shape& shape) const {
        Bytes out;
        for(Id n : {shape.tag(shape.layout), shape.incarnation, shape.profile,
                    shape.capacity, shape.fanout, generation}) append(out, n);
        for(const auto& ref : roots) encode(out, ref);
        return out;
    }
};
const Bytes active_key{0};

struct Env {
    std::shared_ptr<MDBX_env> env;
    explicit Env(const std::filesystem::path& dir, bool inspect = false) {
        MDBX_env* raw = nullptr;
        check(mdbx_env_create(&raw));
        env.reset(raw, [](MDBX_env* handle) { mdbx_env_close(handle); });
        if(!inspect) check(mdbx_env_set_geometry(raw, -1, -1, 1500LL << 20, 1 << 20, -1, -1));
        check(mdbx_env_open(raw, dir.string().c_str(), inspect ? MDBX_RDONLY : MDBX_ENV_DEFAULTS, 0644));
    }
    Env(const Env&) = delete;
};
struct Tx {
    MDBX_txn* txn = nullptr;
    MDBX_dbi dbi{};
    const Env& owner;
    explicit Tx(Env& db, bool write = false) : owner(db) {
        check(mdbx_txn_begin(db.env.get(), nullptr, write ? MDBX_TXN_READWRITE : MDBX_TXN_RDONLY, &txn));
        const auto rc = mdbx_dbi_open(txn, nullptr, MDBX_DB_DEFAULTS, &dbi);
        if(rc != MDBX_SUCCESS) { mdbx_txn_abort(txn); check(rc); }
    }
    Tx(const Tx&) = delete;
    ~Tx() { if(txn) mdbx_txn_abort(txn); }
    void commit() { check(mdbx_txn_commit(std::exchange(txn, nullptr))); }
    View get(const Bytes& key) const {
        const MDBX_val k{const_cast<std::uint8_t*>(key.data()), key.size()};
        MDBX_val v{};
        check(mdbx_get(txn, dbi, &k, &v));
        return {static_cast<const std::uint8_t*>(v.iov_base), v.iov_len};
    }
    void put(const Bytes& key, const Bytes& data, MDBX_put_flags_t flags = MDBX_NOOVERWRITE) {
        const MDBX_val k{const_cast<std::uint8_t*>(key.data()), key.size()};
        MDBX_val v{const_cast<std::uint8_t*>(data.data()), data.size()};
        check(mdbx_put(txn, dbi, &k, &v, flags));
    }
};

// Bounded synthetic code oracle. State 0 is an authenticated tombstone.
Bytes row(Id layer, Id ordinal, Id state) {
    Bytes out(widths[layer] + 1);
    if(!state) return out;
    out.front() = 1;
    Id bits = (layer + 1) * 0x9e3779b9u ^ ordinal ^ (state << 26);
    for(std::size_t i = 1; i < out.size(); ++i) {
        bits = bits * 1664525u + 1013904223u;
        out[i] = static_cast<std::uint8_t>(bits >> 24);
    }
    return out;
}
Bytes initial_leaf(const Shape& s, Id layer, Id index) {
    const Id first = index * s.group;
    if(s.group == 1) return row(layer, first, first + 1 < s.capacity ? 1 : 0);
    Bytes out;
    out.reserve(s.width(layer, 0, index));
    for(Id i = first; i < std::min(first + s.group, s.capacity); ++i) {
        const auto data = row(layer, i, i + 1 < s.capacity ? 1 : 0);
        out.insert(out.end(), data.begin(), data.end());
    }
    return out;
}
struct Work {
    std::uint64_t metadata = 0, payload = 0, reads = 0, writes = 0, bytes_written = 0;
    std::uint64_t remaining = std::numeric_limits<std::uint64_t>::max();
    void read(bool meta, std::size_t amount) {
        require(amount <= remaining, "byte budget");
        remaining -= amount;
        ++reads;
        (meta ? metadata : payload) += amount;
    }
    void write(Tx& tx, const Bytes& key, const Bytes& data, MDBX_put_flags_t flags = MDBX_NOOVERWRITE) {
        tx.put(key, data, flags);
        ++writes;
        bytes_written += key.size() + data.size();
    }
};
bool equal(View actual, const Bytes& expected) {
    return actual.size == expected.size() && std::equal(expected.begin(), expected.end(), actual.data);
}
void pin(const Tx& tx, const Shape& s, const Seal& approved, Work& w) {
    const auto stored = tx.get(active_key);
    const auto expected = approved.encode_root(s);
    w.read(true, stored.size);
    require(equal(stored, expected), "selector does not match independent approval");
}
View verified(const Tx& tx, const Shape& s, Id layer, Id level, Id slot, const Ref& ref, Work& w) {
    const auto k = s.key(ref.epoch, layer, level, slot);
    const auto value = tx.get(k);
    require(value.size == s.width(layer, level, slot), "bad page width");
    w.read(level != 0, value.size);
    require(hash(s.identity(ref.epoch, layer, level, slot), value) == ref.digest, "block digest mismatch");
    return value;
}

// Strict certification streams the entire shape, including its reserved
// slot, without allocating an ordinal list proportional to capacity.
void verify_all(const Tx& tx, const Shape& s, const Seal& root, Work& w) {
    const auto visit = [&](const auto& self, Id layer, Id level, Id index, const Ref& ref) -> void {
        const auto data = verified(tx, s, layer, level, index, ref, w);
        if(!level) {
            require(equal(data, initial_leaf(s, layer, index)), "wrong build population");
            return;
        }
        for(Id j = 0; j < data.size / ref_width; ++j)
            self(self, layer, level - 1, index * s.fanout + j, decode(data, j, ref.epoch));
    };
    for(Id l = 0; l < layers; ++l) visit(visit, l, s.height(), 0, root.roots[l]);
}

// Sorted requests share verified ancestors without an unbounded page cache.
// The visitor queues recursion by range, not by declared byte lengths.
using It = Trace::const_iterator;
template<class Visit>
void walk(const Tx& tx, const Shape& s, Id layer, Id level, Id index, const Ref& ref,
          It first, It end, Work& w, const Visit& visit) {
    const auto value = verified(tx, s, layer, level, index, ref, w);
    if(!level) {
        const Id stride = widths[layer] + 1;
        for(; first != end; ++first) {
            require(*first / s.group == index && *first < s.capacity, "wrong leaf");
            const auto* data = value.data + (*first % s.group) * stride;
            require(data[0] <= 1, "invalid state");
            visit(layer, *first, View{data, stride});
        }
        return;
    }
    Id span = s.group;
    for(Id i = 1; i < level; ++i) span *= s.fanout;
    while(first != end) {
        const Id child = *first / span;
        const auto limit = (child + 1) * span;
        const auto next = span == 1 ? first + 1 : std::lower_bound(first, end, limit);
        walk(tx, s, layer, level - 1, child, decode(value, child % s.fanout, ref.epoch),
             first, next, w, visit);
        first = next;
    }
}

template<class Visit>
void query(const Tx& tx, const Shape& s, const Seal& root, const Trace& trace,
           Id layer_count, bool batch, Work& w, const Visit& visit) {
    const auto depth = s.height();
    require(layer_count && layer_count <= layers && !trace.empty() && trace.size() <= s.capacity &&
            trace.back() < s.capacity &&
            std::adjacent_find(trace.begin(), trace.end(), std::greater_equal<Id>{}) == trace.end(), "bad trace");
    pin(tx, s, root, w);
    for(Id l = 0; l < layer_count; ++l) {
        if(batch) walk(tx, s, l, depth, 0, root.roots[l], trace.begin(), trace.end(), w, visit);
        else for(auto it = trace.begin(); it != trace.end(); ++it)
            walk(tx, s, l, depth, 0, root.roots[l], it, it + 1, w, visit);
    }
}

MDBX_stat stats(const Tx& tx) {
    MDBX_stat result{};
    check(mdbx_dbi_stat(tx.txn, tx.dbi, &result, sizeof(result)));
    return result;
}
struct Stage {
    Seal root{1};
    Work write;
    double longest_writer_ms = 0;
    std::uint64_t peak_kv = 0, batches = 0, over_limit = 0, digest_space = 0;
};
constexpr Id stage_limit = 512 * 1024;
constexpr Id count_limit = 4096;

std::size_t stage_budget(std::size_t bytes, bool flat) {
    require(flat || bytes <= stage_limit, "block exceeds stage budget");
    return std::max<std::size_t>(stage_limit, bytes);
}

Stage stage(Env& db, const Shape& s, bool cut_after_first = false) {
    Stage staged;
    const auto depth = s.height();
    std::optional<Tx> tx;
    Clock::time_point started;
    std::uint64_t bytes = 0, records = 0;
    const auto finish = [&] {
        if(!tx) return;
        tx->commit();
        if(cut_after_first) std::_Exit(72);
        tx.reset();
        staged.longest_writer_ms = std::max(staged.longest_writer_ms, elapsed(started));
        staged.peak_kv = std::max(staged.peak_kv, bytes);
        staged.over_limit += bytes > stage_limit;
        ++staged.batches;
        bytes = records = 0;
    };

    // Postorder: one partial page per level; no next or previous digest level.
    // Parent buffers contain only owned digests, never transaction views.
    const auto build = [&](const auto& self, Id layer, Id level, Id index, std::uint64_t live) -> Ref {
        const auto width = s.width(layer, level, index);
        const auto key = s.key(1, layer, level, index);
        const bool flat = s.fanout == s.capacity && level == 1;
        const auto size = key.size() + width;
        const auto limit = stage_budget(size, flat);
        Bytes data;
        if(!level) data = initial_leaf(s, layer, index);
        else {
            data.reserve(width);
            live += data.capacity();
            staged.digest_space = std::max(staged.digest_space, live);
            const auto first = index * s.fanout;
            for(Id i = 0; i < width / ref_width; ++i)
                encode(data, self(self, layer, level - 1, first + i, live));
        }
        require(data.size() == width, "wrong staged width");
        if(records == count_limit || bytes + size > stage_limit) finish();
        if(!tx) {
            started = Clock::now();
            tx.emplace(db, true);
        }
        staged.write.write(*tx, key, data);
        bytes += size;
        ++records;
        require(bytes <= limit && (bytes <= stage_limit || records == 1) && records <= count_limit, "stage cap");
        return {1, hash(s.identity(1, layer, level, index), view(data))};
    };
    for(Id l = 0; l < layers; ++l) {
        staged.root.roots[l] = build(build, l, depth, 0, 0);
        finish();
    }
    return staged;
}

// A weak reference to this opening, never the address of a reusable
// owner. A saved observation must not keep the database open.
struct Fence {
    std::weak_ptr<MDBX_env> opening;
    std::uint64_t modified = 0;

    bool matches(const Tx& tx) const {
        return opening.lock() == tx.owner.env && modified && stats(tx).ms_mod_txnid == modified;
    }
};
struct Certification {
    Fence stage;
    Bytes approved;
};

std::uint64_t verify_stage(const Tx& tx, const Shape& s, const Seal& root, Work& w) {
    std::uint64_t expected = 0;
    for(Id level = 0; level <= s.height(); ++level) expected += layers * s.count(level);
    const auto stat = stats(tx);
    // Dedicated, initially empty DBI. Exact independent enumeration plus
    // cardinality excludes both surplus keys and same-count substitution.
    require(root.generation == 1 && stat.ms_entries == expected, "incomplete or extra stage");
    verify_all(tx, s, root, w);
    return stat.ms_mod_txnid;
}

// Only a committed view can mint a certificate for use in a later writer.
Certification certify(Env& db, const Shape& s, const Seal& root, Work& w) {
    return {{db.env, verify_stage(Tx(db), s, root, w)}, root.encode_root(s)};
}

enum class Finish { Commit, Abort, CutBeforeCommit };

// The only write in a newly opened transaction. A DBI modification stamp
// alone is neither a generation identity nor evidence about uncommitted puts.
Fence activate(Env& db, const Shape& s, const Seal& root,
               const Certification& proof, Work& w, Finish finish = Finish::Commit) {
    Tx writer(db, true);
    require(proof.stage.matches(writer) && proof.approved == root.encode_root(s),
            "stage changed after verification");
    const auto id = mdbx_txn_id(writer.txn);
    w.write(writer, active_key, proof.approved);
    if(finish == Finish::CutBeforeCommit) std::_Exit(72);
    if(finish != Finish::Commit) return {};
    writer.commit();
    return {db.env, id};
}

Ref revise(Tx& tx, const Shape& s, Id layer, Id level, Id index, const Ref& ref,
           Id ordinal, Id state, Id epoch, Work& w) {
    const auto value = verified(tx, s, layer, level, index, ref, w);
    // Detach the entire authenticated extent before any nested write.
    Bytes next(value.data, value.data + value.size);
    if(!level) {
        require(ordinal / s.group == index && ordinal < s.capacity, "wrong update leaf");
        const auto replacement = row(layer, ordinal, state);
        const auto offset = (ordinal % s.group) * replacement.size();
        std::copy(replacement.begin(), replacement.end(), next.begin() + offset);
    } else {
        Id child = ordinal / s.group;
        for(Id i = 1; i < level; ++i) child /= s.fanout;
        const auto slot = child % s.fanout;
        const auto prior = decode(value, slot, ref.epoch);
        const auto replacement = revise(tx, s, layer, level - 1, child, prior, ordinal, state, epoch, w);
        Bytes replacement_bytes;
        encode(replacement_bytes, replacement);
        std::copy(replacement_bytes.begin(), replacement_bytes.end(), next.begin() + slot * ref_width);
    }
    const auto key = s.key(epoch, layer, level, index);
    w.write(tx, key, next);
    return {epoch, hash(s.identity(epoch, layer, level, index), view(next))};
}

// Fence every committed change to this dedicated DBI, including an
// out-of-band same-count replacement of an unvisited row.
Seal edit(Env& db, const Shape& s, const Seal& root, Id ordinal, Id state, Work& w,
          Fence& fence, Finish finish = Finish::Commit) {
    Tx tx(db, true);
    require(fence.matches(tx), "unaccounted write");
    require(ordinal < s.capacity && state <= 3 && root.generation < UINT32_MAX, "invalid mutation");
    pin(tx, s, root, w);
    const auto depth = s.height();
    std::uint64_t expected = 1 + std::uint64_t(root.generation - 1) * layers * (depth + 1);
    for(Id level = 0; level <= depth; ++level) expected += layers * s.count(level);
    require(stats(tx).ms_entries == expected, "extra or missing record before update");
    Seal next{root.generation + 1};
    for(Id l = 0; l < layers; ++l)
        next.roots[l] = revise(tx, s, l, depth, 0, root.roots[l], ordinal, state, next.generation, w);
    require(stats(tx).ms_entries == expected + layers * (depth + 1), "wrong delta size");
    w.write(tx, active_key, next.encode_root(s), MDBX_UPSERT);
    if(finish == Finish::CutBeforeCommit) std::_Exit(72);
    if(finish == Finish::Commit) {
        const auto id = mdbx_txn_id(tx.txn);
        tx.commit();
        fence.modified = id;
    }
    return next;
}

struct Scratch {
    std::filesystem::path dir;
    explicit Scratch(const std::filesystem::path& parent)
        : dir(parent / ("mdbx-probe-" + std::to_string(Clock::now().time_since_epoch().count()))) {
        require(std::filesystem::create_directory(dir), "fresh directory required");
    }
    ~Scratch() {
        std::error_code ec;
        for(const auto* name : {"mdbx.dat", "mdbx.lck"}) std::filesystem::remove(dir / name, ec);
        std::filesystem::remove(dir, ec);
    }
};
template<class F> void refuses(F run, const char* message) {
    try { run(); } catch(const std::runtime_error&) { return; }
    throw std::runtime_error(message);
}
void expect_state(const Tx& tx, const Shape& s, const Seal& root, Id index, Id state) {
    Work w;
    query(tx, s, root, Trace{index}, layers, true, w, [state](Id l, Id i, View v) {
        require(equal(v, row(l, i, state)), "incorrect state");
    });
}

// A partial tail with two live rows and the reserved slot. A request
// must authenticate even an unrequested neighbour in the same leaf.
void grouped_controls() {
    const Shape s{67, 8, 42, 17, 2, 4};
    auto other = s;
    other.group = 3;
    refuses([&] { other.height(); }, "invalid grouping accepted");
    other.group = 2;
    require(s.identity(1, 0, 0, 0) != other.identity(1, 0, 0, 0), "ambiguous leaf identity");
    Scratch scratch(".");
    Env db(scratch.dir);
    const auto base = stage(db, s).root;
    Work w;
    const auto proof = certify(db, s, base, w);
    refuses([&] { activate(db, other, base, proof, w); }, "group substitution accepted");
    auto fence = activate(db, s, base, proof, w);
    Seal latest{};
    {
        Tx old(db);
        latest = std::async(std::launch::async, [&] {
            Work cost;
            return edit(db, s, base, 65, 2, cost, fence);
        }).get();
        verify_all(old, s, base, w);
    }
    {
        Tx fresh(db);
        expect_state(fresh, s, latest, 64, 1);
        expect_state(fresh, s, latest, 65, 2);
        expect_state(fresh, s, latest, 66, 0);
        refuses([&] { pin(fresh, other, latest, w); }, "different grouping approved");
    }
    Tx broken(db, true);
    const auto key = s.key(2, 0, 0, 16);
    const auto prior = broken.get(key);
    Bytes corrupt(prior.data, prior.data + prior.size);
    corrupt[1] ^= 1;
    broken.put(key, corrupt, MDBX_UPSERT);
    refuses([&] { expect_state(broken, s, latest, 65, 2); }, "sibling not authenticated");
}

// Reuse the exact storage of the C++ owner. Neither an equal DBI stamp
// nor identical approved bytes can authorize a different opening.
void reopening_controls() {
    const Shape s{67, 8};
    Scratch first("."), second(".");
    std::optional<Env> db(std::in_place, first.dir);
    const auto root = stage(*db, s).root;
    Work w;
    const auto saved = certify(*db, s, root, w);
    const auto place = &*db;
    db.emplace(second.dir);
    auto other = s;
    other.profile++;
    const auto replacement = stage(*db, other).root;
    const auto fresh = certify(*db, other, replacement, w);
    require(&*db == place && saved.stage.modified == fresh.stage.modified && saved.approved != fresh.approved,
            "different-stage control did not reproduce address and stamp");
    refuses([&] { activate(*db, s, root, saved, w, Finish::Abort); }, "cross-store approval accepted");
    auto fence = activate(*db, other, replacement, fresh, w);
    db.emplace(second.dir);
    expect_state(Tx(*db), other, replacement, 2, 1);
    require(stats(Tx(*db)).ms_mod_txnid == fence.modified, "edit control changed stamp");
    const auto writes = w.writes;
    refuses([&] { edit(*db, other, replacement, 2, 2, w, fence, Finish::Abort); },
            "edit fence reused after reopen");
    db.emplace(first.dir);
    require(stats(Tx(*db)).ms_mod_txnid == saved.stage.modified, "approval control changed stamp");
    refuses([&] { activate(*db, s, root, saved, w, Finish::Abort); }, "reopened approval accepted");
    require(w.writes == writes, "reopen rejection happened after a write");
    const auto renewed = certify(*db, s, root, w);
    activate(*db, s, root, renewed, w);
    expect_state(Tx(*db), s, root, 2, 1);
}

void controls() {
    const Shape s{67, 8};
    require(stage_budget(stage_limit, false) == stage_limit, "wrong exact batch");
    refuses([&] { stage_budget(stage_limit + 1, false); }, "short stage budget");
    refuses([&] { stage_budget(32 + ref_width * maximum, false); }, "flat stage passed");
    Scratch sandbox(".");
    Stage staged;
    {
        Env db(sandbox.dir);
        staged = stage(db, s);
        require(staged.digest_space <= s.height() * s.fanout * ref_width, "staged full digest level");
    }
    const auto& base = staged.root;
    Seal last{};
    {
        Env db(sandbox.dir);
        Work w;
        refuses([&] { pin(Tx(db), s, base, w); }, "interrupted stage was visible");
        const auto certified = certify(db, s, base, w);
        const auto key = s.key(1, 0, 0, 2);
        for(int variant = 0; variant < 5; ++variant) {
            Tx tx(db, true);
            MDBX_val k{const_cast<std::uint8_t*>(key.data()), key.size()};
            if(variant <= 1) check(mdbx_del(tx.txn, tx.dbi, &k, nullptr));
            if(variant == 1 || variant == 2) tx.put(s.key(1, 0, 0, 67), row(0, 2, 1));
            if(variant == 3) tx.put(key, row(0, 3, 1), MDBX_UPSERT);
            if(variant == 4) tx.put(s.key(1, 1, 1, 2), {1}, MDBX_UPSERT);
            refuses([&] { verify_stage(tx, s, base, w); }, "malformed staged set accepted");
        }
        {
            Tx tx(db, true);
            tx.put(key, row(0, 2, 1), MDBX_UPSERT);
            tx.put(key, row(0, 2, 2), MDBX_UPSERT);
            tx.put(key, row(0, 2, 1), MDBX_UPSERT);
            tx.commit();
        }
        refuses([&] { activate(db, s, base, certified, w); }, "ABA stage accepted");
        const auto fresh = certify(db, s, base, w);
        auto forged = base;
        forged.roots[1].digest.back() ^= 1;
        refuses([&] { activate(db, s, forged, fresh, w); }, "unverified root accepted");
        auto different = s;
        different.layout = 1;
        refuses([&] { activate(db, different, base, fresh, w); }, "different layout accepted");
        different = s;
        different.profile++;
        refuses([&] { activate(db, different, base, fresh, w); }, "different profile accepted");
        const auto abandoned = activate(db, s, base, fresh, w, Finish::Abort);
        require(!abandoned.modified && abandoned.opening.expired(), "aborted activation returned a fence");
        refuses([&] { pin(Tx(db), s, base, w); }, "aborted activation visible");
        auto fence = activate(db, s, base, fresh, w);
        edit(db, s, base, 2, 2, w, fence, Finish::Abort);
        {
            Tx old(db);
            expect_state(old, s, base, 2, 1);
            last = std::async(std::launch::async, [&db, &s, &base, &fence] {
                Work counts;
                return edit(db, s, base, 2, 2, counts, fence);
            }).get();
            expect_state(old, s, base, 2, 1);
        }
        refuses([&] { edit(db, s, base, 2, 1, w, fence); }, "stale writer accepted");
        expect_state(Tx(db), s, last, 2, 2);
        for(Id state : {0, 1}) {
            last = edit(db, s, last, 2, state, w, fence);
            expect_state(Tx(db), s, last, 2, state);
        }
        {
            Tx tx(db, true);
            tx.put(s.key(1, 0, 0, 60), row(0, 60, 2), MDBX_UPSERT);
            tx.commit();
        }
        refuses([&] { edit(db, s, last, 2, 2, w, fence); }, "foreign write ignored");
        refuses([&] { expect_state(Tx(db), s, last, 60, 1); }, "unrelated replacement accepted");
    }
    {
        Env db(sandbox.dir);
        Work exact;
        const Trace trace{0, 2, 65, 66};
        const auto sink = [](Id, Id, View) {};
        auto read = [&](const Tx& tx, Work& w) { query(tx, s, last, trace, layers, true, w, sink); };
        read(Tx(db), exact);
        Work short_budget;
        short_budget.remaining = exact.metadata + exact.payload - 1;
        refuses([&] { read(Tx(db), short_budget); }, "short budget accepted");
        Work right;
        right.remaining = exact.metadata + exact.payload;
        read(Tx(db), right);
        require(!right.remaining, "wrong budget");
        for(const auto& key : {s.key(1, 0, 0, 65), s.key(4, 0, 1, 0), s.key(4, 1, 0, 2), active_key}) {
            Tx tx(db, true);
            auto v = tx.get(key);
            Bytes corrupt(v.data, v.data + v.size);
            corrupt.back() ^= 1;
            tx.put(key, corrupt, MDBX_UPSERT);
            refuses([&] { read(tx, exact); }, "corrupt proof accepted");
        }
        auto foreign = s;
        foreign.incarnation++;
        refuses([&] { pin(Tx(db), foreign, last, exact); }, "different incarnation");
        auto stale = last;
        stale.roots[1] = base.roots[1];
        refuses([&] { pin(Tx(db), s, stale, exact); }, "mixed generation approved");
    }
}

// The parent supplies a fresh working directory per subprocess pair.
// Only the cutting process creates or writes the fixture.
constexpr const char* cut_dir = "mdbx-cut-fixture";
constexpr Shape cut_shape{67, 8}, paired_shape{67, 8, 42, 17, 2, 2};
// Only for the disposable, single-edit tree. This is not a GC policy.
// Drop exactly the superseded path, then show that a shared sibling
// cannot be dropped. Never resume the append-only edit protocol here.
void pinned_retirement() {
    Scratch scratch(".");
    Env db(scratch.dir);
    const auto s = cut_shape;
    const auto base = stage(db, s).root;
    Work w;
    const auto proof = certify(db, s, base, w);
    auto fence = activate(db, s, base, proof, w);
    Seal latest{};
    const auto erase = [](Tx& tx, const Bytes& key) {
        const MDBX_val k{const_cast<std::uint8_t*>(key.data()), key.size()};
        check(mdbx_del(tx.txn, tx.dbi, &k, nullptr));
    };
    {
        Tx old(db);
        verify_all(old, s, base, w);
        latest = std::async(std::launch::async, [&] {
            Work cost;
            const auto next = edit(db, s, base, 2, 2, cost, fence);
            Tx tx(db, true);
            for(Id l = 0; l < layers; ++l) {
                Id index = 2;
                for(Id level = 0; level <= s.height(); ++level) {
                    erase(tx, s.key(1, l, level, index));
                    index /= s.fanout;
                }
            }
            tx.commit();
            return next;
        }).get();
        pin(old, s, base, w);
        verify_all(old, s, base, w);
    }
    {
        Tx fresh(db);
        require(stats(fresh).ms_entries == 159, "obsolete path retained");
        for(Id i = 0; i < s.capacity; ++i)
            expect_state(fresh, s, latest, i, i == 66 ? 0 : (i == 2 ? 2 : 1));
    }
    Tx broken(db, true);
    erase(broken, s.key(1, 0, 0, 3));
    refuses([&] { expect_state(broken, s, latest, 3, 1); }, "retired live sibling");
}

void cut(const std::string& phase, const Shape& s) {
    require(std::filesystem::create_directory(cut_dir), "new fixture required");
    Env db(cut_dir);
    Work w;
    const auto root = stage(db, s, phase == "stage").root;
    const auto proof = certify(db, s, root, w);
    auto fence = activate(db, s, root, proof, w,
                          phase == "pre-activate" ? Finish::CutBeforeCommit : Finish::Commit);
    if(phase == "post-activate") std::_Exit(72);
    edit(db, s, root, 2, 2, w, fence, phase == "pre-edit" ? Finish::CutBeforeCommit : Finish::Commit);
    if(phase == "post-edit") std::_Exit(72);
    throw std::runtime_error("unexpected cut");
}

void recover(const std::string& phase, const Shape& s) {
    Env db(cut_dir, true);
    Tx tx(db);
    const auto count = stats(tx).ms_entries;
    // Independent counts: 67 + 9 + 2 + 1 records per layer or
    // 34 + 5 + 1 for pairs. An edit adds one path in each layer.
    const auto per_layer = s.group == 1 ? 79u : 40u;
    const auto edit_records = s.group == 1 ? 8u : 6u;
    const bool partial = phase == "partial", changed = phase == "changed";
    const bool active = changed || phase == "base";
    require(active || partial || phase == "sealed", "unexpected expectation");
    const auto expected = partial ? per_layer : 2 * per_layer + active + (changed ? edit_records : 0u);
    require(count == expected, "wrong recovered count");
    if(!active) {
        const MDBX_val key{const_cast<std::uint8_t*>(active_key.data()), active_key.size()};
        MDBX_val value{};
        require(mdbx_get(tx.txn, tx.dbi, &key, &value) == MDBX_NOTFOUND, "premature activation");
        if(partial) return;
    }

    // Rebuild an independent approval from the known original population,
    // never from the selector or any receipt in the interrupted environment.
    Scratch fresh(".");
    Env clean(fresh.dir);
    auto root = stage(clean, s).root;
    Work w;
    if(!active) {
        verify_stage(tx, s, root, w);
        return;
    }
    if(changed) {
        const auto proof = certify(clean, s, root, w);
        auto fence = activate(clean, s, root, proof, w);
        const auto swapped = edit(clean, s, root, 3, 2, w, fence, Finish::Abort);
        refuses([&] { pin(tx, s, swapped, w); }, "matching count hid wrong changed slot");
        root = edit(clean, s, root, 2, 2, w, fence);
    }
    for(Id i = 0; i < s.capacity; ++i)
        expect_state(tx, s, root, i, i == 66 ? 0 : (changed && i == 2 ? 2 : 1));
}

Trace sample(Id population, Id n, bool local) {
    Trace ids(n);
    if(local) std::iota(ids.begin(), ids.end(), (population - n) / 2);
    else {
        // Reproducible, one sample per stratum. No corpus-sized scratch.
        std::mt19937 rng(714);
        for(Id i = 0; i < n; ++i) {
            const auto lo = std::uint64_t(i) * population / n;
            const auto hi = std::uint64_t(i + 1) * population / n;
            ids[i] = static_cast<Id>(lo + rng() % (hi - lo));
        }
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

void emit(std::ostream& out, const Shape& s, const char* operation, Id n, Id layer_count,
          bool local, bool batch, Id repeat, const Work& w, double ms, std::uint64_t size,
          double max_writer, std::uint64_t checksum) {
    out << s.capacity - 1 << ',' << s.fanout << ',' << operation << ',' << n << ',' << layer_count
        << ',' << local << ',' << batch << ',' << repeat << ',' << w.metadata << ',' << w.payload
        << ',' << w.reads << ',' << w.writes << ',' << w.bytes_written << ',' << ms << ',' << size
        << ',' << max_writer << ',' << checksum << '\n';
    out.flush();
    require(out.good(), "report write failed");
}

void bench(const std::filesystem::path& path, const Shape& s, std::ostream& out) {
    Scratch scratch(path);
    const auto size = [&] { return std::filesystem::file_size(scratch.dir / "mdbx.dat"); };
    auto start = Clock::now();
    Stage staged;
    {
        Env db(scratch.dir);
        staged = stage(db, s);
    }
    const auto built = elapsed(start);
    emit(out, s, "stage", s.capacity, layers, false, true, 0, staged.write, built,
         size(), staged.longest_writer_ms, staged.peak_kv);
    emit(out, s, s.layout == 1 ? "digest_space" : "postorder_space", s.height(), layers, false, true, 0, {}, 0, size(), 0, staged.digest_space);
    const auto selector = staged.root.encode_root(s);
    std::ofstream root_file(path / ("selector-" + std::to_string(s.fanout)), std::ios::binary);
    root_file.write(reinterpret_cast<const char*>(selector.data()), static_cast<std::streamsize>(selector.size()));
    require(root_file.flush().good(), "cannot record selector");
    emit(out, s, "chunks", static_cast<Id>(staged.batches), layers, false, true, 0, {}, 0, size(), 0, staged.over_limit);
    Env db(scratch.dir);
    // Compare the same strict build certification under writer and reader;
    // abort the first activation so the second sees identical rows.
    Work in_writer;
    start = Clock::now();
    {
        Tx tx(db, true);
        verify_stage(tx, s, staged.root, in_writer);
        in_writer.write(tx, active_key, staged.root.encode_root(s));
    }
    auto duration = elapsed(start);
    emit(out, s, "writer_rollback", s.capacity, layers, false, true, 0, in_writer, duration, size(), duration, 0);
    Work phased;
    start = Clock::now();
    const auto witness = certify(db, s, staged.root, phased);
    duration = elapsed(start);
    emit(out, s, "certify", s.capacity, layers, false, true, 0, phased, duration, size(), 0, 0);
    start = Clock::now();
    Work published;
    auto fence = activate(db, s, staged.root, witness, published);
    duration = elapsed(start);
    emit(out, s, "activate", s.capacity, layers, false, true, 0, published, duration, size(), duration, 0);

    const Id n = s.capacity - 1;
    for(Id count : {Id{128}, Id{5000}, n}) for(bool local : {false, true}) {
        if(count == n && !local) continue;
        const auto ids = sample(n, count, local);
        if((s.fanout == s.capacity || s.fanout == 4) && count != n) {
            std::ofstream trace(path / ("ids-" + std::to_string(count) + (local ? "-local" : "-spread")));
            for(auto id : ids) trace << id << '\n';
            trace.flush();
            require(trace.good(), "trace write failed");
        }
        for(Id used : {1, 2}) {
            std::uint64_t oracle = 0;
            for(Id l = 0; l < used; ++l) for(auto i : ids) oracle += row(l, i, 1).back();
            for(bool batch : {true, false}) {
                // No 36-MB rehash per row: that arm has no inclusion proof.
                if(!batch && (count == n || s.fanout == s.capacity)) continue;
                for(Id r = 0; r <= (count == n ? 1u : 4u); ++r) {
                    Work w;
                    std::uint64_t sum = 0;
                    start = Clock::now();
                    query(Tx(db), s, staged.root, ids, used, batch, w,
                          [&sum](Id, Id, View data) { sum += data.data[data.size - 1]; });
                    duration = elapsed(start);
                    require(oracle == sum, "readback mismatch");
                    emit(out, s, "read", count, used, local, batch, r, w, duration, size(), 0, sum);
                }
            }
        }
    }

    auto root = staged.root;
    for(Id state : {1, 2, 0}) {
        Work work;
        start = Clock::now();
        root = edit(db, s, root, n, state, work, fence);
        duration = elapsed(start);
        expect_state(Tx(db), s, root, n, state);
        const auto visible = elapsed(start);
        emit(out, s, state == 1 ? "insert" : state == 2 ? "replace" : "delete",
             1, layers, false, true, 0, work, visible, size(), duration, 0);
    }
    const auto ids = sample(n, 128, false);
    // At 1M the flat baseline retains 72 MB more per edit. Compare
    // four matched triples on every arm, then cover 28 more triples
    // only on paged arms, staying inside the same map-size ceiling.
    for(Id r = 0; r < (s.fanout == s.capacity ? 4u : 32u); ++r) {
        const auto ordinal = ids[2 + ((r * 9) % 32) * 4];
        for(Id state : {2, 0, 1}) {
            Work work;
            start = Clock::now();
            root = edit(db, s, root, ordinal, state, work, fence);
            duration = elapsed(start);
            expect_state(Tx(db), s, root, ordinal, state);
            const auto visible = elapsed(start);
            emit(out, s, state == 1 ? "reinsert" : state == 2 ? "overwrite" : "tombstone",
                 1, layers, false, true, r, work, visible, size(), duration, ordinal);
        }
    }
    // A dense post-edit check follows both old and revised branches.
    // The test prefix and the spare slot must be back at their original values.
    Work checked;
    start = Clock::now();
    {
        Tx tx(db);
        pin(tx, s, root, checked);
        verify_all(tx, s, root, checked);
    }
    emit(out, s, "post_edit", s.capacity, layers, false, true, 0, checked, elapsed(start), size(), 0, 0);
}
} // namespace

int main(int argc, char** argv) try {
    if(argc == 3) {
        const std::string op = argv[1];
        if(op == "cut" || op == "cut-paired") cut(argv[2], op == "cut" ? cut_shape : paired_shape);
        if(op == "recover" || op == "recover-paired") {
            recover(argv[2], op == "recover" ? cut_shape : paired_shape);
            return 0;
        }
    }
    if(argc == 2 && std::string(argv[1]) == "controls") {
        controls();
        reopening_controls();
        pinned_retirement();
        grouped_controls();
        return 0;
    }
    const bool grouped = argc == 5 && std::string(argv[3]) == "--group";
    require((argc == 3 || (argc == 4 && std::string(argv[3]) == "--level-keys") || grouped) &&
            (std::string(argv[1]) == "1m" || std::string(argv[1]) == "smoke"),
            "usage: compact_generation_probe {smoke|1m} NEW_OUTPUT_DIR [--level-keys | --group 1|2|4|8|64]");
    Id group = 1;
    if(grouped) {
        group = 0;
        for(Id g : {1, 2, 4, 8, 64}) if(std::to_string(g) == argv[4]) group = g;
        require(group, "invalid group");
    }
    const auto path = std::filesystem::path(argv[2]);
    require(std::filesystem::create_directory(path), "output directory must be new");
    std::ofstream out(path / "measurements.csv");
    out << "population,fanout,op,n,layers,local,batch,repeat,metadata,payload,reads,writes,"
           "write_bytes,ms,file_bytes,writer_ms,checksum\n";
    const Id capacity = std::string(argv[1]) == "1m" ? maximum : 8193;
    const Trace fans = grouped ? Trace{4, 8} : Trace{capacity, 8, 32, 128, 512};
    for(Id fan : fans) {
        std::cout << "fanout " << fan << ", group " << group << std::endl;
        Shape s{capacity, fan};
        s.group = group;
        if(argc == 4) s.layout = 1;
        bench(path, s, out);
    }
    return 0;
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
