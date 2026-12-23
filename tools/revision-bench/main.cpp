// Standalone installed-package diagnostic. All inputs are synthetic.
#include <agent_memory/infrastructure/mdbx/MdbxRevisionStore.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <stdexcept>
#include <vector>

using namespace agent_memory;
using namespace agent_memory::revision;

namespace {

using Clock = std::chrono::steady_clock;
const Space space{"bench", ScopeId{"tenant"}};
const Read reader{{"group", 1, [](const Version&, std::string_view s) { return s == "visible"; }}, 20, {}};
ActorRef actor(std::uint64_t id) { return {"bench", ActorId{id}}; }
EntryRef message(std::uint64_t id) {
    return {{"bench", ConversationId{std::uint64_t{1}}}, EntryId{id}, EventRevision{std::uint64_t{1}}};
}

void check(bool pass) {
    if (!pass) throw std::runtime_error("Revision benchmark correctness");
}

// Benchmark-only, single-space, fully versioned author postings for this
// fixture (one author per observation and at most one equivalence edge).
// No materialized text or audience decisions survive the initial read.
struct Entry {
    RecordId observation;
    RecordRevision observed;
    RecordId claim;
    RecordRevision asserted;
    RecordId edge;
    RecordRevision joined;
};

struct Postings {
    Cut cut;
    std::map<std::uint64_t, std::vector<Entry>> by_actor;
    std::size_t count = 0;
};

struct Work {
    std::string path;
    std::size_t n;
    std::size_t fan;
    std::unique_ptr<RevisionStore> store;
    std::uint64_t op = 0;
    Version evidence;
    Version link;
    Content edge;
    Query query;
    Read history;
    std::size_t step = 0;
    std::vector<Postings> archived;

    void open(OpenOptions mode) {
        store = MdbxRevisionStore::open(MdbxStorageContext::open(path), space, "bench", mode);
    }

    template<class F>
    void measure(const std::string& label, F fn) {
        const auto start = Clock::now();
        auto count = fn();
        auto elapsed = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        std::cout << n << ',' << fan << ',' << label << ',' << step << ','
                  << elapsed << ',' << count << ',' << std::filesystem::file_size(path) << '\n';
    }

    Result apply(Version expected, Action action, std::optional<Content> body = std::nullopt) {
        Edit edit;
        edit.expected = std::move(expected);
        edit.operation = ++op;
        edit.action = action;
        edit.audit = {actor(7), 20, 1};
        edit.content = std::move(body);
        auto result = store->apply(edit);
        check(result.status == Status::Ok);
        return result;
    }

    std::vector<RecordId> ids(Query q, const Read& read) const {
        auto page = store->search(q, read);
        check(page.status == Status::Ok && !page.next);
        std::vector<RecordId> result;
        for (const auto& hit : page.hits) result.push_back(hit.finding.record.version.id);
        return result;
    }

    void seed() {
        query.by = ByParty{actor(2), Role::Author, {}, {}};
        query.page_size = n + 1;
        query.max_candidates = n + 1;
        Content x;
        x.target = actor(3);
        x.access = "visible";
        x.kind = Kind::Evidence;
        x.text = "independent support";
        evidence = apply(store->next(), Action::Create, x).version;
        for (std::size_t i = 0; i < n; ++i) {
            Content msg;
            msg.kind = Kind::Observation;
            msg.target = message(i + 1);
            msg.access = "visible";
            msg.text = "unchanged synthetic source " + std::to_string(i + 1);
            auto v = apply(store->next(), Action::Create, msg).version;
            Content claim;
            claim.kind = Kind::Claim;
            claim.target = msg.target;
            claim.access = "visible";
            claim.role = Role::Author;
            claim.object = actor(i < fan ? 1 : i + 10);
            claim.alternatives = i < fan ? std::vector<Proof>{{v,evidence}} : std::vector<Proof>{{v}};
            apply(store->next(), Action::Create, claim);
        }
        edge.kind = Kind::Claim;
        edge.target = actor(1);
        edge.object = actor(2);
        edge.role = Role::Same;
        edge.access = "visible";
        edge.alternatives = {{evidence}};
        link = apply(store->next(), Action::Create, edge).version;
        history = reader;
        history.known_at = store->cut();
        check(ids(query, history).size() == fan);
    }

    std::size_t materialize() {
        Postings view;
        view.cut = store->cut();
        Query all;
        all.kind = Kind::Claim;
        all.page_size = n + 1;
        auto page = store->search(all, {reader.access, 20, view.cut});
        check(page.status == Status::Ok && !page.next);
        const auto join = store->get(link.id, {reader.access, 20, view.cut});
        for (const auto& hit : page.hits) {
            const auto& claim = hit.finding.record;
            if (claim.content.role != Role::Author) continue;
            const auto& source = hit.finding.grounds.at(0);
            const auto owner = std::get<ActorRef>(*claim.content.object).id.value();
            Entry e{source.id, source.revision, claim.version.id, claim.version.revision, {}, {}};
            view.by_actor[owner].push_back(e);
            ++view.count;
            if (owner == 1 && join.status == Status::Ok) {
                e.edge = link.id;
                e.joined = join.findings.at(0).record.version.revision;
                view.by_actor[2].push_back(e);
                ++view.count;
            }
        }
        check(view.count == n + (join.status == Status::Ok ? fan : 0));
        archived.push_back(std::move(view));
        return archived.back().count;
    }

    std::vector<RecordId> readmit(const Read& read) const {
        const auto snapshot = std::lower_bound(archived.begin(), archived.end(), read.known_at->sequence,
            [](const Postings& p, auto seq) { return p.cut.sequence < seq; });
        check(snapshot != archived.end() && snapshot->cut == *read.known_at);
        const auto it = snapshot->by_actor.find(2);
        if (it == snapshot->by_actor.end()) return {};
        std::vector<RecordId> results;
        auto get = [&](RecordId id, RecordRevision revision) -> std::optional<Record> {
            auto result = store->get(id, read);
            if (result.status == Status::Unavailable) return {};
            check(result.status == Status::Ok);
            auto& record = result.findings.at(0).record;
            check(record.version.revision == revision);
            return std::move(record);
        };
        for (const auto& entry : it->second) {
            auto obs = get(entry.observation, entry.observed);
            if (!obs || obs->use != Use::Normal) continue;
            auto author = get(entry.claim, entry.asserted);
            if (!author) continue;
            auto joined = get(entry.edge, entry.joined);
            if (!joined) continue;
            check(obs->content.target == author->content.target && obs->content.kind == Kind::Observation);
            check(author->content.role == Role::Author && author->content.object == joined->content.target);
            check(joined->content.role == Role::Same && joined->content.object == query.by->party);
            results.push_back(obs->version.id);
        }
        return results;
    }

    // Account for reads charged to this fresh process by the Linux guest.
    // These are not measurements of the host filesystem or physical media.
    static std::optional<std::uint64_t> charged_reads() {
#if defined(__linux__)
        std::ifstream counters("/proc/self/io");
        std::string name;
        std::uint64_t value = 0;
        while (counters >> name >> value) {
            if (name == "read_bytes:") return value;
        }
#endif
        return std::nullopt;
    }

    void fresh() {
        auto initial = charged_reads();
        measure("process-open", [&] { open({OpenMode::OpenExisting}); return n * 2 + 2; });
        query.by = ByParty{actor(2), Role::Author, {}, {}};
        query.page_size = n + 1;
        measure("process-first-current", [&] {
            auto v = ids(query, reader);
            check(v.size() == fan);
            return v.size();
        });
        history = reader;
        history.known_at = Cut{space, 2*n+2};
        measure("process-first-history", [&] {
            auto v = ids(query, history);
            check(v.size() == fan);
            return v.size();
        });
        auto total = charged_reads();
        if (initial && total) measure("process-read-bytes", [&] { return *total - *initial; });
    }

    void samples(std::size_t repeats, std::size_t scans) {
        Query oracle = query;
        oracle.full_scan = true;
        std::vector<RecordId> expected;
        for (std::size_t i = 0; i < fan; ++i) expected.emplace_back(std::uint64_t{2} * (i + 1));
        for (step = 0; step < repeats; ++step) {
            measure("warm-current", [&] { check(ids(query, reader) == expected); return fan; });
            measure("warm-history", [&] { check(ids(query, history) == expected); return fan; });
            if (step < scans) {
                measure("warm-scan", [&] { check(ids(oracle, reader) == expected); return fan; });
                measure("history-scan", [&] { check(ids(oracle, history) == expected); return fan; });
            }
            measure("versioned-build", [&] { return materialize(); });
            measure("split", [&] {
                auto result = apply(link, Action::Withdraw);
                link = result.version;
                return result.affected;
            });
            check(ids(query, reader).empty());
            measure("versioned-split", [&] { return materialize(); });
            const auto joined = archived[archived.size()-2].cut;
            const auto split = archived.back().cut;
            measure("versioned-copy-ids-only", [&] {
                auto copy = archived[archived.size()-2].by_actor.at(2);
                check(copy.size() == fan);
                return copy.size();
            });
            measure("versioned-readmit", [&] {
                check(readmit({reader.access, 20, joined}) == expected);
                return fan;
            });
            check(readmit({reader.access, 20, split}).empty());
            auto denied = reader;
            denied.known_at = joined;
            denied.access.allows = [&](const Version& v, std::string_view) { return v.id != evidence.id; };
            check(ids(query, denied).empty() && readmit(denied).empty());
            measure("join", [&] {
                auto result = apply(link, Action::Reinstate);
                link = result.version;
                return result.affected;
            });
            measure("rebuild", [&] { store->rebuild(); return n * 2 + 2; });
            store.reset();
            measure("reopen", [&] { open({OpenMode::OpenExisting}); return n * 2 + 2; });
            measure("first-current", [&] { check(ids(query, reader) == expected); return fan; });
        }
        check(readmit(history) == expected);
        std::size_t retained = 0;
        for (const auto& snapshot : archived) retained += snapshot.count * sizeof(Entry);
        measure("versioned-min-entry-bytes", [&] { return retained; });
        measure("current-min-entry-bytes", [&] { return (n + fan) * sizeof(Entry); });
    }

    // Test-only accounting after closing the tested attachment. Never count
    // file preallocation or the lock file as logical record payload.
    std::size_t live_bytes() const {
        auto context = MdbxStorageContext::open(path);
        mdbxc::KeyValueTable<std::uint64_t, std::string> raw(
            context->connection(), "bench_revision_r1", {});
        std::vector<std::pair<std::uint64_t, std::string>> rows;
        raw.load(rows);
        check(rows.size() == n * 2 + 3);
        std::size_t bytes = 0;
        for (const auto& row : rows) bytes += sizeof(row.first) + row.second.size();
        return bytes;
    }

    void edits_and_cleanup(std::size_t repeats) {
        Content ev;
        ev.kind = Kind::Evidence;
        ev.access = "visible";
        ev.target = actor(3);
        ev.text = "replacement";
        store.reset();
        const auto initial = path;
        measure("live-bytes", [&] { return live_bytes(); });
        for (step = 0; step < repeats; ++step) {
            path = initial + ".edit-" + std::to_string(step);
            // Copy only a closed synthetic profile, outside the timer.
            check(std::filesystem::copy_file(initial, path));
            open({OpenMode::OpenExisting});
            Version corrected;
            measure("edit", [&] {
                auto result = apply(evidence, Action::Correct, ev);
                corrected = result.version;
                check(result.affected == fan + 2);
                return result.affected;
            });
            check(ids(query, reader).empty());
            measure("cleanup", [&] {
                auto result = apply(corrected, Action::Erase);
                check(result.cleanup.dependent_rows_removed == fan + 1);
                return result.cleanup.dependent_rows_removed;
            });
            check(ids(query, reader).empty() && readmit(history).empty());
            store.reset();
            if (!step) measure("cleaned-live-bytes", [&] { return live_bytes(); });
            check(std::filesystem::remove(path));
        }
        path = initial;
    }
};

} // namespace

int main(int argc, char** argv) try {
    if (argc != 5 && argc != 6) throw std::invalid_argument("file n fan repeats (0 = read-only) [oracle samples]");
    Work w;
    w.path = argv[1];
    w.n = std::stoul(argv[2]);
    w.fan = std::stoul(argv[3]);
    const auto repeats = std::stoul(argv[4]);
    check(w.n && w.fan <= w.n && w.fan);
    std::cout << std::fixed << std::setprecision(3);
    std::cout << "size,fanout,op,sample,us,count,file_bytes\n";
    if (!repeats) {
        check(std::filesystem::is_regular_file(w.path));
        w.fresh();
        return 0;
    }
    check(!std::filesystem::exists(w.path));
    w.measure("create", [&] { w.open({OpenMode::CreateNew}); return 0; });
    w.measure("seed", [&] { w.seed(); return 2*w.n+2; });
    const auto scans = argc == 6 ? std::stoul(argv[5]) : repeats;
    check(scans && scans <= repeats);
    w.samples(repeats, scans);
    w.edits_and_cleanup(repeats);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
