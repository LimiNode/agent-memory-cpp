// Linux synthetic control: single transaction, no MDBX calls outside the owner.
// This is neither a library patch nor a persistent checkpoint format.
#define main archived_interval_cli
#include "current_interval_probe.cpp"
#undef main
#include <sys/resource.h>
#include <thread>
#include <ctime>
#include <exception>

namespace {
struct Raw {
    am::ByteView k, v;
};
struct Operation {
    Id g = 0;
    Key k, affected, retained;
    int type = -1;
};
struct Cursor {
    MDBX_cursor* ptr = nullptr;
    explicit Cursor(Read& read) { checked(mdbx_cursor_open(read.txn.handle(), read.events, &ptr)); }
    Cursor(const Cursor&) = delete;
    ~Cursor() { mdbx_cursor_close(ptr); }
};

std::vector<Raw> scan(Read& read) {
    const auto count = read.profile.generation + read.profile.revision_count;
    require(count <= 262144 - read.rows, "unbounded journal");
    std::vector<Raw> out;
    out.reserve(count);
    Cursor cursor(read);
    MDBX_val k{}, v{};
    auto rc = mdbx_cursor_get(cursor.ptr, &k, &v, MDBX_FIRST);
    while(rc == MDBX_SUCCESS) {
        require(out.size() < count && k.iov_len == (out.size() < read.profile.revision_count ? 26 : 10) &&
            v.iov_len && v.iov_len <= 256 * kMiB - read.total, "unexpected physical row");
        read.total += v.iov_len;
        ++read.rows;
        out.push_back({{static_cast<const std::uint8_t*>(k.iov_base), k.iov_len},
                       {static_cast<const std::uint8_t*>(v.iov_base), v.iov_len}});
        rc = mdbx_cursor_get(cursor.ptr, &k, &v, MDBX_NEXT);
    }
    require(rc == MDBX_NOTFOUND && out.size() == count, "short journal");
    return out;
}

void decode(const cd::Profile& profile, const std::vector<Raw>& rows,
            std::vector<Operation>& ops, std::vector<Key>& generation, unsigned threads) {
    require(threads && threads <= 16 && rows.size() == profile.generation + profile.revision_count,
        "work partition");
    // All output slots are addressed by physical position, never by untrusted row IDs.
    std::vector<std::exception_ptr> errors(threads);
    const auto worker = [&](unsigned t) {
        try {
            const auto prefix = cd::value_digest_prefix(profile, cd::TableKind::Events);
            const auto stream = conversation();
            const auto owner = access();
            // Interleave medium blocks because revisions cost more than generation rows.
            for(std::size_t start = t * 128; start < rows.size(); start += threads * 128) {
                for(std::size_t i = start; i < std::min(start + 128, rows.size()); ++i) {
                    const auto& r = rows[i];
                    const auto value = cd::unwrap_value(profile, cd::TableKind::Events, r.k, r.v,
                        cd::kMaxPhysicalBytes, nullptr, &prefix);
                    if(i >= profile.revision_count) {
                        auto g = i - profile.revision_count + 1;
                        require(cd::decode_generation_key(r.k) == g, "non-contiguous journal");
                        auto row = cd::decode_generation_row(value);
                        require(row.conversation == stream, "wrong generation stream");
                        if(g == 1) {
                            require(!row.entry && row.kind == cd::GenerationKind::Create, "creation");
                        } else {
                            require(row.entry.has_value() && row.kind == (row.entry->second.value() == 1 ?
                                cd::GenerationKind::Import : cd::GenerationKind::Correction), "generation tag");
                            generation[g] = {row.entry->first.value(), row.entry->second.value()};
                        }
                        continue;
                    }
                    const auto id = cd::decode_revision_key(r.k);
                    const auto row = cd::decode_revision_row_view(value);
                    auto& op = ops[i];
                    op.g = row.generation;
                    op.k = {id.entry.value(), id.revision.value()};
                    require(op.g >= 2 && op.g <= profile.generation && id.conversation == stream.id &&
                        op.k.rev && op.k.rev <= profile.quotas.revisions_per_entry &&
                        (op.k.rev == 1 ? !row.receipt : row.receipt &&
                         row.receipt->previous_revision.value() == op.k.rev - 1), "revision");
                    auto e = am::deserialize_conversation_envelope(row.frame, {profile.descriptor.codec, true});
                    op.type = am::detail::conversation_payload_family(e);
                    require(key(e.metadata.ref) == op.k && e.metadata.scope.value() == owner.scope.value() &&
                        op.type >= 0, "frame identity");
                    if(op.type >= 2 && op.type <= 4) {
                        const auto& p = std::get<am::ConversationPayload>(e.payload);
                        if(op.type == 2) op.affected = key(std::get<am::ConversationEdited>(p).affected);
                        if(op.type == 3) op.affected = key(std::get<am::ConversationTombstoned>(p).affected);
                        if(op.type == 4) {
                            const auto& restore = std::get<am::ConversationRestored>(p);
                            op.affected = key(restore.affected);
                            op.retained = key(restore.retained_state);
                        }
                    }
                }
            }
        } catch(...) { errors[t] = std::current_exception(); }
    };
    std::vector<std::thread> pool;
    pool.reserve(threads - 1);
    try {
        for(unsigned t = 1; t < threads; ++t) pool.emplace_back(worker, t);
    } catch(...) {
        for(auto& thread : pool) thread.join();
        throw;
    }
    worker(0);
    for(auto& thread : pool) thread.join();
    for(const auto& e : errors) if(e) std::rethrow_exception(e);
}

void fold(Checkpoint& index, Read& read, const std::vector<Operation>& ops, const std::vector<Key>& generation,
          Id target) {
    require(target >= 1 && target <= read.profile.generation, "target");
    std::vector<const Operation*> by_generation(generation.size());
    for(const auto& op : ops) {
        require(op.g >= 2 && op.g < by_generation.size() && !by_generation[op.g] &&
            generation[op.g] == op.k, "bijection");
        by_generation[op.g] = &op;
    }
    index.frontier = 1;
    for(Id g = 2; g <= target; ++g) {
        require(by_generation[g], "generation gap");
        const auto& op = *by_generation[g];
        const auto type = op.type;
        const auto k = op.k;
        if(k.rev > 1) {
            auto event = index.event(k.entry);
            require(event.rev + 1 == k.rev && type == event.type, "correction chain");
            const auto frame = read.read(k, g, g);
            const auto prior = read.read({k.entry, event.rev}, g - 1);
            require(am::detail::same_conversation_immutable_binding(frame.envelope, prior.envelope),
                "corrected structural target");
            // Corrections change representation only. A Restore points at an
            // exact earlier revision, never at the latest visible revision.
            if(event.root) {
                auto root = index.root(event.root);
                if(root.origin.entry == k.entry) root.origin = k;
                if(root.billed.entry == k.entry) root.billed = k;
                if(root.state.entry == k.entry) {
                    root.state = k;
                    if(type < 3) root.content = k;
                }
                index.update(event.root, root);
            }
            event.rev = k.rev;
            index.put(k.entry, event);
        } else {
            require(k.entry == index.entries() + 1 && k.rev == 1, "entry gap");
            Event event{0, k.rev, type, {}};
            if(type == 0 || type == 1) {
                event.root = index.add({k, k, k, k, Status::Live, type == 1});
            } else if(type >= 2 && type <= 4) {
                const auto affected = op.affected;
                const auto prior = index.event(affected.entry);
                require(prior.root && prior.rev >= affected.rev, "missing target");
                event.root = prior.root;
                if(type == 4) {
                    const auto exact = op.retained;
                    const auto state = index.event(exact.entry);
                    require(state.root == prior.root && state.rev >= exact.rev, "foreign retained state");
                    event.retained = state.type <= 2 ? exact : state.retained;
                    require(event.retained.entry, "missing retained content");
                }
                auto root = index.root(prior.root);
                if(root.status != Status::Ambiguous) {
                    if(root.state.entry != affected.entry || (type == 2 && root.status == Status::Deleted)) {
                        root.status = Status::Ambiguous;
                        root.state = root.content = {};
                    } else {
                        root.billed = root.state = k;
                        root.content = type == 2 ? k : event.retained;
                        root.status = type == 3 ? Status::Deleted : Status::Live;
                    }
                    index.update(prior.root, root);
                }
            }
            index.put(k.entry, event);
        }
        index.frontier = g;
    }
    if(target == read.profile.generation) require(index.entries() == read.profile.entry_count, "incomplete index");
}

struct Metrics {
    Id rows = 0, bytes = 0, ops = 0, frontier = 0, capacity = 0;
    double scan_ms = 0., check_ms = 0., fold_ms = 0., page_ms = 0., cpu_ms = 0.;
};

am::ConversationReadResult measure(Store& store, unsigned threads, Id pin, int injection, Metrics& m) {
    Read read(store);
    const auto& profile = read.profile;
    m.frontier = pin ? pin : profile.generation;
    auto now = Clock::now();
    auto input = scan(read);
    m.scan_ms = elapsed(now);
    am::ByteBuffer damaged;
    if(injection) {
        const auto i = injection < 3 ? profile.revision_count - 1 : input.size() - 1;
        if(injection == 2 || injection == 4) {
            input.erase(input.begin() + i);
        } else if(injection == 1 || injection == 3) {
            auto& v = input.at(i).v;
            damaged.assign(v.data, v.data + v.size);
            damaged.back() ^= 1U;
            v = bytes(damaged);
        } else if(injection == 5) {
            input.at(i) = input.at(i - 1);
        } else if(injection == 6) {
            input.at(profile.revision_count - 1) = input.at(profile.revision_count - 2);
        }
    }
    now = Clock::now();
    std::vector<Operation> ops(profile.revision_count);
    std::vector<Key> keys(profile.generation + 1);
    decode(profile, input, ops, keys, threads);
    m.check_ms = elapsed(now);
    m.ops = ops.size();
    now = Clock::now();
    Checkpoint index(store, read);
    fold(index, read, ops, keys, m.frontier);
    m.fold_ms = elapsed(now);
    m.capacity = index.capacity() + input.capacity() * sizeof(Raw) +
        ops.capacity() * sizeof(Operation) + keys.capacity() * sizeof(Key) + keys.size() * sizeof(void*);
    now = Clock::now();
    auto answer = page(index, read);
    m.rows = read.rows;
    m.bytes = read.total;
    m.page_ms = elapsed(now);
    return answer;
}
} // namespace

int main(int argc, char** argv) try {
    require(argc == 5 && std::filesystem::is_regular_file(argv[1]), "audit DB THREADS PIN FAULTS");
    const auto threads = std::stoul(argv[2]);
    const auto pin = std::stoull(argv[3]);
    const auto controls = std::stoi(argv[4]) != 0;
    Metrics m;
    const auto start = Clock::now();
    Store store(argv[1], false, true, 64 * kMiB);
    const auto opened = elapsed(start);
    const auto cpu = std::clock();
    const auto begin = Clock::now();
    auto actual = measure(store, threads, pin, 0, m);
    const auto query_ms = elapsed(begin);
    m.cpu_ms = 1e3 * (std::clock() - cpu) / CLOCKS_PER_SEC;
    rusage rss{};
    require(!getrusage(RUSAGE_SELF, &rss), "rusage");
    const auto expected = store.sink->read_current_at(access(), conversation(), limits(kPage, true), m.frontier);
    require(!expected.messages.empty(), "empty oracle");
    require_current_page_equal(actual, expected, "parallel vs current");
    if(controls) {
        for(int i = 1; i <= 6; ++i) {
            refused([&] { Metrics dummy; (void)measure(store, threads, pin, i, dummy); }, "missed fault");
        }
    }
    std::cout << "{\"threads\":" << threads << ",\"frontier\":" << m.frontier << ",\"rows\":" << m.rows
              << ",\"raw_bytes\":" << m.bytes << ",\"ops\":" << m.ops << ",\"capacity\":" << m.capacity
              << ",\"rss_kib\":" << rss.ru_maxrss << ",\"open_ms\":" << opened << ",\"query_ms\":" << query_ms
              << ",\"scan_ms\":" << m.scan_ms << ",\"check_ms\":" << m.check_ms << ",\"cpu_ms\":" << m.cpu_ms
              << ",\"fold_ms\":" << m.fold_ms << ",\"page_ms\":" << m.page_ms
              << ",\"controls\":" << (controls ? 6 : 0) << "}\n";
} catch(const std::exception& e) {
    std::cerr << "parallel audit: " << e.what() << '\n';
    return 1;
}
