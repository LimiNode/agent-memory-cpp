#include <mdbx_containers/TransactionTable.hpp>
#include <mdbx_containers/sync.hpp>

#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// Standalone upstream probe only. No Agent Memory headers or objects in this process.
namespace {
using namespace mdbxc;
using Bytes = std::vector<std::uint8_t>;
using Rows = std::vector<std::pair<Bytes, Bytes>>;
using Host = std::shared_ptr<Connection>;
using Order = TableKeyOrder;
const sync::NodeId origin = {{11}}, replica = {{12}}, database = {{13}};

struct Schema final {
    const char* name;
    Order order;
};

// Explicit, closed allow-list. These are all the DBIs of this fixture only;
// never export arbitrary sync metadata or a local writer's fencing records.
constexpr Schema tables[] = {
    {"conv_conversation_events_v1", Order::Bytewise},
    {"conv_conversation_meta_v1", Order::Bytewise},
    {"conv_conversation_sources_v1", Order::Bytewise},
    {"knowledge_ku_typed_v1", Order::UInt64},
    {"knowledge_ku_typed_v1_content", Order::Bytewise},
    {"knowledge_ku_typed_v1_kind", Order::Bytewise},
    {"knowledge_ku_typed_v1_meta", Order::Bytewise},
    {"knowledge_ku_typed_v1_used", Order::UInt64},
    {"knowledge_unit_projections", Order::Bytewise},
    {"raw_artifact_artifacts", Order::Bytewise},
    {"raw_artifact_bindings", Order::Bytewise},
    {"raw_artifact_intents", Order::Bytewise},
    {"raw_artifact_receipts", Order::Bytewise},
    {"raw_artifact_revisions", Order::Bytewise},
    {"raw_artifact_schema", Order::Bytewise},
    {"raw_recovery_hold_exp1", Order::Bytewise},
    {"raw_resource_artifact_bindings", Order::Bytewise},
    {"reference_canonical_bodies", Order::Bytewise},
    {"reference_canonical_heads", Order::Bytewise},
    {"reference_canonical_ledgers", Order::Bytewise},
    {"reference_canonical_revisions", Order::Bytewise},
    {"runtime_dr_meta_exp1", Order::Bytewise},
    {"runtime_dr_receipts_exp1", Order::Bytewise},
    {"runtime_dr_records_exp1", Order::Bytewise},
};
using Image = std::array<Rows, std::size(tables)>;
using Bindings = std::array<TransactionTable, std::size(tables)>;

void require(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

MappedBytes view(const Bytes& data) { return {data.data(), data.size()}; }

Bytes copy(MappedBytes data) {
    return data.size ? Bytes(data.data, data.data + data.size) : Bytes{};
}

Host open_host(const char* path, bool read_only, bool synced = true) {
    Config cfg;
    cfg.pathname = path;
    cfg.no_subdir = true;
    cfg.relative_to_exe = false;
    cfg.read_only = read_only;
    cfg.max_dbs = synced ? 80 : 40;
    cfg.page_size = 4096;
    cfg.size_upper = 64U * 1024U * 1024U;
    cfg.growth_step = 1024U * 1024U;
    return Connection::create(cfg);
}

void bind_tables(Bindings& bound, const Host& host, const Transaction& tx, TableOpenMode mode) {
    for(std::size_t i = 0; i != bound.size(); ++i) {
        const auto status = bound[i].open(host, tables[i].name, mode, tx, tables[i].order);
        if(status != TableOpenStatus::Opened)
            throw std::runtime_error(std::string("cannot bind ") + tables[i].name);
    }
}

Image snapshot(const Bindings& bound, const Transaction& tx) {
    Image result;
    ReadBudget budget({2048, 1024 * 1024, 1024, 8 * 1024 * 1024, 1100});
    const std::uint64_t zero = 0;
    for(std::size_t i = 0; i != bound.size(); ++i) {
        const auto append = [&](MappedBytes key, MappedBytes value) {
            result[i].emplace_back(copy(key), copy(value));
            return true;
        };
        const auto status = tables[i].order == Order::UInt64
            ? bound[i].for_each_from_view({reinterpret_cast<const unsigned char*>(&zero), sizeof(zero)},
                                         budget, append, tx)
            : bound[i].for_each_prefix_view({}, budget, append, tx);
        require(status == ReadStatus::Complete && result[i].size() == bound[i].count(tx),
                "incomplete table scan");
    }
    return result;
}

Image input() {
    const auto host = open_host("frozen/cohabitation.mdbx", true, false);
    auto tx = host->transaction(TransactionMode::READ_ONLY);
    Bindings bound;
    bind_tables(bound, host, tx, TableOpenMode::Existing);
    return snapshot(bound, tx);
}

void insert(const Image& image, const Bindings& bound, const Transaction& tx) {
    for(std::size_t i = 0; i != bound.size(); ++i)
        for(const auto& row : image[i])
            require(bound[i].insert(view(row.first), view(row.second), tx), "duplicate in empty destination");
}

Host node(bool source, bool read_only) {
    return open_host(source ? "source.mdbx" : "replica.mdbx", read_only);
}

void initialize(bool source) {
    const auto host = node(source, false);
    sync::SyncEngine engine(host);
    engine.initialize_local_identity(source ? origin : replica, database);
    sync::ChangeLogStore log(host->env_handle());
    auto tx = host->transaction();
    Bindings bound;
    bind_tables(bound, host, tx, TableOpenMode::CreateOnly);
    log.open(tx.handle());
    tx.commit();
}

void publish(const Image& image, bool commit) {
    const auto host = node(true, false);
    sync::ThreadLocalChangeAccumulator sink(host);
    sync::SyncCaptureScope scope(host, sink);
    auto tx = host->transaction();
    Bindings bound;
    bind_tables(bound, host, tx, TableOpenMode::Existing);
    insert(image, bound, tx);
    require(snapshot(bound, tx) == image, "source transaction incomplete");
    if(!commit) std::_Exit(81);
    tx.commit();
    std::_Exit(82);
}

sync::ChangeBatch verify(bool source, const Image& expected, bool committed) {
    const auto host = node(source, true);
    auto tx = host->transaction(TransactionMode::READ_ONLY);
    Bindings bound;
    bind_tables(bound, host, tx, TableOpenMode::Existing);
    require(snapshot(bound, tx) == expected, "reopen diverged");
    const auto seq = committed ? 1U : 0U;
    if(!source) {
        sync::SyncEngine engine(host);
        require(engine.applied_cursor(tx.handle()).last_seq_for(origin) == seq, "replica cursor");
        return {};
    }
    sync::MetaStore meta(host->env_handle());
    meta.open(tx.handle());
    require(meta.get_local_seq(tx.handle()) == seq, "origin sequence");
    sync::ChangeLogStore log(host->env_handle());
    log.open(tx.handle());
    Bytes bytes;
    require(log.origin_index_matches_changelog(tx.handle()) &&
            !log.get(tx.handle(), origin, seq + 1, bytes), "unexpected batch");
    if(!committed) return {};
    require(log.get(tx.handle(), origin, 1, bytes), "missing batch");
    const auto batch = sync::ChangeBatchCodec::decode_exact(bytes);
    std::size_t count = 0;
    for(const auto& rows : expected) count += rows.size();
    require(batch.origin_node_id == origin && batch.seq == 1 && count && batch.ops.size() == count &&
            sync::ChangeBatchCodec::encode(batch) == bytes, "unexpected wire batch");
    std::cout << "1 batch, " << count << " operations, " << bytes.size() << " bytes\n";
    return batch;
}

void apply_once(const Image& image, const std::string& action) {
    const auto batch = verify(true, image, true);
    const auto host = node(false, false);
    sync::SyncEngine engine(host);
    auto tx = host->transaction();
    // Establish comparator provenance before raw apply looks up any handles.
    Bindings bound;
    bind_tables(bound, host, tx, TableOpenMode::Existing);
    const auto result = engine.apply_batch(tx.handle(), batch);
    require(result == (action == "replay" ? sync::ApplyResult::Skipped : sync::ApplyResult::Applied),
            "apply outcome");
    require(snapshot(bound, tx) == image && engine.applied_cursor(tx.handle()).last_seq_for(origin) == 1,
            "incomplete replica transaction");
    if(action == "apply-pre") std::_Exit(83);
    tx.commit();
    if(action == "apply-post") std::_Exit(84);
}

void extract(const Image& expected) {
    const auto host = node(false, true);
    auto tx = host->transaction(TransactionMode::READ_ONLY);
    Bindings bound;
    bind_tables(bound, host, tx, TableOpenMode::Existing);
    const auto rows = snapshot(bound, tx);
    sync::SyncEngine engine(host);
    require(rows == expected && engine.applied_cursor(tx.handle()).last_seq_for(origin) == 1,
            "replica not caught up");
    const auto dest = open_host("staged/cohabitation.mdbx", false, false);
    auto write = dest->transaction();
    Bindings target;
    bind_tables(target, dest, write, TableOpenMode::CreateOnly);
    insert(rows, target, write);
    write.commit();
}
} // namespace

int main(int argc, char** argv) try {
    if(argc != 2 || !std::filesystem::is_regular_file("frozen/.fixture")) return 2;
    const std::string action(argv[1]);
    if(action == "initialize") {
        initialize(true);
        initialize(false);
    } else if(action == "publish-pre" || action == "publish-post") publish(input(), action == "publish-post");
    else if(action == "source-empty" || action == "replica-empty") verify(action == "source-empty", {}, false);
    else if(action == "source-full" || action == "replica-full") verify(action == "source-full", input(), true);
    else if(action == "apply-pre" || action == "apply-post" || action == "replay") apply_once(input(), action);
    else if(action == "extract") extract(input());
    else return 2;
    return 0;
} catch(const std::exception& error) {
    std::cerr << "replica fixture: " << error.what() << '\n';
    return 1;
}
