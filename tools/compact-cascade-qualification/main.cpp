// Optional standalone consumer. Link the private managed directory, #817 and #823.
#include <agent_memory/infrastructure/mdbx/MdbxCompactDirectoryInternal.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/index/Thq4IntervalAdcInternal.hpp>
#include <agent_memory/index/PackedLsq32ScorerInternal.hpp>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <vector>

using namespace agent_memory;
using namespace agent_memory::compact_directory;

namespace {

using Thq = agent_memory::detail::Thq4IntervalAdc;
using Lsq = agent_memory::detail::PackedLsq32Model;
using Clock = std::chrono::steady_clock;
using Path = std::filesystem::path;
constexpr Id count = 1000000, window = 5000, queries = 152;
constexpr Id codes = 20 + 4 * count, books = codes + 32 * count;
constexpr Id centres = books + 12582912, norms = centres + 6144;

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
    explicit Input(const Path& root)
        : base(load(root / "legacy/canonical-thq4-table-v1/thq4-document-codes.u8", count * 96,
                    "0a0c825720bccef97a0fd1af5c7727671b5e0a79be09b643e0fcb558236e2b70")),
          side(load(root / "legacy/flat-finalist-materialization-v2/lsq32.payload.bin", norms + count * 4,
                    "04d4a744788e5789ad4e92f3a15122f8b2ce48d3ad82e5744e8c64ccc2645698")),
          q(load(root / "legacy/fidelity-heavy-batch-v1/inputs/queries.f32", queries * 1536,
                    "abe14a8790bd488fc91b01b4b1d6ab664db1d2f2d69e67147ed8439f54c73191")),
          routed(load(root / "legacy/r4-fused-candidate-materialization-raw/candidate-fused-flat.bin",
                      queries * window * 148, "df1d5504e3ffc2c0acd4af2e5bf573049e9464d4e1d4bff10fa96e4ac1c8dd1d")),
          thresholds(load(root / "legacy-tmp/thq-full-scan-v1/thq4-quantile-thresholds.f32", 4608,
                          "ceaa7ed312525bfa81a96b9f53aa79fb7f210387eb190a752051165dbdbd37a4")) {
        for(Id i = 0; i < count; ++i)
            require(ordinal(side.data() + 20 + i * 4) == i, "unbound LSQ32 row");
    }

    std::string code(Id layer, Id i) const {
        if(!layer) return base.substr(i * 96, 96);
        return side.substr(codes + 32 * i, 32) + side.substr(norms + i * 4, 4);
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
    agent_memory::detail::PackedLsq32Query lsq;
    std::optional<Thq::RoutedPrepared> lut;

    static std::vector<float> vector(const Input& input, Id i) {
        std::vector<float> v(384);
        std::memcpy(v.data(), input.q.data() + i * 1536, 1536);
        return v;
    }

    Query(const Input& input, Id i, const Lsq& model, const Thq& thq, const Digest& transform, bool filter)
        : q(vector(input, i)), lsq(model.prepare(q)) {
        if(filter) lut.emplace(thq.prepare_routed_byte_lut(q, transform, Thq::routed_lut_bytes).value());
    }
};

struct Benchmark {
    const Input& input;
    const Physical& order;
    Directory& store;
    const Seal& root;
    const std::shared_ptr<MdbxStorageContext>& ctx;
    const Lsq& model;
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
        std::string packed;
        packed.reserve(132 * selected.size());
        for(std::size_t i = 0; i < selected.size(); ++i) {
            packed.append(rows, selected[i] * 96, 96);
            packed.append(side, i * 36, 36);
        }
        std::vector<double> scores(selected.size());
        prepared.lsq.score_batch(model.identity(), packed, scores.data(), scores.size(), scores.size());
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
            require(!side.compare(i * 36, 36, input.code(1, order.ids[slots[i]])), "wrong LSQ row");
        std::cout << layout << ',' << q << ',' << top << ',' << cached << ',' << dense << ','
                  << sample << ',' << setup << ',' << storage << ',' << elapsed << ','
                  << work.values << ',' << budget.usage().bytes << ',' << work.reads << ','
                  << work.hits << ',' << cache.entries() << ',' << cache.payload_bytes();
        for(int i = 0; i < 10; ++i) std::cout << ',' << order.ids[slots[ranked[i]]];
        std::cout << std::endl;
    }
};

} // namespace

int main(int argc, char** argv) try {
    require(argc == 4, "expected artifacts fresh-db-path layout");
    const Path path = argv[2];
    require(!std::filesystem::exists(path), "fresh db required");
    const std::string variant = argv[3];
    require(variant == "paired" || variant == "split" || variant == "packed", "layout name");
    const Input data(argv[1]);
    const Lsq model(data.side.substr(centres, 6144), data.side.substr(books, 12582912));
    const Thq thq(threshold_rows(data));
    const auto transform = sha256("DE-E5-384-v1");
    const Physical order(data, variant == "packed");
    Sha256Accumulator layout;
    layout.update(variant);
    layout.update({reinterpret_cast<const char*>(order.ids.data()), order.ids.size() * sizeof(Id)});
    const Layout shape{layout.finish(), sha256("isolated qualification " + variant), count, 3,
                       {{thq.profile_id(transform), 96, 2},
                        {model.identity(), 36, variant == "paired" ? 2U : 8U}}};
    auto ctx = MdbxStorageContext::open(path.string());
    Directory store(ctx, "research", shape);
    Work work;
    const auto start = Clock::now();
    const auto staged = store.stage([&](Id l, Id i) { return data.code(l, order.ids[i]); }, work);
    const auto build_ms = ms(start);
    std::cout << "# staged," << variant << ',' << build_ms << ',' << work.batches << ','
              << work.largest_batch << std::endl;
    const auto proof = store.certify(staged, [&](Id l, Id i) {
        const auto id = order.ids.at(i);
        require(order.slots.at(id) == i, "non-bijective order");
        if(l == 0) return data.base.substr(96 * id, 96);
        require(ordinal(data.side.data() + 20 + 4 * id) == id, "LSQ ordinal drift");
        return data.side.substr(codes + 32 * id, 32) + data.side.substr(norms + 4 * id, 4);
    }, work);
    const auto activate = Clock::now();
    const auto root = store.activate(proof);
    std::cout << "# active," << variant << ',' << ms(start) - build_ms << ',' << ms(activate)
              << ',' << std::filesystem::file_size(path) << std::endl;
    Benchmark bench{data, order, store, root, ctx, model, thq, transform};
    for(Id sample = 0; sample < 2; ++sample)
        for(Id query = 32; query < 48; ++query)
            for(Id top : {128, 64, 256, 0})
                for(bool cached : {false, true}) bench.run(query, top, cached, false, sample, variant);
    for(Id q = 32; q < 48; ++q) bench.run(q, 128, false, false, 2, variant);
    for(Id q = 32; q != 35; ++q) bench.run(q, 0, false, true, 0, variant);
    return 0;
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
