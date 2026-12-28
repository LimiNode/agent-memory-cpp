// Standalone consumer. Link the private managed directory, #817 and either #823 or #819.
#include <agent_memory/infrastructure/mdbx/MdbxCompactDirectoryInternal.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/index/Thq4IntervalAdcInternal.hpp>
#include <mdbx_containers/common/Config.hpp>
#if defined(AGENT_MEMORY_QUALIFY_TQ1)
#include <agent_memory/index/PackedTq1Pq8ScorerInternal.hpp>
#else
#include <agent_memory/index/PackedLsq32ScorerInternal.hpp>
#endif

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

using namespace agent_memory;
using namespace agent_memory::compact_directory;

namespace {

using Thq = agent_memory::detail::Thq4IntervalAdc;
#if defined(AGENT_MEMORY_QUALIFY_TQ1)
using FinalModel = agent_memory::detail::PackedTq1Pq8Model;
using FinalQuery = agent_memory::detail::PackedTq1Pq8Query;
constexpr Id side_width = 64;
#else
using FinalModel = agent_memory::detail::PackedLsq32Model;
using FinalQuery = agent_memory::detail::PackedLsq32Query;
constexpr Id side_width = 36;
#endif
using Clock = std::chrono::steady_clock;
using Path = std::filesystem::path;
constexpr Id count = 1000000, window = 5000, queries = 152;
#if !defined(AGENT_MEMORY_QUALIFY_TQ1)
constexpr Id codes = 20 + 4 * count, books = codes + 32 * count;
constexpr Id centres = books + 12582912, norms = centres + 6144;
#endif

void require(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

double ms(Clock::time_point t) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

std::string load(const Path& path, std::size_t n, const char* expected) {
    std::ifstream input(path, std::ios::binary);
    std::string bytes(n, '\0');
    require(input.read(bytes.data(), n) && input.peek() == EOF, "input size");
    std::string hash;
    const char* hex = "0123456789abcdef";
    for(auto byte : sha256(bytes)) {
        hash += hex[byte >> 4];
        hash += hex[byte & 15];
    }
    require(hash == expected, "input identity");
    return bytes;
}

Id ordinal(const char* x) {
    Id id;
    std::memcpy(&id, x, sizeof(id));
    return id;
}

struct Input {
    std::string base, side, q, routed, thresholds;
    Input(const Path& root, const Path& artifact)
        : base(load(root / "legacy/canonical-thq4-table-v1/thq4-document-codes.u8", count * 96,
                    "0a0c825720bccef97a0fd1af5c7727671b5e0a79be09b643e0fcb558236e2b70")),
#if defined(AGENT_MEMORY_QUALIFY_TQ1)
          side(load(artifact, count * side_width, "bb614ddc9db3ff6a84c001a7faa139bbb9f3e9638a02f56619a3d939142bf391")),
#else
          side(load(artifact, norms + count * 4,
                    "04d4a744788e5789ad4e92f3a15122f8b2ce48d3ad82e5744e8c64ccc2645698")),
#endif
          q(load(root / "legacy/fidelity-heavy-batch-v1/inputs/queries.f32", queries * 1536,
                    "abe14a8790bd488fc91b01b4b1d6ab664db1d2f2d69e67147ed8439f54c73191")),
          routed(load(root / "legacy/r4-fused-candidate-materialization-raw/candidate-fused-flat.bin",
                      queries * window * 148, "df1d5504e3ffc2c0acd4af2e5bf573049e9464d4e1d4bff10fa96e4ac1c8dd1d")),
          thresholds(load(root / "legacy-tmp/thq-full-scan-v1/thq4-quantile-thresholds.f32", 4608,
                          "ceaa7ed312525bfa81a96b9f53aa79fb7f210387eb190a752051165dbdbd37a4")) {
#if !defined(AGENT_MEMORY_QUALIFY_TQ1)
        for(Id i = 0; i < count; ++i)
            require(ordinal(side.data() + 20 + i * 4) == i, "unbound LSQ32 row");
#endif
    }

    std::string code(Id layer, Id i) const {
        if(!layer) return base.substr(i * 96, 96);
#if defined(AGENT_MEMORY_QUALIFY_TQ1)
        return side.substr(side_width * i, side_width);
#else
        return side.substr(codes + 32 * i, 32) + side.substr(norms + i * 4, 4);
#endif
    }

    std::vector<Id> route(Id query) const {
        std::vector<Id> ids(window);
        for(Id i = 0; i < window; ++i) {
            ids[i] = ordinal(routed.data() + (window * query + i) * 148);
            require(ids[i] < count, "unknown candidate");
        }
        auto sorted = ids;
        std::sort(sorted.begin(), sorted.end());
        require(std::adjacent_find(sorted.begin(), sorted.end()) == sorted.end(), "duplicate ID");
        return ids;
    }
};

struct Physical {
    std::vector<Id> ids, slots;
    explicit Physical(const Input& data, bool packed) : ids(count), slots(count) {
        std::iota(ids.begin(), ids.end(), 0);
        if(packed) {
            // Frozen calibration trace only. No timing/evaluation IDs in this permutation.
            std::vector<Id> hot(count);
            for(Id i = 0; i < 32; ++i)
                for(auto id : data.route(i)) ++hot[id];
            std::stable_sort(ids.begin(), ids.end(), [&](Id a, Id b) { return hot[a] > hot[b]; });
        }
        for(Id i = 0; i < count; ++i) slots[ids[i]] = i;
    }
};

std::vector<Thq::Thresholds> threshold_rows(const Input& data) {
    std::vector<Thq::Thresholds> rows(384);
    std::memcpy(rows.data(), data.thresholds.data(), data.thresholds.size());
    return rows;
}

struct Query {
    std::vector<float> q;
    FinalQuery final;
    std::optional<Thq::RoutedPrepared> lut;

    static std::vector<float> vector(const Input& input, Id i) {
        std::vector<float> v(384);
        std::memcpy(v.data(), input.q.data() + i * 1536, 1536);
        return v;
    }

    Query(const Input& input, Id i, const FinalModel& model, const Thq& thq, const Digest& transform, bool filter)
        : q(vector(input, i)), final(model.prepare(q)) {
        if(filter) lut.emplace(thq.prepare_routed_byte_lut(q, transform, Thq::routed_lut_bytes).value());
    }
};

struct Benchmark {
    const Input& input;
    const Physical& order;
    Directory& store;
    const Seal& root;
    const std::shared_ptr<MdbxStorageContext>& ctx;
    const FinalModel& model;
    const Thq& thq;
    Digest transform;
    Cache cache{96 * 1024 * 1024};

    void run(Id q, Id top, bool cached, bool dense, Id sample, const std::string& layout) {
        const auto start = Clock::now();
        Query prepared(input, q, model, thq, transform, top != 0);
        const auto setup = ms(start);
        auto tx = ctx->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        auto ids = dense ? std::vector<Id>(count) : input.route(q);
        if(dense) std::iota(ids.begin(), ids.end(), 0);
        else {
            for(auto& id : ids) id = order.slots[id];
            std::sort(ids.begin(), ids.end());
        }
        mdbxc::ReadBudget budget({64, 4096, 2000000, 512 * 1024 * 1024, 2000000});
        Work work;
        const auto read = [&](Id layer, const std::vector<Id>& slots) {
            if(sample == 2) {
                std::string points;
                for(auto slot : slots)
                    points.append(store.read(tx, root, layer, {slot}, budget, work, nullptr));
                return points;
            }
            if(slots.size() <= 65536)
                return store.read(tx, root, layer, slots, budget, work, cached ? &cache : nullptr);
            std::string all;
            for(std::size_t i = 0; i < slots.size(); i += 65536) {
                const auto end = std::min(i + 65536, slots.size());
                const std::vector<Id> chunk(slots.begin() + i, slots.begin() + end);
                all.append(store.read(tx, root, layer, chunk, budget, work, nullptr));
            }
            return all;
        };
        auto tick = Clock::now();
        const auto rows = read(0, ids);
        double storage = ms(tick);
        std::vector<Id> selected(ids.size());
        std::iota(selected.begin(), selected.end(), 0);
        if(top) {
            std::vector<ByteView> views;
            views.reserve(ids.size());
            for(Id i = 0; i < ids.size(); ++i)
                views.push_back({reinterpret_cast<const std::uint8_t*>(rows.data()) + i * 96, 96});
            const auto costs = Thq::score_routed_byte_lut(*prepared.lut, thq.profile_id(transform),
                                                          views, rows.size()).value();
            std::partial_sort(selected.begin(), selected.begin() + top, selected.end(),
                [&](Id a, Id b) {
                    return costs[a] == costs[b] ? order.ids[ids[a]] < order.ids[ids[b]]
                                                : costs[a] < costs[b];
                });
            selected.resize(top);
            std::sort(selected.begin(), selected.end());
        }
        std::vector<Id> slots;
        slots.reserve(selected.size());
        for(Id position : selected) slots.push_back(ids[position]);
        tick = Clock::now();
        const auto side = read(1, slots);
        storage += ms(tick);
        std::vector<double> scores(selected.size());
        std::string packed;
#if defined(AGENT_MEMORY_QUALIFY_TQ1)
        packed.reserve(96 * selected.size());
        for(Id position : selected) packed.append(rows, position * 96, 96);
        prepared.final.score_batch(model.identity(), packed, side, scores.data(), scores.size(), scores.size());
#else
        packed.reserve(132 * selected.size());
        for(std::size_t i = 0; i < selected.size(); ++i) {
            packed.append(rows, selected[i] * 96, 96);
            packed.append(side, i * 36, 36);
        }
        prepared.final.score_batch(model.identity(), packed, scores.data(), scores.size(), scores.size());
#endif
        std::vector<Id> ranked(selected.size());
        std::iota(ranked.begin(), ranked.end(), 0);
        std::partial_sort(ranked.begin(), ranked.begin() + 10, ranked.end(), [&](Id a, Id b) {
            return scores[a] == scores[b] ? order.ids[slots[a]] < order.ids[slots[b]]
                                          : scores[a] > scores[b];
        });
        tx.commit();
        const auto elapsed = ms(start);
        // Validate every materialized byte independently of the timed interval.
        for(std::size_t i = 0; i < ids.size(); ++i)
            require(!rows.compare(i * 96, 96, input.code(0, order.ids[ids[i]])), "wrong THQ row");
        for(std::size_t i = 0; i < slots.size(); ++i)
            require(!side.compare(i * side_width, side_width, input.code(1, order.ids[slots[i]])),
                    "wrong final row");
        std::cout << layout << ',' << q << ',' << top << ',' << cached << ',' << dense << ','
                  << sample << ',' << setup << ',' << storage << ',' << elapsed << ','
                  << work.values << ',' << budget.usage().bytes << ',' << work.reads << ','
                  << work.hits << ',' << cache.entries() << ',' << cache.payload_bytes();
        for(int i = 0; i < 10; ++i) std::cout << ',' << order.ids[slots[ranked[i]]];
        std::cout << std::endl;
    }
};

// Offline comparison only: the caller has pinned an entire clean database
// image. The selector is a candidate for a fresh full audit, not a grant.
Seal verify_copy(const std::shared_ptr<MdbxStorageContext>& ctx, Directory& store,
                 const Layout& shape, const Input& data, const Physical& order) {
    using Kv = mdbxc::KeyValueTable<std::string, std::string>;
    Kv table(ctx->connection(), "research_compact_directory_exp1");
    auto tx = ctx->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    mdbxc::ReadBudget budget({64, 4096, 2000000, 512 * 1024 * 1024, 2000000});
    std::string raw;
    require(table.find_bounded("selector", raw, budget, tx) == mdbxc::ReadStatus::Complete &&
            raw.size() == 116, "missing two-layer selector");
    const auto word = [&](std::size_t offset) {
        Id value = 0;
        for(auto byte : std::string_view(raw).substr(offset, 4))
            value = (value << 8) | static_cast<unsigned char>(byte);
        return value;
    };
    Seal candidate{};
    candidate.generation = word(32);
    candidate.publication = (std::uint64_t(word(36)) << 32) | word(40);
    std::memcpy(candidate.layout.data(), raw.data(), 32);
    require(candidate.generation == 1 && candidate.publication &&
            candidate.publication <= tx.snapshot_id(), "not the initial publication");
    std::size_t extent = 1;
    for(Id l = 0; l < 2; ++l) {
        const auto start = 44 + 36 * l;
        Ref ref{word(start), {}};
        require(ref.epoch == 1, "wrong initial root");
        std::memcpy(ref.digest.data(), raw.data() + start + 4, 32);
        candidate.roots.push_back(ref);
        auto n = (count + shape.layers[l].group - 1) / shape.layers[l].group;
        while(n > 1) {
            extent += n;
            n = (n + 7) / 8;
        }
        ++extent;
    }
    require(table.count(tx) == extent, "unaccounted physical rows");
    Work work;
    for(Id i = 0; i < count; i += 65536) {
        std::vector<Id> slots(std::min<Id>(count - i, 65536));
        std::iota(slots.begin(), slots.end(), i);
        for(Id l = 0; l < 2; ++l) {
            const auto payload = store.read(tx, candidate, l, slots, budget, work);
            const auto width = shape.layers[l].width;
            require(payload.size() == slots.size() * width, "truncated layer");
            for(std::size_t j = 0; j < slots.size(); ++j) {
                const auto id = order.ids.at(slots[j]);
                require(order.slots.at(id) == slots[j] &&
                        !payload.compare(j * width, width, data.code(l, id)), "wrong source row");
            }
        }
    }
    tx.commit();
    return candidate;
}

// Destructive operations are confined to a fresh copy. These are storage
// substitutions, not new embeddings or an authorized semantic publication.
Seal maintenance(const Input& data, const Physical& order, const Layout& shape, Directory& store,
                 Seal current, const std::shared_ptr<MdbxStorageContext>& ctx, const std::string& tag) {
    constexpr Id target = count - 1;
    const auto row = [&](Id layer, Id slot) { return data.code(layer, order.ids.at(slot)); };
    std::size_t path = 0, tree = 0, path_bytes = 0, tree_bytes = 0;
    for(const auto& layer : shape.layers) {
        path_bytes += ((count - 1) % layer.group + 1) * layer.width;
        tree_bytes += count * layer.width;
        for(Id n = (count + layer.group - 1) / layer.group; ; n = (n + 7) / 8) {
            ++path;
            tree += n;
            if(n == 1) break;
            // Each child has one 36-byte reference. Visit the rightmost
            // parent on this path, even when it is only partially filled.
            path_bytes += ((n - 1) % 8 + 1) * 36;
            tree_bytes += n * 36;
        }
    }
    const auto report = [&](const char* op, const Work& work, double elapsed) {
        std::cout << tag << ',' << op << ',' << current.generation << ',' << current.publication
                  << ',' << work.reads << ',' << work.values << ',' << work.writes
                  << ',' << elapsed << std::endl;
    };
    const auto refresh = [&](const char* op) {
        Work work;
        const auto start = Clock::now();
        const auto prior = current;
        current = store.revalidate(prior, work);
        const auto elapsed = ms(start);
        require(work.reads == tree && work.values == tree_bytes && work.writes == 1 &&
                current.generation == prior.generation && current.publication > prior.publication,
                "wrong refresh extent");
        report(op, work, elapsed);
    };
    const auto replace = [&](Id source, const char* op) {
        Work work;
        const auto base = row(0, source), side = row(1, source);
        const auto prior = current;
        const auto start = Clock::now();
        current = store.replace(prior, target, {base, side}, work);
        const auto elapsed = ms(start);
        require(work.reads == path && work.values == path_bytes && work.writes == path + 1 &&
                current.generation == prior.generation + 1 &&
                current.publication == prior.publication + 1, "wrong edit extent");
        report(op, work, elapsed);
        auto tx = ctx->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        Work point;
        for(Id l = 0; l != 2; ++l)
            require(store.read(tx, current, l, {target - 1, target}, budget, point) ==
                    row(l, target - 1) + row(l, source), "wrong edited pair or neighbor");
    };

    std::cout << "layout,operation,generation,publication,blocks,value_bytes,writes,elapsed_ms\n";
    refresh("post_open");
    replace(0, "edit");
    using Kv = mdbxc::KeyValueTable<std::string, std::string>;
    Kv other(ctx->connection(), "qualification_only");
    other.insert_or_assign("unrelated", "gap");
    const auto refuse = [&](Id source, const char* reason) {
        Work work;
        const auto start = Clock::now();
        try {
            (void)store.replace(current, target, {row(0, source), row(1, source)}, work);
        } catch(const std::runtime_error& e) {
            require(std::string_view(e.what()).find(reason) == 0 && !work.reads && !work.writes,
                    "wrong refusal");
            report(reason, work, ms(start));
            return;
        }
        throw std::runtime_error("invalid edit accepted");
    };
    refuse(target, "intervening commit");
    refresh("post_gap");
    replace(target, "restore");
    refuse(0, "invalid mutation or retention limit");
    return current;
}

void replay(const Input& data, const Physical& order, Directory& store, const Seal& root,
            const std::shared_ptr<MdbxStorageContext>& ctx, const FinalModel& model,
            const Thq& thq, const Digest& transform, const std::string& tag) {
    Benchmark bench{data, order, store, root, ctx, model, thq, transform};
    for(Id sample = 0; sample < 2; ++sample)
        for(Id query = 32; query < 48; ++query)
            for(Id top : {128, 64, 256, 0})
                for(bool cached : {false, true}) bench.run(query, top, cached, false, sample, tag);
    for(Id q = 32; q < 48; ++q) bench.run(q, 128, false, false, 2, tag);
    for(Id q = 32; q != 35; ++q) bench.run(q, 0, false, true, 0, tag);
}

} // namespace

int main(int argc, char** argv) try {
#if defined(AGENT_MEMORY_QUALIFY_TQ1)
    constexpr int fresh = 5;
#else
    constexpr int fresh = 4;
#endif
    const bool reopen = argc == fresh + 2 && std::string_view(argv[fresh]) == "--verify-copy";
    const bool edit = argc == fresh + 3 && std::string_view(argv[fresh]) == "--edit-copy";
    require(argc == fresh || reopen || edit,
            "expected artifacts db layout [side64.bin] [--verify-copy sha256 | --edit-copy sha256 fresh-dir]");
    Path path = argv[2];
    if(reopen || edit) {
        const auto size = std::filesystem::file_size(path);
        require(size && size <= 512 * 1024 * 1024, "invalid image size");
        if(edit) {
            const Path dir = argv[fresh + 2];
            require(dir.is_absolute() && std::filesystem::create_directory(dir), "fresh directory required");
            const auto copy = dir / "maintenance.mdbx";
            require(std::filesystem::copy_file(path, copy), "cannot copy image");
            path = copy;
        }
        (void)load(path, static_cast<std::size_t>(size), argv[fresh + 1]);
    } else require(!std::filesystem::exists(path), "fresh db required");
    const std::string variant = argv[3];
    require(variant == "paired" || variant == "split" || variant == "packed", "layout name");
    const Path artifacts(argv[1]);
#if defined(AGENT_MEMORY_QUALIFY_TQ1)
    const Input data(artifacts, argv[4]);
    const auto frozen = load(artifacts / "legacy/codec-serving-closure-output/tq1-pq8-64.payload.bin",
        1648000, "5b479224262413de885f9880d99cb046ea10e3c9051979b91b00621f8a31f0da");
    std::vector<float> base(384 * 4), pq(8 * 256 * 48);
    std::memcpy(base.data(), frozen.data() + frozen.size() - 399360, 6144);
    std::memcpy(pq.data(), frozen.data() + frozen.size() - 393216, 393216);
    const FinalModel model(std::move(base), std::move(pq));
#else
    const Input data(artifacts, artifacts / "legacy/flat-finalist-materialization-v2/lsq32.payload.bin");
    const FinalModel model(data.side.substr(centres, 6144), data.side.substr(books, 12582912));
#endif
    const Thq thq(threshold_rows(data));
    const auto transform = sha256("DE-E5-384-v1");
    const Physical order(data, variant == "packed");
    const auto tag = (side_width == 64 ? std::string("tq1-") : std::string()) + variant;
    Sha256Accumulator layout;
    layout.update(tag);
    layout.update({reinterpret_cast<const char*>(order.ids.data()), order.ids.size() * sizeof(Id)});
    const Layout shape{layout.finish(), sha256("isolated qualification " + tag), count, 3,
                       {{thq.profile_id(transform), 96, 2},
                        {model.identity(), side_width, variant == "paired" ? 2U : 8U}}};
    mdbxc::Config config;
    config.pathname = path.string();
    config.max_dbs = kDefaultMdbxMaxDbs;
    config.read_only = reopen;
    if(edit) {
        Seal initial{}, restored{};
        {
            auto ctx = MdbxStorageContext::attach(mdbxc::Connection::create(config));
            Directory store(ctx, "research", shape);
            initial = verify_copy(ctx, store, shape, data, order);
            restored = maintenance(data, order, shape, store, initial, ctx, tag);
        }
        config.read_only = true;
        auto ctx = MdbxStorageContext::attach(mdbxc::Connection::create(config));
        Directory store(ctx, "research", shape);
        auto tx = ctx->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        Work check;
        for(Id l = 0; l != 2; ++l)
            require(store.read(tx, restored, l, {0, count - 1}, budget, check) ==
                    data.code(l, order.ids.front()) + data.code(l, order.ids.back()),
                    "reopen mismatch");
        try {
            (void)store.read(tx, initial, 0, {0}, budget, check);
        } catch(const std::runtime_error& e) {
            require(std::string_view(e.what()) == "selector mismatch", "wrong stale refusal");
            std::cout << "# reopened," << tag << ',' << restored.publication << std::endl;
            return 0;
        }
        throw std::runtime_error("reopened stale generation");
    }
    auto ctx = MdbxStorageContext::attach(mdbxc::Connection::create(config));
    Directory store(ctx, "research", shape);
    if(reopen) {
        const auto root = verify_copy(ctx, store, shape, data, order);
        std::cout << "# verified," << tag << ',' << argv[fresh + 1] << ',' << root.publication << std::endl;
        replay(data, order, store, root, ctx, model, thq, transform, tag);
        return 0;
    }
    Work work;
    const auto start = Clock::now();
    const auto staged = store.stage([&](Id l, Id i) { return data.code(l, order.ids[i]); }, work);
    const auto build_ms = ms(start);
    std::cout << "# staged," << tag << ',' << build_ms << ',' << work.batches << ','
              << work.largest_batch << std::endl;
    const auto proof = store.certify(staged, [&](Id l, Id i) {
        const auto id = order.ids.at(i);
        require(order.slots.at(id) == i, "non-bijective order");
        if(l == 0) return data.base.substr(96 * id, 96);
#if defined(AGENT_MEMORY_QUALIFY_TQ1)
        return std::string(data.side.data() + id * 64, 64);
#else
        require(ordinal(data.side.data() + 20 + 4 * id) == id, "LSQ ordinal drift");
        return data.side.substr(codes + 32 * id, 32) + data.side.substr(norms + 4 * id, 4);
#endif
    }, work);
    const auto activate = Clock::now();
    const auto root = store.activate(proof);
    std::cout << "# active," << tag << ',' << ms(start) - build_ms << ',' << ms(activate)
              << ',' << std::filesystem::file_size(path) << std::endl;
    replay(data, order, store, root, ctx, model, thq, transform, tag);
    return 0;
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
