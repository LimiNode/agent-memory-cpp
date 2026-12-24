#include <agent_memory/infrastructure/mdbx/MdbxRevisionStore.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>

using namespace agent_memory;
using namespace agent_memory::revision;

namespace {

using Table = mdbxc::KeyValueTable<std::uint64_t, std::string>;
const Space space{"site-one", ScopeId{"home"}};
const RecordId id{std::uint64_t{1}};
const Read read_as{{"owner", 1, [](const Version&, std::string_view) { return true; }}, 12, {}};

void require(bool ok) {
    if (!ok) throw std::runtime_error("Revision durability expectation failed");
}

Content input(std::string text) {
    Content c;
    c.target = EntryRef{{"chat", ConversationId{std::uint64_t{21}}}, EntryId{std::uint64_t{2}},
                        EventRevision{std::uint64_t{3}}};
    c.kind = Kind::Observation;
    c.access = "local";
    c.text = std::move(text);
    c.observed_at = -1;
    return c;
}

Edit command(std::uint64_t revision, Action action, std::string text = {}) {
    Edit e;
    e.expected = {space,id,RecordRevision{revision}};
    e.action = action;
    e.operation = 44 + revision;
    e.audit = {{"process",ActorId{std::uint64_t{8}}}, -1, 49};
    if (!text.empty()) e.content = input(std::move(text));
    return e;
}

template<class Task>
void refuses(Task task) {
    try {
        task();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error("Expected profile refusal");
}

constexpr auto marker = "R1-previous-value-never-in-short-history-83271";
constexpr auto current = "R1-current-value-check-10733";

EditGroup proposal(std::uint64_t token) {
    EditGroup group{{space, 1}, token, RecordId{std::uint64_t{2}}, {}};
    group.edits.push_back(command(1, Action::CorrectImport, current));
    auto evidence = command(0, Action::Create, "new evidence");
    evidence.expected = group.create(0);
    evidence.content->kind = Kind::Evidence;
    group.edits.push_back(evidence);
    return group;
}

void process(const std::string& path, const std::string& mode) {
    auto context = MdbxStorageContext::open(path);
    auto connection = context->connection();
    auto open = [&](OpenOptions op) { return MdbxRevisionStore::open(context, space, "native", op); };
    const auto normal = [&] { return MdbxRevisionStore::open(context, space, "native"); };
    if (mode == "open-options") {
        refuses([&] { open({OpenMode::OpenExisting}); });
        refuses([&] { open({OpenMode::CreateNew, RecoveryMode::Restored}); });
        refuses([&] { open({OpenMode::OpenOrCreate, RecoveryMode::Restored}); });
        refuses([&] { open({static_cast<OpenMode>(255)}); });
        refuses([&] { open({OpenMode::OpenExisting, static_cast<RecoveryMode>(255)}); });
        auto created = normal();
        require(created->cut().sequence == 0);
        require(created->apply(command(0, Action::Create, marker)).status == Status::Ok);
        require(normal()->get(id, read_as).findings.at(0).record.content.text == marker);
        refuses([&] { open({OpenMode::CreateNew}); });
        refuses([&] { MdbxRevisionStore::open(context, {"other", space.scope}, "native"); });
        require(created->cut().sequence == 1);
        return;
    }
    if (mode == "open-race" || mode == "create-race") {
        const bool exclusive = mode == "create-race";
        std::atomic<int> ready{0}, opened{0};
        const auto run = [&] {
            ++ready;
            while (ready.load() != 4) std::this_thread::yield();
            try {
                auto handle = exclusive ? open({OpenMode::CreateNew}) : normal();
                if (!handle->cut().sequence) ++opened;
            } catch (const std::exception&) {}
        };
        std::thread a(run), b(run), c(run);
        run();
        a.join();
        b.join();
        c.join();
        require(opened == (exclusive ? 1 : 4));
        require(normal()->cut().sequence == 0);
        return;
    }
    if (mode == "empty-table") {
        Table raw(connection, "native_revision_r1");
        require(raw.empty());
        return;
    }
    if (mode == "create") {
        refuses([&] { open({OpenMode::OpenExisting}); });
        auto store = open({OpenMode::CreateNew});
        auto result = store->apply(command(0, Action::Create, marker));
        require(result.status == Status::Ok);
        require(store->get(id, read_as).findings.at(0).record.content.observed_at.value() == -1);
        refuses([&] { open({OpenMode::CreateNew}); });
        refuses([&] { MdbxRevisionStore::open(context, {"other", space.scope}, "native", {OpenMode::OpenExisting}); });
        return;
    }
    if (mode == "wrong-order") {
        mdbxc::KeyValueTable<std::string,std::string> wrong(connection, "native_revision_r1");
        return;
    }
    if (mode == "refuse-create") {
        refuses(normal);
        refuses([&] { open({OpenMode::CreateNew}); });
        mdbxc::KeyValueTable<std::string,std::string> untouched(connection, "native_revision_r1", {});
        require(untouched.dbi_flags() == mdbxc::get_mdbx_flags<std::string>() && untouched.empty());
        return;
    }
    if (mode == "cut-before" || mode == "missing" || mode == "tag" || mode == "schema"
        || mode == "max-sequence" || mode == "trailing") {
        Table raw(connection, "native_revision_r1", {});
        auto txn = connection->transaction(mdbxc::TransactionMode::WRITABLE);
        if (mode == "cut-before") {
            raw.insert_or_assign(0, "not committed", txn);
            require(raw.erase(1, txn));
            std::_Exit(32);
        }
        if (mode == "max-sequence") {
            std::string header;
            require(raw.try_get(0, header, txn));
            const auto offset = header.find("home");
            require(offset != std::string::npos && header.size() >= offset + 12);
            header.replace(offset + 4, 8, 8, static_cast<char>(255));
            raw.insert_or_assign(0, header, txn);
        }
        if (mode == "trailing") {
            std::string row;
            require(raw.try_get(1, row, txn));
            raw.insert_or_assign(1, row + "extra", txn);
        }
        if (mode == "missing") require(raw.erase(1, txn));
        if (mode == "schema") raw.insert_or_assign(0, "future", txn);
        if (mode == "tag") {
            std::string row;
            require(raw.try_get(1, row, txn));
            const auto offset = row.find("chat");
            require(offset != std::string::npos && offset > 5 && row[offset - 5] == 0);
            row[offset - 5] = static_cast<char>(200);
            raw.insert_or_assign(1, row, txn);
        }
        txn.commit();
        return;
    }
    if (mode == "refuse") {
        refuses(normal);
        refuses([&] { open({OpenMode::CreateNew}); });
        refuses([&] { open({OpenMode::OpenExisting}); });
        return;
    }
    if (mode == "drop-receipt" || mode == "legacy") {
        Table raw(connection, "native_revision_r1", {});
        auto txn = connection->transaction(mdbxc::TransactionMode::WRITABLE);
        if (mode == "drop-receipt") {
            require(raw.erase(std::numeric_limits<std::uint64_t>::max(), txn));
        } else {
            // Same row grammar. Model the pre-group header on an ungrouped fixture.
            std::string header;
            require(raw.try_get(0, header, txn) && header.substr(0, 9) == "AMRK0002H");
            const auto offset = header.find("home");
            require(offset != std::string::npos);
            header.erase(offset + 4 + 3 * 8 + 1, 8);
            header.replace(0, 9, "AMRK0001H");
            raw.insert_or_assign(0, header, txn);
        }
        txn.commit();
        return;
    }
    const Space forked{"restored-site", space.scope};
    auto store = mode == "check-restored" || mode == "check-fork"
        ? MdbxRevisionStore::open(context, forked, "native", {OpenMode::OpenExisting})
        : open({OpenMode::OpenExisting, mode == "restore" ? RecoveryMode::Restored : RecoveryMode::Normal});
    if (mode == "group-no-reply") {
        require(store->apply_group(proposal(900)).status == Status::Ok);
        std::_Exit(34);
    } else if (mode == "group-advance") {
        const auto result = store->apply(command(2, Action::CorrectImport, "later"));
        require(result.status == Status::Ok && result.cut.sequence == 3);
    } else if (mode == "group-replay") {
        const auto request = proposal(900);
        const auto result = store->apply_group(request);
        require(result.status == Status::Duplicate && result.cut.sequence == 2 &&
            result.versions.size() == 2 && result.versions.back() == request.created(0));
        require(store->apply_group(proposal(901)).status == Status::Conflict);
        require(store->get(id, read_as).findings.at(0).record.content.text == "later");
        require(store->cut().sequence == 3 && store->next().id.value() == 3);
    } else if (mode == "check-legacy") {
        auto bad = command(0, Action::Create);
        bad.expected = store->next();
        const auto first = store->get(id, read_as).findings.at(0).record.version;
        Content nested;
        nested.access = "local";
        nested.target = first;
        nested.text = "quoted";
        nested.alternatives = {{first}};
        bad.content = nested;
        require(store->apply(bad).status == Status::Invalid);
        require(store->apply_group(proposal(900)).status == Status::Invalid);
        require(store->apply(command(1, Action::CorrectImport, current)).status == Status::Ok);
    } else if (mode == "check-max") {
        const auto before = store->cut();
        require(before.sequence == std::numeric_limits<std::uint64_t>::max());
        require(store->apply(command(1, Action::CorrectImport, current)).status == Status::Overflow);
        require(store->advance_policy(store->policy()) == Status::Overflow);
        require(store->cut() == before);
    } else if (mode == "check-original") {
        require(store->cut().sequence == 1);
        require(store->get(id, read_as).findings.at(0).record.content.text == marker);
    } else if (mode == "cut-after") {
        require(store->apply(command(1, Action::CorrectImport, current)).status == Status::Ok);
        std::_Exit(33);
    } else if (mode == "check-after") {
        require(store->cut().sequence == 2);
        require(store->apply(command(1, Action::CorrectImport, current)).status == Status::Duplicate);
        require(store->get(id, read_as).findings.at(0).record.content.text == current);
        require(store->history(id, read_as, 20).events.at(0).details->content.text == marker);
    } else if (mode == "erase") {
        require(store->apply(command(2, Action::Erase)).status == Status::Ok);
    } else if (mode == "restore" || mode == "reconcile") {
        require(normal()->get(id, read_as).status == Status::Quarantined);
        require(store->get(id, read_as).status == Status::Quarantined);
        require(store->search({}, read_as).status == Status::Quarantined);
        require(store->apply(command(1, Action::CorrectImport, current)).status == Status::Quarantined);
        if (mode == "restore") return;
        require(store->reconcile({"wrong", space.scope}, {id}, forked.instance) == Status::Invalid);
        require(store->reconcile(space, {id}, space.instance) == Status::Invalid);
        require(store->reconcile(space, {RecordId{std::uint64_t{42}}}, forked.instance) == Status::Conflict);
        require(store->get(id, read_as).status == Status::Quarantined);
        require(store->reconcile(space, {id}, forked.instance) == Status::Ok);
        require(store->cut().space == forked && store->next().space == forked);
        // A writer prepared against a newer discarded branch may have
        // allocated exactly the next number. Do not reissue its Version.
        auto obsolete = command(0, Action::Create, "from a discarded branch");
        obsolete.expected.id = RecordId{std::uint64_t{2}};
        std::get<EntryRef>(obsolete.content->target).entry = EntryId{std::uint64_t{3}};
        require(store->apply(obsolete).status == Status::Invalid);
    } else if (mode == "check-restored" || mode == "check-erased") {
        if (mode == "check-restored") refuses([&] { open({OpenMode::OpenExisting}); });
        require(store->get(id, read_as).status == Status::Unavailable);
        auto retry = command(0, Action::Create, marker);
        retry.expected = store->next();
        require(store->apply(retry).status == Status::Unavailable);
        Table raw(connection, "native_revision_r1", {});
        std::vector<std::pair<std::uint64_t,std::string>> rows;
        raw.load(rows);
        require(rows.size() == 2);
        for (const auto& row : rows) {
            require(row.second.find(marker) == std::string::npos);
            require(row.second.find(current) == std::string::npos);
        }
    } else if (mode == "shorten" || mode == "journal") {
        auto e = command(2, Action::SetRetention);
        e.retention = mode == "shorten" ? Retention::RevisionOnly : Retention::Journal;
        require(store->apply(e).status == Status::Ok);
    } else if (mode == "check-short" || mode == "check-journal") {
        Table raw(connection, "native_revision_r1", {});
        std::vector<std::pair<std::uint64_t,std::string>> rows;
        raw.load(rows);
        require(rows.size() == 2);
        for (const auto& row : rows) require(row.second.find(marker) == std::string::npos);
        require(store->get(id, read_as).findings.at(0).record.content.text == current);
        const auto history = store->history(id, read_as, 10);
        if (mode == "check-short") require(history.status == Status::HistoryUnavailable);
        else {
            require(history.status == Status::Ok && history.events.size() == 3);
            require(!history.events.at(0).details && !history.events.at(1).details);
            require(history.events.at(1).action == Action::CorrectImport);
        }
    } else if (mode == "cascade" || mode == "seed-fork") {
        auto apply = [&](Version expected, Kind kind, std::string text, Proof proof) {
            Content body;
            body.target = ActorRef{"lab", ActorId{std::uint64_t{11}}};
            body.kind = kind;
            body.text = std::move(text);
            body.access = "local";
            auto edit = command(0, Action::Create);
            if (kind == Kind::Projection) {
                edit.action = Action::Publish;
                edit.policy = store->policy();
                body.alternatives = {std::move(proof)};
            }
            edit.operation = store->cut().sequence + 1;
            edit.expected = std::move(expected);
            if (edit.expected.revision.empty()) edit.retention = Retention::Full;
            edit.content = std::move(body);
            auto result = store->apply(edit);
            require(result.status == Status::Ok);
            return result.version;
        };
        auto root = store->get(id,read_as).findings.at(0).record.version;
        auto second = apply(store->next(), Kind::Evidence, "independent", {});
        auto x = apply(store->next(), Kind::Projection, "old-a-731", {root});
        auto y = apply(store->next(), Kind::Projection, "old-b-983", {x});
        auto z = apply(store->next(), Kind::Projection, "old-c-357", {y});
        auto new_x = apply(x, Kind::Projection, "new-a-642", {second});
        apply(z, Kind::Projection, "new-c-542", {new_x});
        if (mode == "seed-fork") {
            auto report = command(0, Action::Create);
            report.expected = store->next();
            Content nested;
            nested.target = second;
            nested.object = new_x;
            nested.property = "speech:reports";
            nested.alternatives = {{second, new_x}};
            nested.access = "local";
            report.content = nested;
            require(store->apply(report).status == Status::Ok);
        }
        if (mode == "cascade") require(store->apply(command(1, Action::Erase)).status == Status::Ok);
    } else if (mode == "fork") {
        require(store->get(id, read_as).status == Status::Quarantined);
        require(store->reconcile(space, {}, forked.instance) == Status::Ok);
        auto head = store->get(RecordId{std::uint64_t{3}}, read_as);
        require(head.findings.at(0).grounds.at(0).space == forked);
    } else if (mode == "check-fork") {
        auto stale = read_as;
        stale.known_at = Cut{space, 3};
        const auto card = RecordId{std::uint64_t{3}};
        require(store->get(card, stale).status == Status::HistoryUnavailable);
        stale.known_at->space = forked;
        const auto former = store->get(card, stale);
        const auto& finding = former.findings.at(0);
        require(finding.record.version.space == forked && finding.record.since.space == forked);
        require(finding.grounds.at(0).space == forked && finding.grounds.at(0).id == id);
        const auto nested = store->get(RecordId{std::uint64_t{6}}, read_as);
        const auto& claim = nested.findings.at(0);
        require(std::get<Version>(claim.record.content.target).space == forked);
        require(std::get<Version>(*claim.record.content.object).space == forked);
        require(claim.grounds == Proof{std::get<Version>(claim.record.content.target),
                                      std::get<Version>(*claim.record.content.object)});
        refuses([&] { open({OpenMode::OpenExisting}); });
    } else if (mode == "inspect-cascade") {
        Table raw(connection, "native_revision_r1", {});
        std::vector<std::pair<std::uint64_t,std::string>> rows;
        raw.load(rows);
        require(rows.size() == 6);
        for (const auto& row : rows) {
            for (auto deleted : {marker,"old-a-731","old-b-983","old-c-357"}) {
                require(row.second.find(deleted) == std::string::npos);
            }
        }
        require(store->get(RecordId{std::uint64_t{3}}, read_as).findings.at(0).record.content.text == "new-a-642");
        require(store->get(RecordId{std::uint64_t{5}}, read_as).findings.at(0).record.content.text == "new-c-542");
    } else if (mode == "group-race") {
        auto peer = open({OpenMode::OpenExisting});
        auto reader = open({OpenMode::OpenExisting});
        std::atomic<int> ready{0};
        std::atomic<bool> consistent{true};
        GroupResult x, y;
        const auto write = [&](RevisionStore& handle, std::uint64_t token, GroupResult& result) {
            ++ready;
            while (ready.load() < 3) std::this_thread::yield();
            result = handle.apply_group(proposal(token));
        };
        std::thread a(write, std::ref(*store), 700, std::ref(x));
        std::thread b(write, std::ref(*peer), 701, std::ref(y));
        ++ready;
        for (int i = 0; i != 20; ++i) {
            auto page = reader->search({}, read_as);
            if (page.status != Status::Ok || page.hits.empty() || page.hits.size() > 2) {
                consistent = false;
                break;
            }
            for (const auto& hit : page.hits)
                if (hit.finding.record.since.sequence != page.hits.size()) consistent = false;
        }
        a.join();
        b.join();
        require(consistent && ((x.status == Status::Ok && y.status == Status::Conflict)
                || (x.status == Status::Conflict && y.status == Status::Ok)));
        require(store->cut().sequence == 2 && peer->next().id.value() == 3);
    } else if (mode == "two-handles") {
        auto peer = open({OpenMode::OpenExisting});
        const auto first = command(1, Action::CorrectImport, "first");
        auto second = command(1, Action::CorrectImport, "second");
        second.operation += 31;
        std::atomic<int> ready{0};
        Result x, y;
        auto work = [&](RevisionStore& handle, const Edit& edit, Result& result) {
            ++ready;
            while (ready.load() < 2) std::this_thread::yield();
            result = handle.apply(edit);
        };
        std::thread a(work, std::ref(*store), std::cref(first), std::ref(x));
        std::thread b(work, std::ref(*peer), std::cref(second), std::ref(y));
        a.join();
        b.join();
        require((x.status == Status::Ok && y.status == Status::Conflict)
                || (x.status == Status::Conflict && y.status == Status::Ok));
        require(peer->cut() == store->cut() && store->cut().sequence == 2);
    } else {
        throw std::invalid_argument("Unknown mode");
    }
}

} // namespace

int main(int argc, char** argv) try {
    require(argc == 3);
    process(argv[1], argv[2]);
    std::cout << "PASS " << argv[2] << '\n';
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
