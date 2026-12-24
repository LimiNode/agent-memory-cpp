#include <agent_memory/infrastructure/mdbx/MdbxRevisionStore.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <algorithm>
#include <atomic>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <type_traits>

using namespace agent_memory;
using namespace agent_memory::revision;

namespace {

using Table = mdbxc::KeyValueTable<std::uint64_t, std::string>;
using KindId = SymbolKind;
using Catalog = std::shared_ptr<const RevisionSymbols>;
using List = std::vector<SymbolDescriptor>;
using ContextPtr = std::shared_ptr<MdbxStorageContext>;
const Space space{"primary", ScopeId{"scope"}};
const auto base = std::uint64_t{1} << 63;
const auto table = "vocabulary_revision_r1";
const Read allowed{{"member", 1, [](const Version&, std::string_view s) { return s == "team"; }}, 10, {}};
const RecordId first{std::uint64_t{1}};
const List manifest{
    {KindId::AccessLabel, "team", 1, "Host policy label"},
    {KindId::Context, "team", 2, "Group of people"},
    {KindId::Axis, "host:type", 1, "Subject kind"},
    {KindId::Category, "host:event", 1, "Event"},
    {KindId::Predicate, "host:attends", 1, "Attendee"},
    {KindId::EmbeddingSpace, "vectors/v1", 1, "Model A"},
    {KindId::EmbeddingRecipe, "vectors/v1", 1, "Model A; query template 1"},
    {KindId::Topic, "topics:v1/work", 1, "Work"}
};

#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__) + ": " #x); } while (false)

template<class F> void refuses(F run) {
    try { run(); }
    catch (const std::exception&) { return; }
    throw std::runtime_error("Expected vocabulary refusal");
}

Catalog schema(List list = manifest) {
    return std::make_shared<const RevisionSymbols>(std::move(list));
}

auto open(ContextPtr ctx, Catalog symbols, OpenMode mode = OpenMode::OpenExisting,
          RecoveryMode recovery = RecoveryMode::Normal) {
    return MdbxRevisionStore::open(ctx, space, "vocabulary", {mode, recovery, symbols});
}

Edit row(Version version, std::uint64_t op) {
    Edit edit;
    edit.expected = std::move(version);
    edit.operation = op;
    edit.audit = {{"source", ActorId{std::uint64_t{1}}}, 1, 1};
    Content body;
    body.target = edit.audit.actor;
    body.kind = Kind::Evidence;
    body.text = "not a dictionary value";
    body.access = "team";
    body.context = "team";
    body.topic = "topics:v1/work";
    body.embedding_recipe = "vectors/v1";
    body.embedding = {1, 0};
    edit.content = body;
    return edit;
}

void typed() {
    static_assert(!std::is_constructible_v<AccessLabelId, SymbolId<SymbolKind::Topic>>);
    auto canon = schema();
    auto label = canon->resolve<KindId::AccessLabel>("team").value();
    auto context = canon->resolve<KindId::Context>("team").value();
    CHECK(canon->describe(label).version == 1 && canon->describe(context).version == 2);
    CHECK(!canon->resolve<KindId::Topic>("team"));
    CHECK(canon->resolve<KindId::EmbeddingSpace>("vectors/v1"));
    CHECK(canon->resolve<KindId::EmbeddingRecipe>("vectors/v1"));
    CHECK(!canon->resolve<KindId::Category>("host:attends"));
    auto other = manifest;
    std::reverse(other.begin(), other.end());
    auto imported = schema(other);
    CHECK(imported->resolve<KindId::AccessLabel>("team")->ordinal() != label.ordinal());
    const auto combined = canon->with_imported(*imported);
    CHECK(combined->manifest().size() == manifest.size());
    CHECK(combined->resolve<KindId::AccessLabel>("team")->ordinal() == label.ordinal());
    auto collision = other;
    collision.back().definition = "Same name, different meaning";
    refuses([&] { (void)canon->with_imported(*schema(collision)); });
    collision = other;
    collision.back().version = 2;
    refuses([&] { (void)canon->with_imported(*schema(collision)); });
    refuses([&] { (void)imported->describe(label); });
    refuses([&] { (void)schema()->describe(label); });
    RevisionSymbols ui(manifest, {{KindId::AccessLabel, "team", "Renamed team", {"staff"}}});
    CHECK(ui.display(KindId::AccessLabel, "staff") == "Renamed team");
    CHECK(ui.resolve<KindId::AccessLabel>("staff") == ui.resolve<KindId::AccessLabel>("team"));
    CHECK(!ui.ordinal(KindId::AccessLabel, "staff"));
    refuses([&] { RevisionSymbols bad(manifest, {{KindId::AccessLabel, "team", "Team", {"team"}}}); });
    other.push_back(manifest.front());
    refuses([&] { (void)schema(other); });
    other = manifest;
    other[0].version = 0;
    refuses([&] { (void)schema(other); });
    other = manifest;
    other[2].name = "bad";
    refuses([&] { (void)schema(other); });
}

EditGroup claims() {
    EditGroup group{{space, 0}, 120, first, {}};
    KnowledgeTerms terms;
    const auto axis = terms.axis("host:type", "Subject kind");
    const auto event = terms.category("host:event", "Event");
    const auto attends = terms.predicate("host:attends", "Attendee");
    group.edits.push_back(row(group.create(0), 11));
    const auto source = group.created(0);
    group.edits.push_back(row(group.create(1), 12));
    group.edits.back().content = terms.classify(source, {axis, event}, {{source}}, "team", "team");
    group.edits.push_back(row(group.create(2), 13));
    group.edits.back().content = terms.relate(source, attends, ActorRef{"participant", ActorId{std::uint64_t{3}}},
                                             {{source}}, "team", "team");
    group.edits.push_back(row(group.create(3), 14));
    group.edits.back().content->access = "staff";
    group.edits.back().content->text = "host:event";
    return group;
}

std::string value(const Table& raw, std::uint64_t key, const mdbxc::Transaction& tx) {
    std::string bytes;
    CHECK(raw.try_get(key, bytes, tx));
    return bytes;
}

void create(ContextPtr ctx) {
    auto store = open(ctx, schema(), OpenMode::CreateNew);
    auto connection = ctx->connection();
    Table raw(connection, table, {});
    auto bad = claims();
    bad.edits.back().content->access.clear();
    CHECK(store->apply_group(bad).status == Status::Invalid);
    auto before = connection->transaction(mdbxc::TransactionMode::READ_ONLY);
    CHECK(raw.count(before) == 1);
    std::atomic<bool> done{false};
    std::thread writer([&] { done = store->apply_group(claims()).status == Status::Ok; });
    writer.join();
    CHECK(done && raw.count(before) == 1);
    before.commit();
    auto after = connection->transaction(mdbxc::TransactionMode::READ_ONLY);
    CHECK(raw.count(after) == 7);
    CHECK(value(raw, 0, after).find("AMRK0004H") == 0);
    CHECK(value(raw, 1, after).find("team") == std::string::npos);
    CHECK(value(raw, 1, after).find("vectors/v1") == std::string::npos);
    CHECK(value(raw, 2, after).find("host:event") == std::string::npos);
    CHECK(value(raw, 3, after).find("host:attends") == std::string::npos);
    CHECK(value(raw, 4, after).find("host:event") != std::string::npos);
    CHECK(value(raw, 4, after).find("staff") != std::string::npos);
}

void check(ContextPtr ctx) {
    refuses([&] { (void)open(ctx, {}); });
    auto changed = manifest;
    changed[0].definition = "Different meaning";
    refuses([&] { (void)open(ctx, schema(changed)); });
    changed = manifest;
    ++changed[0].version;
    refuses([&] { (void)open(ctx, schema(changed)); });
    changed = manifest;
    std::swap(changed[0], changed[1]);
    refuses([&] { (void)open(ctx, schema(changed)); });
    changed = manifest;
    changed.pop_back();
    refuses([&] { (void)open(ctx, schema(changed)); });
    auto ui = std::make_shared<const RevisionSymbols>(manifest,
        std::vector<SymbolPresentation>{{KindId::AccessLabel, "team", "Renamed", {"staff"}}});
    auto store = open(ctx, ui);
    CHECK(store->apply_group(claims()).status == Status::Duplicate);
    CHECK(store->search({}, allowed).hits.size() == 3);
    const auto item = store->get(first, allowed).findings.at(0).record.content;
    CHECK(item.access == "team" && item.context == "team" && item.embedding_recipe == "vectors/v1");
    CHECK(item.topic == "topics:v1/work");
    CHECK(store->get(claims().created(1).id, allowed).findings.at(0).record.content.text == "host:event");
    CHECK(store->get(claims().created(2).id, allowed).findings.at(0).record.content.property
          == "am:predicate/host:attends");
    CHECK(store->get(claims().created(3).id, allowed).findings.empty());
}

void race(ContextPtr ctx, bool conflict) {
    auto other = manifest;
    if (conflict) other[0].definition = "Different definition";
    auto left = open(ctx, schema(), OpenMode::CreateNew);
    auto right = open(ctx, schema(other));
    std::atomic<int> ready{0}, ok{0}, rejected{0}, duplicate{0};
    auto attempt = [&](RevisionStore& store) {
        ++ready;
        while (ready != 2) std::this_thread::yield();
        try {
            const auto outcome = store.apply_group(claims()).status;
            if (outcome == Status::Ok) ++ok;
            else if (outcome == Status::Duplicate) ++duplicate;
            else if (outcome == Status::Conflict) ++rejected;
        } catch (const std::runtime_error&) { ++rejected; }
    };
    std::thread second(attempt, std::ref(*right));
    attempt(*left);
    second.join();
    CHECK(ok == 1 && (conflict ? rejected == 1 : duplicate + rejected == 1));
    int opened = 0;
    for (const auto& candidate : {manifest, other}) {
        try {
            auto reader = open(ctx, schema(candidate));
            if (reader->search({}, allowed).hits.size() == 3) ++opened;
        } catch (const std::runtime_error&) {}
    }
    CHECK(opened == (conflict ? 1 : 2));
}

void rollback(ContextPtr ctx) {
    auto list = manifest;
    list.push_back({KindId::AccessLabel, "guests", 1, "Visitors"});
    auto store = open(ctx, schema(list));
    auto connection = ctx->connection();
    Table raw(connection, table, {});
    // Fault injection after admission, without a production hook: occupy the
    // next record key, keeping count and the predecessor unchanged.
    auto write = connection->transaction(mdbxc::TransactionMode::WRITABLE);
    const auto old = value(raw, 0, write);
    const auto old_names = value(raw, base + 1, write);
    CHECK(raw.erase(4, write) && raw.insert(5, "collision", write));
    write.commit();
    auto request = row(store->next(), 89);
    request.content->access = "guests";
    refuses([&] { (void)store->apply(request); });
    auto read = connection->transaction(mdbxc::TransactionMode::READ_ONLY);
    std::string bytes;
    CHECK(!raw.try_get(base + 2, bytes, read) && value(raw, base + 1, read) == old_names);
    CHECK(value(raw, 0, read) == old && value(raw, 5, read) == "collision");
}

void extend(ContextPtr ctx) {
    auto initial = open(ctx, schema());
    List incoming{{KindId::AccessLabel, "guests", 1, "Visitors"}};
    for (unsigned i = 0; i < 250; ++i)
        incoming.push_back({KindId::Topic, "topic:" + std::to_string(i), 1, "Topical label"});
    incoming.push_back(manifest.front());
    const auto extended = schema()->with_imported(*schema(incoming));
    auto store = open(ctx, extended);
    auto edit = row(store->next(), 202);
    edit.content->access = "guests";
    CHECK(store->apply(edit).status == Status::Ok);
    refuses([&] { (void)initial->cut(); });
    refuses([&] { (void)open(ctx, schema()); });
    CHECK(open(ctx, extended)->get(first, allowed).findings.at(0).record.content.access == "team");
    Table raw(ctx->connection(), table, {});
    auto tx = ctx->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    CHECK(value(raw, base + 3, tx).find("topic:249") != std::string::npos);
}

void restore(ContextPtr ctx) {
    auto store = open(ctx, schema(), OpenMode::OpenExisting, RecoveryMode::Restored);
    CHECK(store->search({}, allowed).status == Status::Quarantined);
    CHECK(store->reconcile(space, {first}, "replacement") == Status::Ok);
    refuses([&] { (void)open(ctx, schema()); });
    auto copy = MdbxRevisionStore::open(ctx, {"replacement", space.scope}, "vocabulary",
        {OpenMode::OpenExisting, RecoveryMode::Normal, schema()});
    CHECK(copy->get(first, allowed).findings.empty());
    CHECK(copy->get(claims().created(1).id, allowed).findings.empty());
    CHECK(copy->cut().space.instance == "replacement");
    Table raw(ctx->connection(), table, {});
    auto tx = ctx->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    CHECK(value(raw, base + 1, tx).find("team") != std::string::npos);
    CHECK(value(raw, 1, tx).find("not a dictionary value") == std::string::npos);
}

void corrupt(ContextPtr ctx, const std::string& mode) {
    Table raw(ctx->connection(), table, {});
    auto write = ctx->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    if (mode == "descriptor") {
        auto bytes = value(raw, base + 1, write);
        bytes.back() ^= 1;
        raw.insert_or_assign(base + 1, bytes, write);
    }
    else if (mode == "missing") CHECK(raw.erase(base + 1, write));
    else {
        CHECK(mode == "wrong-kind" || mode == "unpublished");
        auto bytes = value(raw, 1, write);
        const auto pos = bytes.find(std::string("\x80\0\0\1", 4));
        CHECK(pos != std::string::npos);
        bytes[pos + 3] = mode == "wrong-kind" ? 2 : 9;
        raw.insert_or_assign(1, bytes, write);
    }
    write.commit();
    auto extended = manifest;
    extended.push_back({KindId::AccessLabel, "guests", 1, "Visitors"});
    refuses([&] { (void)open(ctx, schema(extended)); });
}

} // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 3);
    const std::string mode = argv[2];
    auto ctx = MdbxStorageContext::open(argv[1]);
    if (mode == "create") { typed(); create(ctx); }
    else if (mode == "check") check(ctx);
    else if (mode == "race" || mode == "conflict") race(ctx, mode == "conflict");
    else if (mode == "rollback") rollback(ctx);
    else if (mode == "extend") extend(ctx);
    else if (mode == "restore") restore(ctx);
    else corrupt(ctx, mode);
    std::cout << "PASS symbols " << mode << '\n';
    return 0;
} catch (const std::exception& e) {
    std::cerr << "symbols: " << e.what() << '\n';
    return 1;
}
