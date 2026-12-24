// An installed C++17 application; no raw database API, models or test helpers.
#include <agent_memory/domain/KnowledgeTerms.hpp>
#include <agent_memory/storage/RevisionStore.hpp>
#if defined(AGENT_MEMORY_REVISION_DURABLE)
#include <agent_memory/infrastructure/mdbx/MdbxRevisionStore.hpp>
#endif

#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace agent_memory;
using namespace agent_memory::revision;

namespace {

void check(bool ok) {
    if (!ok) throw std::runtime_error("Revision consumer expectation failed");
}

ActorRef actor(std::uint64_t id) { return {"reader", ActorId{id}}; }

Target entry(std::uint64_t id) {
    return EntryRef{{"demo", ConversationId{std::uint64_t{1}}}, EntryId{id}, EventRevision{std::uint64_t{1}}};
}

Content observation(Target target, std::string text) {
    Content c;
    c.kind = Kind::Observation;
    c.target = std::move(target);
    c.text = std::move(text);
    c.access = "local";
    return c;
}

Content author(Target target, Target who, Version evidence) {
    auto claim = observation(std::move(target), {});
    claim.kind = Kind::Claim;
    claim.role = Role::Author;
    claim.object = std::move(who);
    claim.cardinality = Cardinality::Exclusive;
    claim.alternatives = {{evidence}};
    return claim;
}

} // namespace

int main(int argc, char** argv) try {
#if defined(AGENT_MEMORY_REVISION_DURABLE)
    const bool verify = argc == 3 && std::string_view(argv[2]) == "verify";
    if ((!verify && argc != 2) || std::filesystem::exists(argv[1]) != verify) {
        throw std::invalid_argument("Provide a new MDBX path or an existing path followed by verify");
    }
#else
    static_cast<void>(argv);
    check(argc == 1);
#endif
    const Space space{"consumer", ScopeId{"personal"}};
    const Target alice = actor(1), bob = actor(2);
    const Read read{{"self", 1, [](const Version&, std::string_view label) { return label == "local"; }},
                    20, std::nullopt};
#if defined(AGENT_MEMORY_REVISION_DURABLE)
    auto context = MdbxStorageContext::open(argv[1]);
    auto store = verify ? MdbxRevisionStore::open(context, space, "demo", {OpenMode::OpenExisting})
                        : MdbxRevisionStore::open(context, space, "demo");
    if (verify) {
        auto check_author = [&](std::uint64_t id, const Read& cut, const Target& expected) {
            auto answer = store->resolve({entry(id), Role::Author, {}, {}}, cut);
            check(answer.status == Status::Ok && answer.truth == Truth::Supported);
            check(answer.findings.at(0).record.content.object == expected);
        };
        check_author(1, read, bob);
        check_author(1, {read.access, read.valid_at, Cut{space,2}}, alice);
        check_author(47, read, bob);
        check(store->get(RecordId{std::uint64_t{3}}, read).status == Status::Unavailable);
        Query query;
        query.mode = Retrieval::Lexical;
        query.text = "coffee";
        auto result = store->search(query, read);
        check(result.status == Status::Ok && result.hits.empty());
        std::cout << "PASS relocated revision consumer, old cut and forgotten content\n";
        return 0;
    }
#else
    auto store = std::make_unique<RevisionStore>(space);
#endif
    std::uint64_t token = 0;
    auto write = [&](Version expected, Action action, std::optional<Content> body) {
        Edit edit;
        edit.expected = std::move(expected);
        edit.action = action;
        edit.operation = ++token;
        edit.content = std::move(body);
        edit.audit = {actor(7), 100, 4};
        if (action == Action::Publish) edit.policy = store->policy();
        auto result = store->apply(edit);
        check(result.status == Status::Ok);
        return result.version;
    };
    auto add = [&](Content value) {
        return write(store->next(), Action::Create, std::move(value));
    };
    auto who = [&](const Target& record, const Read& as_of) {
        auto answer = store->resolve({record, Role::Author, {}, {}}, as_of);
        check(answer.truth == Truth::Supported);
        return answer.findings.at(0).record.content.object.value();
    };

    auto book = add(observation(entry(1), "First edition"));
    auto writer = add(author(entry(1), alice, book));
    auto previous = read;
    previous.known_at = store->cut();
    write(writer, Action::Correct, author(entry(1), bob, book));
    check(who(entry(1), previous) == alice && who(entry(1), read) == bob);

    Account account{{"mail","service","accounts","account",{},ExternalObjectKey{std::uint64_t{123}}}};
    auto message = observation(entry(46), "Does not like coffee");
    message.account = account;
    message.observed_at = 6;
    auto source = add(message);
    message.target = entry(47);
    message.text = "Shared account exception";
    auto other = add(message);
    auto on_duty = author(account, alice, other);
    on_duty.valid = Validity::between(5, 11);
    add(on_duty);
    add(author(entry(47), bob, other));
    check(who(entry(46), read) == alice && who(entry(47), read) == bob);

    auto preference = observation(alice, "likes coffee");
    preference.kind = Kind::Claim;
    preference.property = "preference";
    preference.alternatives = {{source}};
    auto error = add(preference);
    auto summary = observation(alice, "recommend coffee");
    summary.kind = Kind::Projection;
    summary.alternatives = {{error}};
    summary.embedding = {1,0};
    summary.embedding_recipe = "words-v1";
    write(store->next(), Action::Publish, summary);
    Query q;
    q.kind = Kind::Projection;
    q.mode = Retrieval::Hybrid;
    q.text = "coffee";
    q.embedding = {1,0};
    q.embedding_recipe = "words-v1";
    auto before = store->prepare(q, read);
    check(!store->context(before, read.access, 256).text.empty());
    preference.text = "dislikes coffee";
    auto correct = write(error, Action::Correct, preference);
    check(store->get(source.id, read).findings.at(0).record.version == source);
    check(store->deliver(before, read.access).status == Status::Stale);
    check(store->search(q, read).hits.empty());
    // Predict both IDs from the same predecessor. Neither record is visible
    // until the operation and its receipt commit together.
    auto group = store->plan_group(501);
    Edit note;
    note.expected = group.create(0);
    note.operation = 1;
    note.audit = {actor(7), 120, 1};
    note.content = observation(entry(48), "New edition");
    Edit attribution = note;
    attribution.expected = group.create(1);
    attribution.content = author(entry(48), alice, group.created(0));
    KnowledgeTerms terms;
    const auto form = terms.axis("memory:form", "Form of memory");
    const auto episodic = terms.category("memory:episodic", "Episode");
    Edit label = note;
    label.expected = group.create(2);
    label.content = terms.classify(group.created(0), {form, episodic}, {{group.created(0)}}, "local");
    group.edits = {note, attribution, label};
    const auto committed = store->apply_group(group);
    check(committed.status == Status::Ok && committed.versions.at(1) == group.created(1));
    write(source, Action::Erase, std::nullopt);
#if defined(AGENT_MEMORY_REVISION_DURABLE)
    store.reset();
    context.reset();

    store = MdbxRevisionStore::open(MdbxStorageContext::open(argv[1]), space, "demo", {OpenMode::OpenExisting});
#else
    store->rebuild();
#endif
    check(store->get(source.id, read).status == Status::Unavailable);
    const auto retry = store->apply_group(group);
    check(retry.status == Status::Duplicate && retry.cut == committed.cut && who(entry(48), read) == alice);
    const auto labels = store->resolve(terms.classes(group.created(0), form), read);
    check(labels.truth == Truth::Supported && labels.findings.size() == 1);
    check(terms.recognize(labels.findings.at(0).record.content).value().category == episodic);
    check(store->get(correct.id, read).status == Status::Unavailable);
    check(who(entry(1), previous) == alice && who(entry(1), read) == bob);
    check(who(entry(47), read) == bob);
    std::cout << "PASS installed C++17: book, shared account, correction, search, erasure, reload\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
