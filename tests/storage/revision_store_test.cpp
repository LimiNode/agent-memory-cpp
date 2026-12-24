#include <agent_memory/lexical/StandardTokenizer.hpp>
#include <agent_memory/storage/RevisionStore.hpp>
#include <agent_memory/index/CoordinateSignBinaryEncoder.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <thread>

#if defined(AM_REVISION_REOPEN)
#include <agent_memory/infrastructure/mdbx/MdbxRevisionStore.hpp>
#endif

using namespace agent_memory;
using namespace agent_memory::revision;

namespace {

static_assert(!std::is_constructible_v<RecordRevision, RecordId>);
static_assert(!std::is_constructible_v<RecordId, RecordRevision>);
static_assert(!std::is_constructible_v<RecordId, int>);
static_assert(!std::is_convertible_v<std::uint64_t, RecordRevision>);

#define REQUIRE(x) do { if (!(x)) throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #x); } while (false)

ActorRef actor(std::uint64_t id) { return {"owners", ActorId{id}}; }
const Target a = actor(1), b = actor(2), c = actor(3);
const Space space{"site-one", ScopeId{"home"}};

Access audience(bool privileged = false) {
    return {privileged ? "reviewer" : "group", 1, [privileged](const Version&, std::string_view access) {
        return privileged || access == "public";
    }};
}

Read now(Tick time = 20) { return {audience(), time, std::nullopt}; }
Read then(Cut cut, Tick time = 20) { return {audience(), time, cut}; }

ExternalObjectRef key(std::string kind, std::string id) {
    return {"telegram", "test1", "domain1", std::move(kind), std::nullopt, ExternalObjectKey{std::move(id)}};
}

Target message(const std::string& id) { return ExternalRecord{key("message", id), 1}; }
Target entity(const std::string& id) { return Entity{key("entity", id)}; }

Content body(Kind kind, Target target, std::string text = {}) {
    Content x;
    x.target = std::move(target);
    x.kind = kind;
    x.text = std::move(text);
    x.access = "public";
    return x;
}

Content relation(Target subject, Target object, Version proof,
                 Role role = Role::Author, std::string context = {}) {
    auto x = body(Kind::Claim, std::move(subject));
    x.role = role;
    x.context = std::move(context);
    x.object = std::move(object);
    x.alternatives = {{std::move(proof)}};
    x.cardinality = role == Role::Same ? Cardinality::Many : Cardinality::Exclusive;
    return x;
}

Content derived(Target target, std::string text, Proof proof) {
    auto x = body(Kind::Projection, std::move(target), std::move(text));
    if (!proof.empty()) x.alternatives = {std::move(proof)};
    return x;
}

Selector role(const Target& subject, Role r = Role::Author, std::string context = {}) {
    return {subject, r, {}, std::move(context)};
}

Query by(Target party, Role r = Role::Author, std::string context = {}) {
    Query q;
    q.by = ByParty{std::move(party), r, {}, std::move(context)};
    return q;
}

std::filesystem::path root;
int test_number = 0;
bool rebuild = false;

struct Fixture {
    std::uint64_t operation = 0;
    std::unique_ptr<RevisionStore> store;
    std::filesystem::path path;

    Fixture() {
        path = root / std::to_string(++test_number);
#if defined(AM_REVISION_REOPEN)
        std::filesystem::create_directories(path);
        open(Open::Create);
#else
        store = std::make_unique<RevisionStore>(space);
#endif
    }

#if defined(AM_REVISION_REOPEN)
    void open(Open mode) {
        auto context = MdbxStorageContext::open(path.string());
        store = MdbxRevisionStore::open(context, space, "r1_test", mode);
    }
#endif

    void reload() {
        if (rebuild) store->rebuild();
#if defined(AM_REVISION_REOPEN)
        store.reset();
        open(Open::Existing);
#endif
    }

    Edit edit(Version expected, Action action, std::optional<Content> content = std::nullopt) {
        Edit request;
        request.operation = ++operation;
        request.expected = std::move(expected);
        request.audit = {actor(7), 100, 4};
        request.action = action;
        request.content = std::move(content);
        if (action == Action::Publish) request.policy = store->policy();
        return request;
    }

    Result apply(Edit e, Status expected = Status::Ok) {
        auto before = store->cut();
        auto result = store->apply(e);
        if (result.status != expected) {
            throw std::runtime_error("fixture " + std::to_string(test_number) + ", operation "
                + std::to_string(e.operation) + ", got status " + std::to_string(int(result.status)));
        }
        if (expected == Status::Ok) {
            REQUIRE(result.cut.sequence == before.sequence + 1);
            REQUIRE(result.version.revision.value() == e.expected.revision.value() + 1);
            reload();
            REQUIRE(store->cut() == result.cut);
        } else {
            REQUIRE(store->cut() == before);
        }
        return result;
    }

    Version put(Content x, Action op = Action::Create,
                std::optional<Retention> retention = std::nullopt) {
        auto e = edit(store->next(), op, std::move(x));
        e.retention = retention;
        return apply(std::move(e)).version;
    }

    Version change(Version v, Action op, std::optional<Content> content = std::nullopt) {
        return apply(edit(std::move(v), op, std::move(content))).version;
    }

    Version evidence(std::string id = "verified") { return put(body(Kind::Evidence, entity(id), id)); }

    bool has(Version v, Read r = now()) const {
        auto answer = store->get(v.id, r);
        return answer.status == Status::Ok && answer.truth == Truth::Supported
            && answer.findings.at(0).record.version == v;
    }

    void expect(Selector s, Target who, Read read = now()) const {
        auto answer = store->resolve(s, read);
        REQUIRE(answer.status == Status::Ok);
        REQUIRE(answer.truth == Truth::Supported);
        REQUIRE(answer.findings.size() == 1);
        REQUIRE(answer.findings[0].record.content.object == who);
    }

    void search(Query q, std::vector<Version> expected, Read read = now()) const {
        for (auto scan : {false, true}) {
            q.full_scan = scan;
            auto p = store->search(q, read);
            REQUIRE(p.status == Status::Ok);
            REQUIRE(!p.next);
            std::vector<Version> found;
            for (const auto& hit : p.hits) found.push_back(hit.finding.record.version);
            REQUIRE(found == expected);
        }
    }
};

void book() {
    Fixture f;
    auto target = message("book-2010");
    auto book = f.put(body(Kind::Observation, target, "Stable edition"));
    auto writer = relation(target, a, book);
    auto old = f.put(writer);
    f.put(relation(target, a, book, Role::Signer));
    const auto year2025 = f.store->cut();
    auto evidence = f.evidence();
    writer.object = b;
    writer.alternatives = {{book, evidence}};
    auto replacement = f.change(old, Action::Correct, writer);
    auto current = f.store->cut();
    f.expect(role(target), a, then(year2025, 2010));
    f.expect(role(target), b, then(current, 2010));
    f.expect(role(target, Role::Signer), a);
    f.search(by(a), {});
    f.search(by(b), {book});
    f.search(by(a), {book}, then(year2025));
    f.search(by(a, Role::Signer), {book});
    auto diff = f.store->explain(role(target), a, now(), year2025, current, 100);
    REQUIRE(diff.status == Status::Ok && diff.before && !diff.after);
    REQUIRE(diff.events.size() == 2 && diff.events[0].version == old && diff.events[1].version == replacement);
    REQUIRE(diff.events[1].details->content.alternatives[0].at(1) == evidence);
    REQUIRE(f.has(book));
}

void operator_interval() {
    Fixture f;
    auto ev = f.evidence();
    Account shared{key("account", "shared")};
    const std::vector<Tick> times{4,5,6,10,11};
    std::vector<Version> msgs;
    for (auto day : times) {
        auto msg = body(Kind::Observation, message(std::to_string(day + 41)), "record");
        msg.observed_at = day;
        msg.account = shared;
        msgs.push_back(f.put(msg));
    }
    auto duty = relation(shared, a, ev);
    duty.valid = Validity::between(1, 15);
    auto first = f.put(duty);
    auto earlier = f.store->cut();
    duty.valid = Validity::between(1, 5);
    f.change(first, Action::ChangePeriod, duty);
    duty.object = b;
    duty.valid = Validity::between(5, 11);
    auto late = f.edit(f.store->next(), Action::Create, duty);
    late.audit.recorded_at = 20;
    f.apply(late);
    f.put(relation(message("47"), c, msgs[2]));
    f.expect(role(message("45")), a);
    f.expect(role(message("46")), b);
    f.expect(role(message("47")), c);
    f.expect(role(message("51")), b);
    REQUIRE(f.store->resolve(role(message("52")), now()).truth == Truth::Unknown);
    f.search(by(a), msgs, then(earlier));
    f.search(by(b), {msgs[1], msgs[3]});
    f.search(by(c), {msgs[2]});
}

void collision(bool reverse) {
    Fixture f;
    auto ev = f.evidence();
    Account one{key("account", "123")}, two{key("account", "456")};
    auto x = body(Kind::Observation, message("msg"));
    auto y = body(Kind::Observation, message("telegram/123"));
    x.observed_at = y.observed_at = 0;
    x.account = one;
    y.account = two;
    Version first, foreign;
    if (reverse) {
        foreign = f.put(y);
        first = f.put(x);
    } else {
        first = f.put(x);
        foreign = f.put(y);
    }
    auto rule = relation(one, a, ev);
    auto id = f.put(rule);
    f.put(relation(two, c, ev));
    auto previous = f.store->cut();
    rule.object = b;
    f.change(id, Action::Correct, rule);
    f.expect(role(y.target), c);
    f.expect(role(x.target), b);
    f.search(by(a), {first}, then(previous));
    f.search(by(b), {first});
    f.search(by(c), {foreign});
    f.search(by(c), {foreign}, then(previous));
    auto malformed = relation(one, b, ev);
    malformed.alternatives[0][0].space.instance = "foreign";
    f.apply(f.edit(f.store->next(), Action::Create, malformed), Status::Invalid);
    auto same_bytes = ExternalRecord{one.key, 1};
    REQUIRE(!(Target{same_bytes} == Target{one}));
    auto z = f.put(body(Kind::Observation, same_bytes));
    f.put(relation(same_bytes, a, z));
    f.search(by(b), {first});
    f.search(by(a), {z});
}

void proposal() {
    Fixture f;
    auto x = body(Kind::Observation, message("m"));
    x.account = Account{key("account", "a")};
    x.observed_at = 7;
    auto origin = f.put(x);
    f.put(relation(*x.account, a, f.evidence()));
    auto proposed = f.put(relation(x.target, b, origin), Action::Propose);
    f.expect(role(x.target), a);
    f.apply(f.edit(proposed, Action::Withdraw), Status::Invalid);
    f.change(proposed, Action::Dismiss);
    f.expect(role(x.target), a);
    auto next = f.put(relation(x.target, b, origin), Action::Propose);
    auto accepted = f.change(next, Action::Accept);
    f.expect(role(x.target), b);
    f.apply(f.edit(accepted, Action::Dismiss), Status::Invalid);
    auto withdrawn = f.change(accepted, Action::Withdraw);
    f.search(by(a), {});
    f.search(by(b), {});
    REQUIRE(f.store->resolve(role(x.target), now()).truth == Truth::Unknown);
    f.change(withdrawn, Action::Reinstate);
    f.expect(role(x.target), b);
}

void aliases() {
    Fixture f;
    auto target = message("identity");
    auto msg = f.put(body(Kind::Observation, target));
    auto author = f.put(relation(target, a, msg));
    auto ev = f.evidence();
    auto start = f.store->cut();
    auto same = f.put(relation(a, b, ev, Role::Same));
    auto joined = f.store->cut();
    f.search(by(b), {msg});
    auto split = f.change(same, Action::Withdraw);
    auto end = f.store->cut();
    f.search(by(b), {});
    f.search(by(b), {msg}, then(joined));
    f.search(by(b), {}, then(start));
    auto cascade = f.store->explain(role(target), b, now(), start, end, 100);
    REQUIRE(cascade.status == Status::Ok && !cascade.before && !cascade.after);
    REQUIRE(cascade.events.size() == 3 && cascade.events[0].version == author);
    REQUIRE(cascade.events[1].version == same && cascade.events[2].version == split);
    auto backwards = f.store->explain(role(target), b, now(), end, joined, 100);
    REQUIRE(!backwards.before && backwards.after && backwards.events.front().version == split);
    REQUIRE(f.store->explain(role(target), b, now(), start, end, 1).status == Status::Exhausted);
    same = f.change(split, Action::Reinstate);
    f.put(relation(a, c, ev, Role::Same));
    f.put(relation(c, b, ev, Role::Same));
    f.change(same, Action::Withdraw);
    f.search(by(b), {msg});
}

// Equal-length paths, with opposite tie-breakers from the two ends.
// The scan, the reverse index and the explanation must cite the same links.
void diamond_provenance() {
    Fixture f;
    const Target d = actor(4);
    auto target = message("diamond");
    auto msg = f.put(body(Kind::Observation, target, "hello"));
    auto author = f.put(relation(target, a, msg));
    auto ev = f.evidence();
    auto ab = f.put(relation(a, b, ev, Role::Same));
    auto ac = f.put(relation(a, c, ev, Role::Same));
    auto cd = f.put(relation(c, d, ev, Role::Same));
    auto bd = f.put(relation(b, d, ev, Role::Same));
    auto joined = f.store->cut();
    auto verify = [&](const Read& read, Version first, Version second) {
        const Proof via{author, first, second};
        const Proof citations{msg, author, first, second};
        for (bool scan : {false,true}) {
            auto q = by(d);
            q.full_scan = scan;
            auto page = f.store->search(q, read);
            REQUIRE(page.status == Status::Ok && page.hits.size() == 1);
            REQUIRE(page.hits[0].via == via);
            auto ctx = f.store->context(f.store->prepare(q, read), read.access, 64);
            REQUIRE(ctx.status == Status::Ok && ctx.citations == citations);
        }
        const auto cut = read.known_at.value_or(f.store->cut());
        auto why = f.store->explain(role(target), d, read, cut, cut, 1024);
        REQUIRE(why.status == Status::Ok && why.before && why.after);
        REQUIRE(why.events.size() == 3 && why.events[0].version == author);
        REQUIRE(why.events[1].version == first && why.events[2].version == second);
    };
    verify(now(), ac, cd);
    f.change(cd, Action::Withdraw);
    verify(now(), ab, bd);
    verify(then(joined), ac, cd);
}

void symmetric_identity_dispute() {
    Fixture f;
    auto target = message("identity-contradiction");
    auto source = f.put(body(Kind::Observation, target));
    f.put(relation(target, a, source));
    auto reason = f.evidence();
    auto review = f.evidence("negative");
    auto positive = f.put(relation(a, b, reason, Role::Same));
    auto opposite = f.put(relation(b, a, reason, Role::Same));
    auto joined = f.store->cut();
    auto negative = f.change(opposite, Action::Refute, relation(b, a, review, Role::Same));
    f.search(by(b), {});
    f.search(by(a), {source});
    f.search(by(b), {source}, then(joined));
    REQUIRE(f.store->get(positive.id, now()).truth == Truth::Disputed);
    REQUIRE(f.store->resolve(role(a, Role::Same), now()).truth == Truth::Disputed);
    REQUIRE(f.store->resolve(role(b, Role::Same), now()).truth == Truth::Disputed);
    auto restricted = now();
    restricted.access.allows = [review](const Version& v, std::string_view) {
        return v.id != review.id;
    };
    f.search(by(b), {source}, restricted);
    // A competing path does not settle a positive/negative contradiction.
    f.put(relation(a, c, reason, Role::Same));
    f.put(relation(c, b, reason, Role::Same));
    f.search(by(b), {});
    f.search(by(b), {source}, restricted);
    auto resolved = f.change(negative, Action::Correct, relation(b, a, reason, Role::Same));
    f.change(resolved, Action::Withdraw);
    f.change(positive, Action::Withdraw);
    f.search(by(b), {source});
}

void perspectives() {
    Fixture f;
    EntryRef target{{"archive",ConversationId{std::uint64_t{10}}}, EntryId{std::uint64_t{12}},
                    EventRevision{std::uint64_t{1}}};
    auto fact = f.put(body(Kind::Observation, target, "I am home"));
    f.put(relation(target, a, fact, Role::Speaker, "direct"));
    f.put(relation(target, b, fact, Role::Speaker, "quote"));
    f.put(relation(target, b, fact, Role::QuotedAuthor));
    f.put(relation(target, a, fact, Role::Sender));
    f.put(relation(target, c, fact, Role::Subject));
    f.put(relation(target, c, fact, Role::Observer));
    f.expect(role(target, Role::Speaker, "direct"), a);
    f.expect(role(target, Role::Speaker, "quote"), b);
    f.expect(role(target, Role::QuotedAuthor), b);
    f.expect(role(target, Role::Observer), c);
    f.expect(role(target, Role::Subject), c);
    REQUIRE(f.store->resolve(role(target, Role::Agrees), now()).truth == Truth::Unknown);
    f.search(by(b, Role::Sender), {});
    f.search(by(a, Role::Speaker, "direct"), {fact});
    auto second = target;
    second.conversation.id = ConversationId{std::uint64_t{11}};
    auto next = f.put(body(Kind::Observation, second, "task still open"));
    f.put(relation(second, a, next, Role::Speaker, "direct"));
    f.search(by(a, Role::Speaker, "direct"), {fact, next});
    auto m = f.edit(fact, Action::SetAccess);
    m.access = "private";
    f.apply(m);
    f.search(by(a, Role::Speaker, "direct"), {next});
    REQUIRE(f.store->resolve(role(target, Role::QuotedAuthor), now()).findings.empty());
}

void other_entities() {
    Fixture f;
    auto ev = f.evidence();
    auto org1 = entity("org1"), org2 = entity("org2");
    auto event = entity("event"), project = entity("project");
    auto first = message("report-1"), second = message("report-2");
    auto one = f.put(body(Kind::Observation, first, "A story"));
    auto two = f.put(body(Kind::Observation, second, "Another version"));
    f.put(relation(first, org1, one, Role::Source));
    f.put(relation(first, event, one, Role::Subject));
    f.put(relation(second, event, two, Role::Subject));
    auto mistaken = f.put(relation(org1, org2, ev, Role::Same));
    f.search(by(org2, Role::Source), {one});
    f.change(mistaken, Action::Withdraw);
    f.search(by(org2, Role::Source), {});
    f.search(by(event, Role::Subject), {one, two});
    f.put(relation(org1, org2, ev, Role::Successor));
    f.search(by(org2, Role::Source), {});
    auto name = body(Kind::Claim, project, "Original");
    name.property = "name";
    name.alternatives = {{ev}};
    auto first_name = f.put(name);
    auto previous = f.store->cut();
    name.text = "New name";
    auto new_name = f.change(first_name, Action::Correct, name);
    REQUIRE(f.has(first_name, then(previous)) && f.has(new_name));
    f.search(by(event, Role::Subject), {one, two});
}

void time_semantics() {
    Fixture f;
    auto ev = f.evidence();
    auto x = body(Kind::Claim, a, "Omsk");
    x.property = "home";
    x.alternatives = {{ev}};
    x.valid = Validity::between(601,801);
    auto life = f.put(x);
    auto old = f.store->cut();
    x.valid = Validity::between(701,801);
    auto new_life = f.change(life, Action::ChangePeriod, x);
    REQUIRE(f.has(life, then(old, 627)));
    REQUIRE(!f.has(new_life, now(627)) && f.has(new_life, now(701)));
    auto correction = x;
    correction.text = "Kazan";
    f.change(new_life, Action::Correct, correction);
    REQUIRE(f.store->get(new_life.id, now(701)).findings.at(0).record.content.text == "Kazan");
    Validity unknown;
    unknown.start = Endpoint::unknown();
    REQUIRE(!unknown.contains(0));
    REQUIRE(Validity::at(0).contains(0) && !Validity::at(0).contains(1));
    REQUIRE(Validity::between(-1, 0).contains(-1) && !Validity::between(-1, 0).contains(0));
    x.valid = Validity::between(1,1);
    f.apply(f.edit(f.store->next(), Action::Create, x), Status::Invalid);
}

Query ranked(Retrieval mode) {
    Query q;
    q.kind = Kind::Projection;
    q.mode = mode;
    q.text = "coffee";
    q.embedding = {1,0};
    q.embedding_recipe = "text-v1";
    return q;
}

Content card(Target subject, std::string text, Proof proof) {
    auto x = derived(subject, text, std::move(proof));
    x.embedding = {1,0};
    x.embedding_recipe = "text-v1";
    return x;
}

void negation() {
    Fixture f;
    auto msg = body(Kind::Observation, message("coffee"), "does not like coffee");
    msg.embedding = {1,0};
    msg.embedding_recipe = "text-v1";
    auto original = f.put(msg);
    auto extractor = f.put(body(Kind::Rule, entity("negation"), "v1"));
    auto pref = body(Kind::Claim, a, "likes coffee");
    pref.alternatives = {{original, extractor}};
    auto wrong = f.put(pref);
    auto summary = f.put(card(a, "likes coffee", {wrong}), Action::Publish);
    auto answer = f.put(card(a, "coffee recommended", {summary}), Action::Publish);
    auto cached = f.store->prepare(ranked(Retrieval::Hybrid), now());
    REQUIRE(f.store->deliver(cached, audience()).hits.size() == 2);
    pref.text = "dislikes coffee";
    auto corrected = f.change(wrong, Action::Correct, pref);
    REQUIRE(f.has(original) && f.has(corrected));
    REQUIRE(!f.has(wrong) && !f.has(summary) && !f.has(answer));
    for (auto mode : {Retrieval::Lexical, Retrieval::Vector, Retrieval::Hybrid}) {
        f.search(ranked(mode), {});
    }
    REQUIRE(f.store->deliver(cached, audience()).status == Status::Stale);
    REQUIRE(f.store->context(cached, audience(), 1024).text.empty());
    auto claim = relation(msg.target, a, original);
    auto auth = f.put(claim);
    auto named = f.put(card(a, "coffee A", {original, auth}), Action::Publish);
    claim.object = b;
    f.change(auth, Action::Correct, claim);
    REQUIRE(f.has(original) && !f.has(named));
    auto read = ranked(Retrieval::Vector);
    read.kind = Kind::Observation;
    read.by = by(b).by;
    f.search(read, {original});
    read.by = by(a).by;
    f.search(read, {});
    read.by.reset();
    read.embedding_recipe = "another-model";
    f.search(read, {});
}

void proofs() {
    Fixture f;
    auto x = f.evidence("x"), y = f.evidence("y"), z = f.evidence("z");
    auto claim = body(Kind::Claim, a, "O");
    claim.alternatives = {{x,y},{z}};
    auto item = f.put(claim);
    auto stale = f.put(derived(a, "citing x", {item,x,y}), Action::Publish);
    auto independent = f.put(derived(b, "independent", {z}), Action::Publish);
    f.change(x, Action::Withdraw);
    REQUIRE(!f.has(stale) && f.has(item) && f.has(independent));
    auto result = f.store->get(item.id, now());
    REQUIRE(result.findings.at(0).grounds == Proof{z});
    claim.alternatives = {{z}};
    auto next = f.change(item, Action::Correct, claim);
    REQUIRE(f.has(next));
    auto circular = claim;
    circular.alternatives = {{next}};
    f.apply(f.edit(next, Action::Correct, circular), Status::Invalid);
    auto upstream = f.put(derived(a, "summary", {next,z}), Action::Publish);
    circular.alternatives = {{upstream}};
    f.apply(f.edit(next, Action::Correct, circular), Status::Invalid);
    f.change(z, Action::Withdraw);
    REQUIRE(f.store->resolve(role(a, Role::Property), now()).truth == Truth::Unknown);
    auto ev = f.evidence();
    auto subject = message("conflict");
    auto origin = f.put(body(Kind::Observation, subject));
    f.put(relation(subject, a, origin));
    auto alternative = f.put(relation(subject, b, origin));
    REQUIRE(f.store->resolve(role(subject), now()).truth == Truth::Disputed);
    f.search(by(a), {});
    f.search(by(b), {});
    f.change(alternative, Action::Withdraw);
    f.expect(role(subject), a);
    auto co = relation(subject, a, origin, Role::Author, "joint");
    co.cardinality = Cardinality::Many;
    f.put(co);
    co.object = b;
    f.put(co);
    REQUIRE(f.store->resolve(role(subject, Role::Author, "joint"), now()).findings.size() == 2);
}

void recipe() {
    Fixture f;
    auto rule = body(Kind::Rule, entity("extract"), "rule-v1");
    auto r1 = f.put(rule);
    auto view = body(Kind::Context, entity("quote"), "private");
    auto v1 = f.put(view);
    auto source = f.put(body(Kind::Observation, message("same")));
    auto card1 = card(a, "coffee", {source,r1,v1});
    auto stale = f.put(card1, Action::Publish);
    auto other = f.put(card(b, "unrelated", {source}), Action::Publish);
    auto delayed = f.edit(stale, Action::Publish, card(a, "stale", {r1,source}));
    rule.text = "rule-v2";
    auto r2 = f.change(r1, Action::Correct, rule);
    REQUIRE(!f.has(stale) && f.has(other));
    f.apply(delayed, Status::Stale);
    f.apply(f.edit(f.store->next(), Action::Publish, card1), Status::Stale);
    auto latest = f.change(stale, Action::Publish, card(a, "refreshed", {r2,source,v1}));
    REQUIRE(f.has(latest));
    view.text = "quoted";
    auto v2 = f.change(v1, Action::Correct, view);
    REQUIRE(!f.has(latest));
    auto worker = f.edit(latest, Action::Publish, card(a, "new", {source,r2,v2}));
    auto policy = f.store->policy();
    REQUIRE(f.store->advance_policy(policy) == Status::Ok);
    f.reload();
    f.apply(worker, Status::Stale);
    REQUIRE(!f.has(other));
    worker.policy = f.store->policy();
    auto current = f.apply(worker).version;
    REQUIRE(f.has(current));
    f.apply(delayed, Status::Conflict);
}

void retention() {
    for (auto mode : {Retention::Full, Retention::Journal, Retention::RevisionOnly}) {
        Fixture f;
        auto claim = body(Kind::Claim, a, "old body");
        claim.alternatives = {{f.evidence()}};
        auto v1 = f.put(claim, Action::Create, mode);
        auto past = f.store->cut();
        claim.text = "corrected";
        auto v2 = f.change(v1, Action::Correct, claim);
        auto history = f.store->history(v1.id, now(), 32);
        REQUIRE(f.has(v2));
        if (mode == Retention::Full) {
            REQUIRE(f.has(v1, then(past)));
            REQUIRE(history.events.at(0).details->content.text == "old body");
        } else {
            REQUIRE(f.store->get(v1.id, then(past)).status == Status::HistoryUnavailable);
            if (mode == Retention::Journal) {
                REQUIRE(history.status == Status::Unavailable && history.events.empty());
                history = f.store->history(v1.id, {audience(true),20,{}}, 32);
                REQUIRE(history.events.size() == 2 && !history.events.front().details);
                REQUIRE(history.events.front().reason == 4);
            } else {
                REQUIRE(history.status == Status::HistoryUnavailable && history.events.empty());
            }
        }
        auto shadow = f.put(card(a, "projection copy", {v2}), Action::Publish);
        if (mode != Retention::RevisionOnly) {
            auto reduce = f.edit(v2, Action::SetRetention);
            reduce.retention = Retention::RevisionOnly;
            v2 = f.apply(reduce).version;
            REQUIRE(!f.has(shadow));
        }
        auto anchor = f.store->cut();
        auto raise = f.edit(v2, Action::SetRetention);
        raise.retention = Retention::Full;
        auto v3 = f.apply(raise).version;
        REQUIRE(f.has(v3) && f.has(v2, then(anchor)) && !f.has(v1, then(past)));
        auto trace = f.store->history(v3.id, now(), 20);
        REQUIRE(trace.events.size() == 2 && trace.events.front().version == v2);
    }
}

void forget() {
    Fixture f;
    auto x = body(Kind::Observation, message("m"), "coffee");
    x.artifact = ArtifactId{"shared"};
    auto v = f.put(x);
    auto y = x;
    y.target = message("n");
    auto independent = f.put(y);
    auto derived1 = f.put(card(a, "coffee", {v}), Action::Publish);
    auto summary = f.put(card(a, "coffee summary", {derived1}), Action::Publish);
    auto allowed = f.put(card(b, "coffee independent", {independent}), Action::Publish);
    auto past = f.store->cut();
    auto q = ranked(Retrieval::Hybrid);
    q.page_size = 1;
    auto page = f.store->search(q, now());
    auto before = f.store->prepare(q, now());
    REQUIRE(page.next && f.store->deliver(before, audience()).status == Status::Ok);
    auto blocked = f.change(v, Action::Block);
    REQUIRE(f.store->search(q, now(), page.next).status == Status::Stale);
    REQUIRE(f.store->deliver(before, audience()).status == Status::Stale);
    REQUIRE(!f.has(v, then(past)) && !f.has(summary, then(past)));
    for (auto mode : {Retrieval::Lexical, Retrieval::Vector, Retrieval::Hybrid}) {
        f.search(ranked(mode), {allowed});
    }
    auto erased = f.apply(f.edit(blocked, Action::Erase));
    REQUIRE(erased.cleanup.independent_copies == 1 && erased.cleanup.dependent_rows_removed == 2);
    REQUIRE(erased.cleanup.managed_rows_removed && erased.cleanup.external_pending);
    REQUIRE(!f.has(v, then(past)) && !f.has(summary) && f.has(allowed));
    f.apply(f.edit(f.store->next(), Action::Create, x), Status::Unavailable);
    f.apply(f.edit(erased.version, Action::Reinstate), Status::Unavailable);
    f.apply(f.edit(f.store->next(), Action::Publish, card(a, "old", {v})), Status::Unavailable);
    auto low = f.change(independent, Action::Demote);
    auto archived = f.change(low, Action::Archive);
    REQUIRE(f.has(archived));
    Query observations;
    observations.kind = Kind::Observation;
    f.search(observations, {});
    auto high = f.change(archived, Action::Reinstate);
    f.search(observations, {high});
}

void concurrent() {
    Fixture f;
    auto input = body(Kind::Evidence, entity("claim"), "starting");
    auto start = f.put(input);
    f.apply(f.edit(start, Action::Correct, input), Status::NoChange);
    input.text = "left";
    auto x = f.edit(start, Action::Correct, input);
    input.text = "right";
    auto y = f.edit(start, Action::Correct, input);
    auto before = f.store->cut();
    std::atomic<int> ready{0};
    Result first, second;
    auto writer = [&](const Edit& e, Result& r) {
        ++ready;
        while (ready.load() != 2) std::this_thread::yield();
        r = f.store->apply(e);
    };
    std::thread one(writer, std::cref(x), std::ref(first));
    std::thread two(writer, std::cref(y), std::ref(second));
    one.join();
    two.join();
    f.reload();
    REQUIRE(f.store->cut().sequence == before.sequence + 1);
    REQUIRE((first.status == Status::Ok) != (second.status == Status::Ok));
    auto& winner = first.status == Status::Ok ? x : y;
    auto& loser = first.status == Status::Ok ? y : x;
    f.apply(winner, Status::Duplicate);
    f.apply(loser, Status::Conflict);
    REQUIRE(f.store->get(start.id, now()).findings.at(0).record.content.text == winner.content->text);
    auto bad = f.edit(f.store->next(), Action::Create, input);
    bad.action = static_cast<Action>(255);
    f.apply(bad, Status::Invalid);
    auto query = Query{};
    query.max_candidates = 0;
    REQUIRE(f.store->search(query, now()).status == Status::Exhausted);
}

void absent() {
    Fixture f;
    auto origin = message("owned");
    auto book = f.put(body(Kind::Observation, origin, "novel"));
    auto cached = f.store->prepare(by(b), now());
    REQUIRE(f.store->deliver(cached, audience()).hits.empty());
    auto negative = derived(b, "No books", {});
    negative.coverage = f.store->coverage("authors");
    auto n = f.put(negative, Action::Publish);
    auto summary = f.put(derived(b, "no author yet", {n}), Action::Publish);
    auto unrelated = f.evidence();
    REQUIRE(f.has(n));
    auto auth = relation(origin, b, book);
    auth.topic = "authors";
    f.put(auth);
    REQUIRE(!f.has(n) && !f.has(summary) && f.has(unrelated));
    REQUIRE(f.store->deliver(cached, audience()).status == Status::Stale);
    f.search(by(b), {book});
    f.apply(f.edit(f.store->next(), Action::Publish, negative), Status::Stale);
}

void access() {
    Fixture f;
    auto secret = body(Kind::Evidence, entity("reason"), "secret");
    secret.access = "closed";
    auto basis = f.put(secret);
    auto public_ev = f.evidence();
    auto subject = message("letter");
    auto original = f.put(body(Kind::Observation, subject, "public"));
    auto private_claim = relation(subject, a, basis);
    private_claim.alternatives = {{original,basis}};
    auto private_role = f.put(private_claim);
    auto s = role(subject);
    REQUIRE(f.store->resolve(s, now()).findings.empty());
    REQUIRE(f.store->history(private_role.id, now(), 20).events.empty());
    auto card1 = f.put(card(a, "coffee coffee coffee", {private_role}), Action::Publish);
    auto card2 = f.put(card(b, "coffee", {public_ev}), Action::Publish);
    auto p = f.store->cut();
    auto group = audience();
    auto owner = audience(true);
    REQUIRE(f.has(card1, {owner,20,{}}));
    REQUIRE(f.store->history(card1.id, now(), 32).status == Status::Unavailable);
    f.search(by(a), {});
    f.search(by(a), {original}, {owner,20,{}});
    for (auto mode : {Retrieval::Lexical, Retrieval::Vector, Retrieval::Hybrid}) {
        auto q = ranked(mode);
        q.page_size = 1;
        f.search(q, {card2});
        auto page = f.store->search(q, {owner,20,{}});
        REQUIRE(page.next);
        REQUIRE(f.store->search(q, now(), page.next).status == Status::Stale);
        auto ready = f.store->prepare(q, {owner,20,{}});
        auto denied = owner;
        denied.allows = group.allows;
        auto closed = f.store->context(ready, denied, 1024);
        REQUIRE(closed.status == Status::Stale && closed.citations.empty() && closed.text.empty());
        auto ok = f.store->context(ready, owner, 1024);
        REQUIRE(ok.status == Status::Ok && !ok.citations.empty());
        REQUIRE(f.store->context(ready, owner, 2).status == Status::Exhausted);
    }
    auto edit = f.edit(public_ev, Action::SetAccess);
    edit.access = "closed";
    f.apply(edit);
    REQUIRE(!f.has(card2, then(p)) && f.has(card2, {owner,20,p}));
    auto withdrawn = f.change(private_role, Action::Withdraw);
    REQUIRE(f.store->history(withdrawn.id, now(), 20).events.empty());
    auto statement = body(Kind::Claim, entity("notice"), "public withdrawal");
    statement.alternatives = {{original}};
    auto notice = f.put(statement);
    REQUIRE(f.has(notice) && !f.has(basis));
}

void source_boundary() {
    Fixture f;
    auto observed = body(Kind::Observation, message("private"), "not for preview");
    observed.access = "closed";
    auto origin = f.put(observed);
    auto independent = f.evidence();
    auto claim = relation(observed.target, a, independent);
    f.apply(f.edit(f.store->next(), Action::Create, claim), Status::Invalid);
    claim.alternatives = {{origin, independent}};
    auto accepted = f.put(claim);
    REQUIRE(!f.has(accepted));
    REQUIRE(f.store->history(accepted.id, now(), 12).events.empty());
    f.search(by(a), {});
    f.search(by(a), {origin}, {audience(true),20,{}});
    claim.alternatives.push_back({independent});
    f.apply(f.edit(accepted, Action::Correct, claim), Status::Invalid);
}

void historical_gap() {
    for (auto mode : {Retention::Journal, Retention::RevisionOnly}) {
        Fixture f;
        auto x = body(Kind::Observation, message("private-override"));
        x.account = Account{key("account", "temporary")};
        x.observed_at = 9;
        auto source = f.put(x);
        f.put(relation(*x.account, a, f.evidence()));
        auto specific = relation(x.target, b, source);
        auto accepted = f.put(specific, Action::Create, mode);
        const auto past = f.store->cut();
        specific.object = c;
        f.change(accepted, Action::Correct, specific);
        f.expect(role(x.target), c);
        auto historical = then(past);
        auto answer = f.store->resolve(role(x.target), historical);
        REQUIRE(answer.status == Status::HistoryUnavailable && answer.findings.empty());
        for (auto target : {a, b, c}) {
            auto query = by(target);
            for (auto scan : {false,true}) {
                query.full_scan = scan;
                const auto page = f.store->search(query, historical);
                REQUIRE(page.status == Status::HistoryUnavailable && page.hits.empty());
            }
        }
        auto denied = historical;
        denied.access.allows = [accepted](const Version& v, std::string_view) {
            return v.id != accepted.id;
        };
        f.expect(role(x.target), a, denied);
        f.search(by(b), {}, denied);
    }
}

void missing_indirect_history() {
    for (auto policy : {Retention::Journal, Retention::RevisionOnly}) {
        Fixture f;
        auto raw = body(Kind::Evidence, entity("old proof"), "old");
        auto x = f.put(raw, Action::Create, policy);
        auto y = f.evidence("independent");
        auto private_evidence = body(Kind::Evidence, entity("private"), "not shown");
        private_evidence.access = "closed";
        auto denied = f.put(private_evidence);
        auto city = body(Kind::Claim, a, "Omsk");
        city.property = "city";
        city.cardinality = Cardinality::Exclusive;
        city.alternatives = {{x}};
        auto west = f.put(city);
        city.text = "Tomsk";
        city.alternatives = {{y}};
        auto east = f.put(city);
        auto summary = f.put(card(a, "coffee", {east}), Action::Publish, Retention::Full);
        auto prior = body(Kind::Claim, b, "other");
        prior.alternatives = {{x},{y}};
        auto alternative = f.put(prior);
        prior.target = c;
        prior.alternatives = {{x,denied}};
        auto joint = f.put(prior);
        const Selector select{a,Role::Property,"city",{}};
        const auto past = then(f.store->cut());
        REQUIRE(f.store->resolve(select, past).truth == Truth::Disputed);
        REQUIRE(!f.has(summary, past));
        f.change(x, Action::Demote);
        REQUIRE(f.store->get(x.id, past).status == Status::HistoryUnavailable);
        auto historical = f.store->resolve(select, past);
        REQUIRE(historical.status == Status::HistoryUnavailable && historical.findings.empty());
        for (auto v : {west,east,summary}) {
            auto result = f.store->get(v.id, past);
            REQUIRE(result.status == Status::HistoryUnavailable && result.findings.empty());
        }
        // Only one old ground is still current; this is a real one-sided answer today.
        REQUIRE(f.has(east) && f.has(summary) && !f.has(west));
        auto kept = f.store->get(alternative.id, past);
        REQUIRE(kept.status == Status::Ok && kept.findings.at(0).grounds == Proof{y});
        REQUIRE(f.store->get(joint.id, past).status == Status::Unavailable);
        auto restricted = past;
        restricted.access.allows = [x](const Version& v, std::string_view s) {
            return v.id != x.id && s == "public";
        };
        REQUIRE(f.has(east, restricted) && f.has(summary, restricted));
        for (auto mode : {Retrieval::All, Retrieval::Lexical, Retrieval::Vector, Retrieval::Hybrid}) {
            auto q = ranked(mode);
            for (auto scan : {false,true}) {
                q.full_scan = scan;
                auto page = f.store->search(q, past);
                REQUIRE(page.status == Status::HistoryUnavailable && page.hits.empty() && !page.next);
                auto request = f.store->prepare(q, past);
                REQUIRE(request.status() == Status::HistoryUnavailable);
                auto context = f.store->context(request, audience(), 64);
                REQUIRE(context.status == Status::HistoryUnavailable && context.citations.empty()
                        && context.text.empty());
            }
        }
    }
}

void missing_rival_history() {
    // Drop the rival itself, or clean its payload transitively into Pending.
    for (bool indirect : {false,true}) {
        Fixture f;
        auto raw = body(Kind::Evidence, b, "earlier");
        auto x = f.put(raw, Action::Create, indirect ? Retention::RevisionOnly : Retention::Full);
        auto y = f.evidence();
        auto city = body(Kind::Claim, a, "Omsk");
        city.property = "city";
        city.cardinality = Cardinality::Exclusive;
        city.alternatives = {{x}};
        auto west = f.put(city, Action::Create, indirect ? Retention::Full : Retention::Journal);
        city.text = "Tomsk";
        city.alternatives = {{y}};
        auto east = f.put(city);
        auto summary = f.put(card(a, "coffee", {east}), Action::Publish, Retention::Full);
        const auto past = then(f.store->cut());
        REQUIRE(f.store->get(east.id, past).truth == Truth::Disputed);
        if (indirect) {
            raw.text = "later";
            f.change(x, Action::Correct, raw);
            REQUIRE(!f.store->pending().empty());
        } else {
            f.change(west, Action::Withdraw);
        }
        REQUIRE(f.has(east) && f.has(summary));
        REQUIRE(f.store->get(east.id, past).status == Status::HistoryUnavailable);
        REQUIRE(f.store->get(summary.id, past).status == Status::HistoryUnavailable);
        REQUIRE(f.store->resolve({a,Role::Property,"city",{}}, past).status == Status::HistoryUnavailable);
        for (auto scan : {true,false}) {
            auto q = ranked(Retrieval::Hybrid);
            q.full_scan = scan;
            auto p = f.store->search(q, past);
            REQUIRE(p.status == Status::HistoryUnavailable && p.hits.empty());
        }
        auto denied = past;
        denied.access.allows = [west](const Version& v, std::string_view) {
            return v.id != west.id;
        };
        REQUIRE(f.has(east, denied) && f.has(summary, denied));
    }
}

void lost_role_proof() {
    Fixture f;
    auto msg = body(Kind::Observation, message("old attribution"), "message");
    msg.account = Account{key("account","role")};
    msg.observed_at = 9;
    auto source = f.put(msg);
    auto proof = f.put(body(Kind::Evidence, b, "key"), Action::Create, Retention::RevisionOnly);
    auto premise = body(Kind::Claim, c, "verified");
    premise.alternatives = {{proof}};
    auto sub = f.put(premise);
    auto specific = relation(msg.target, b, source);
    specific.alternatives = {{source,sub}};
    f.put(relation(*msg.account,a,source));
    auto start = f.store->cut();
    auto only = f.put(specific);
    auto at = f.store->cut();
    f.expect(role(msg.target), b, then(at));
    f.change(proof, Action::Archive);
    REQUIRE(f.store->resolve(role(msg.target), then(at)).status == Status::HistoryUnavailable);
    REQUIRE(f.store->get(only.id, then(at)).status == Status::HistoryUnavailable);
    auto why = f.store->explain(role(msg.target), b, now(), start, at, 4000);
    REQUIRE(why.status == Status::HistoryUnavailable && why.events.empty());
    for (bool scan : {true,false}) {
        auto q = by(b);
        q.full_scan = scan;
        auto page = f.store->search(q, then(at));
        REQUIRE(page.status == Status::HistoryUnavailable && page.hits.empty());
    }
    f.expect(role(msg.target), a, then(start));
}

void independent_role_history() {
    for (auto mode : {Retention::Journal, Retention::RevisionOnly}) {
        Fixture f;
        auto x = f.put(body(Kind::Evidence, entity("old"), "earlier"), Action::Create, mode);
        auto first = body(Kind::Observation, message("one"), "first");
        auto second = body(Kind::Observation, message("two"), "second");
        auto third = body(Kind::Observation, message("three"), "third");
        third.account = Account{key("account","separate")};
        third.observed_at = 9;
        auto one = f.put(first);
        auto two = f.put(second);
        auto three = f.put(third);
        auto author = relation(first.target, a, one);
        author.alternatives = {{one,x}};
        f.put(author);
        auto sender = relation(second.target, a, two, Role::Sender);
        sender.alternatives = {{two,x}};
        f.put(sender);
        auto named = f.put(relation(second.target, b, two));
        auto common = f.put(relation(*third.account, b, three));
        auto alias = f.put(relation(b, actor(4), two, Role::Same));
        const auto past = then(f.store->cut());
        f.search(by(a), {one}, past);
        f.change(x, Action::Demote);
        for (auto scan : {false,true}) {
            for (auto r : {Role::Author,Role::Sender}) {
                auto q = by(a,r);
                q.full_scan = scan;
                auto lost = f.store->search(q,past);
                REQUIRE(lost.status == Status::HistoryUnavailable && lost.hits.empty());
            }
            auto q = by(actor(4));
            q.full_scan = scan;
            auto page = f.store->search(q,past);
            REQUIRE(page.status == Status::Ok && page.hits.size() == 2);
            REQUIRE(page.hits[0].via == Proof({named,alias}));
            REQUIRE(page.hits[1].via == Proof({common,alias}));
            auto ready = f.store->prepare(q,past);
            auto context = f.store->context(ready,past.access,128);
            REQUIRE(context.status == Status::Ok && context.text == "second\nthird\n");
            REQUIRE(context.citations == Proof({two,named,alias,three,common,alias}));
        }
        f.search(by(b), {two,three}, past);
        f.search(by(c), {}, past);
        f.search(by(a), {});
    }
}

void trim_and_recompute() {
    Fixture f;
    auto ev = body(Kind::Evidence, entity("proof"), "original data");
    auto reason = f.put(ev, Action::Create, Retention::RevisionOnly);
    auto projection = f.put(card(a, "old summary", {reason}), Action::Publish);
    auto duplicate = f.put(card(a, "second card", {reason}), Action::Publish);
    auto report = f.put(card(c, "deep summary", {projection}), Action::Publish);
    ev.text = "replacement";
    auto changed = f.apply(f.edit(reason, Action::Correct, ev));
    REQUIRE(!f.has(projection) && !f.has(report) && !f.has(duplicate));
    REQUIRE(!changed.cleanup.use_blocked && changed.cleanup.dependent_rows_removed == 3);
    Version refresh = projection;
    refresh.revision = RecordRevision{refresh.revision.value() + 1};
    const auto work = f.store->pending();
    REQUIRE(work.size() == 3 && work.front() == refresh);
    auto fresh = f.change(work.front(), Action::Publish, card(a, "fresh summary", {changed.version}));
    REQUIRE(f.store->pending().size() == 2);
    REQUIRE(f.has(fresh));
    f.apply(f.edit(projection, Action::Publish, card(a, "delayed", {reason})), Status::Conflict);
    REQUIRE(f.store->get(report.id, now()).status == Status::Unavailable);
}

void event_time_and_rebuttal() {
    Fixture f;
    auto msg = body(Kind::Observation, message("operator-duty"));
    msg.observed_at = 9;
    msg.account = Account{key("account", "temporary")};
    const auto obs = f.put(msg);
    f.put(relation(*msg.account, a, f.evidence()));
    auto specific = relation(msg.target, b, obs);
    specific.valid = Validity::at(9);
    auto decision = f.put(specific);
    // Who wrote the message is a fact about the act, not the lookup date.
    f.expect(role(msg.target), b, now(150));
    f.search(by(b), {obs}, now(150));
    f.search(by(a), {}, now(150));
    auto evidence = body(Kind::Evidence, entity("medical-review"), "restricted grounds");
    evidence.access = "closed";
    auto closed = f.put(evidence);
    specific.alternatives = {{obs,closed}};
    auto disputed = f.change(decision, Action::Correct, specific);
    auto rejected = f.change(disputed, Action::Refute, specific);
    const auto visible = f.store->resolve(role(msg.target), now(9));
    REQUIRE(visible.truth == Truth::Unknown && visible.findings.empty());
    const auto audit = f.store->resolve(role(msg.target), {audience(true),150,{}});
    REQUIRE(audit.truth == Truth::Refuted);
    REQUIRE(f.store->history(rejected.id, now(), 32).events.empty());
    f.search(by(a), {});
    f.search(by(b), {});
    f.change(closed, Action::Withdraw);
    REQUIRE(f.store->resolve(role(msg.target), {audience(true),9,{}}).truth == Truth::Unknown);
}

void independent_history() {
    Fixture f;
    auto msg = body(Kind::Observation, message("public-story"));
    auto origin = f.put(msg);
    auto author = f.put(relation(msg.target, a, origin));
    auto evidence = f.evidence();
    auto begin = f.store->cut();
    auto join = f.put(relation(a, b, evidence, Role::Same));
    auto unrelated = f.put(body(Kind::Evidence, entity("other"), "unrelated"),
                           Action::Create, Retention::RevisionOnly);
    f.change(unrelated, Action::Correct, body(Kind::Evidence, entity("other"), "independent"));
    auto lost = f.change(evidence, Action::Withdraw);
    auto end = f.store->cut();
    auto diff = f.store->explain(role(msg.target), b, now(), begin, end, 1000);
    REQUIRE(diff.status == Status::Ok && !diff.before && !diff.after);
    REQUIRE(diff.events.size() == 3 && diff.events[0].version == author);
    REQUIRE(diff.events[1].version == join && diff.events[2].version == lost);
    auto missing = f.store->explain(role(msg.target), c, now(), begin, end, 1000);
    REQUIRE(missing.status == Status::Unavailable && missing.events.empty());
}

void exact_addresses() {
    Fixture f;
    auto ref = key("post","123");
    std::vector<Target> subjects;
    auto add = [&] { subjects.emplace_back(ExternalRecord{ref, 1}); };
    add();
    ref.object_key.value = std::int64_t{123};
    add();
    ref.object_key.value = std::uint64_t{123};
    add();
    ref.parent_key = ExternalObjectKey{std::uint64_t{1}};
    add();
    ref.object_key.value = std::vector<ExternalIdentityComponent>{
        {"room",std::uint64_t{1}},{"msg",std::string{"123"}}};
    add();
    ref.identity_domain = "other";
    add();
    ref.service_instance = "second";
    add();
    ref.provider = "mail";
    add();
    subjects.emplace_back(UnitVersion{space.scope, KnowledgeUnitId{123}, 1});
    std::vector<Version> expected;
    for (std::size_t n = 0; n < subjects.size(); ++n) {
        expected.push_back(f.put(body(Kind::Observation, subjects[n], "source")));
        f.put(relation(subjects[n], actor(n + 50), expected.back()));
    }
    for (std::size_t n = 0; n < subjects.size(); ++n) {
        f.expect(role(subjects[n]), actor(n + 50));
        f.search(by(actor(n + 50)), {expected[n]});
    }
    auto invalid = body(Kind::Observation, UnitVersion{ScopeId{"other"}, KnowledgeUnitId{123}, 1});
    f.apply(f.edit(f.store->next(), Action::Create, invalid), Status::Invalid);
}

void source_revisions() {
    Fixture f;
    auto first = body(Kind::Observation, message("imported"), "misread");
    auto v1 = f.put(first);
    auto old = f.store->cut();
    auto fixed = first;
    fixed.text = "what was actually said";
    auto v2 = f.change(v1, Action::CorrectImport, fixed);
    auto attributed = f.put(relation(fixed.target, a, v2));
    auto previous = f.store->cut();
    auto edited = fixed;
    edited.text = "source changed it";
    f.apply(f.edit(v2, Action::EditSource, edited), Status::Invalid);
    std::get<ExternalRecord>(edited.target).revision = 2;
    auto v3 = f.change(v2, Action::EditSource, edited);
    REQUIRE(f.has(v1, then(old)) && f.has(v2, then(previous)) && f.has(v3));
    REQUIRE(!f.has(attributed) && f.has(attributed, then(previous)));
    REQUIRE(f.store->resolve(role(fixed.target), now()).findings.empty());
    f.search(by(a), {}, now());
    f.search(by(a), {v2}, then(previous));
    auto history = f.store->history(v3.id, now(), 12);
    REQUIRE(history.events.at(1).action == Action::CorrectImport);
    REQUIRE(history.events.at(2).action == Action::EditSource);
    f.apply(f.edit(v3, Action::CorrectImport, first), Status::Invalid);
    f.apply(f.edit(f.store->next(), Action::Create, first), Status::Conflict);
    f.change(v3, Action::Erase);
    f.apply(f.edit(f.store->next(), Action::Create, first), Status::Unavailable);
    std::get<ExternalRecord>(edited.target).revision = 3;
    f.apply(f.edit(f.store->next(), Action::Create, edited), Status::Unavailable);
}

void changed_membership() {
    Fixture f;
    auto item = body(Kind::Evidence, entity("input"), "first");
    item.topic = "catalog";
    auto before = f.put(item);
    auto report = card(b, "coffee total", {});
    report.coverage = f.store->coverage("catalog");
    auto summary = f.put(report, Action::Publish, Retention::Full);
    auto valid = f.store->cut();
    item.topic = "other";
    auto moved = f.change(before, Action::Correct, item);
    auto missing = f.store->cut();
    REQUIRE(!f.has(summary));
    item.topic = "catalog";
    f.change(moved, Action::Correct, item);
    REQUIRE(f.has(summary, then(valid)));
    REQUIRE(!f.has(summary, then(missing)));
    report.coverage = f.store->coverage("catalog");
    auto updated = f.change(summary, Action::Publish, report);
    auto effective = f.store->cut();
    REQUIRE(f.has(updated));
    auto policy = f.store->policy();
    REQUIRE(f.store->advance_policy(policy) == Status::Ok);
    f.reload();
    REQUIRE(!f.has(updated) && !f.has(updated, then(effective)));
    auto refreshed = f.change(updated, Action::Publish, report);
    REQUIRE(f.has(refreshed));
    REQUIRE(!f.has(updated, then(effective)));
    REQUIRE(f.store->history(refreshed.id, now(), 32).events.size() == 3);

    auto item_card = card(a, "published", {refreshed});
    item_card.topic = "published";
    f.put(item_card, Action::Publish);
    auto count = body(Kind::Claim, c, "one item");
    count.coverage = f.store->coverage("published");
    auto aggregate = f.put(count);
    REQUIRE(f.has(aggregate));
    REQUIRE(f.store->advance_policy(f.store->policy()) == Status::Ok);
    f.reload();
    REQUIRE(!f.has(aggregate));
}

void between_conversations() {
    Fixture f;
    auto early = body(Kind::Observation,
        EntryRef{{"archive", ConversationId{std::uint64_t{101}}}, EntryId{std::uint64_t{1}},
                  EventRevision{std::uint64_t{1}}}, "I promised to finish the article");
    early.access = "prior";
    auto later = body(Kind::Observation,
        EntryRef{{"archive", ConversationId{std::uint64_t{102}}}, EntryId{std::uint64_t{1}},
                  EventRevision{std::uint64_t{1}}}, "The review is complete");
    auto first = f.put(early);
    auto who = f.put(relation(early.target, a, first, Role::Speaker));
    const auto task = entity("article-review");
    auto state = body(Kind::Claim, task, "review open");
    state.property = "progress";
    state.cardinality = Cardinality::Exclusive;
    state.alternatives = {{first,who}};
    auto open = f.put(state);
    auto role_a = f.put(relation(task, a, first, Role::Participant, "author"));
    auto role_b = f.put(relation(task, b, first, Role::Participant, "reviewer"));
    auto suggested = state;
    suggested.text = "review cancelled";
    auto proposed = f.put(suggested, Action::Propose);
    auto summary = card(task, "article review still open", {open,role_a,role_b});
    auto projection = f.put(summary, Action::Publish, Retention::Full);
    auto previous = f.store->cut();
    auto permitted = Read{audience(true),20,{}};
    auto visible = ranked(Retrieval::Hybrid);
    visible.text = "review";
    f.search(visible, {projection}, permitted);
    f.search(visible, {});
    REQUIRE(!f.has(proposed, permitted));
    auto packed = f.store->prepare(visible, permitted);
    auto context = f.store->context(packed, permitted.access, 256);
    REQUIRE(context.status == Status::Ok && context.text == "article review still open\n");
    REQUIRE(context.citations == Proof({projection,open,role_a,role_b}));
    auto restricted = permitted.access;
    restricted.allows = audience().allows;
    ++restricted.generation;
    REQUIRE(f.store->context(packed, restricted, 256).status == Status::Stale);

    // A verified update, not the model proposal, changes the accepted state.
    auto second = f.put(later);
    state.text = "review done";
    state.alternatives = {{first,who,second}};
    auto closed = f.change(open, Action::Correct, state);
    REQUIRE(!f.has(projection, permitted) && f.has(closed, permitted));
    REQUIRE(f.store->context(packed, permitted.access, 256).text.empty());
    f.search(visible, {}, permitted);
    summary.text = "article review done";
    summary.alternatives = {{closed,role_a,role_b}};
    auto refreshed = f.change(projection, Action::Publish, summary);
    f.search(visible, {refreshed}, permitted);
    f.search(visible, {projection}, {permitted.access,20,previous});
    f.search(visible, {}, {restricted,20,previous});
    f.change(first, Action::Block);
    f.search(visible, {}, permitted);
    f.search(visible, {}, {permitted.access,20,previous});
    REQUIRE(f.has(second, permitted));
    REQUIRE(f.store->history(closed.id, permitted, 20).events.empty());
}

void planning_dependencies() {
    Fixture f;
    const auto in = [](std::uint64_t id) {
        return EntryRef{{"archive", ConversationId{id}}, EntryId{std::uint64_t{1}},
                        EventRevision{std::uint64_t{1}}};
    };
    const auto elsewhere = f.put(body(Kind::Observation, in(101), "The subject is astronomy"));
    const auto text = f.put(body(Kind::Observation, in(103), "Planet"));
    const auto blank = f.put(body(Kind::Observation, in(102)));
    const auto author = f.put(relation(in(101), a, elsewhere));
    const auto alternate = f.put(body(Kind::Observation, in(104), "Planetary science"));
    auto candidate = body(Kind::Claim, a, "Planet");
    candidate.alternatives = {{text}, {alternate}};
    const auto decision = f.put(candidate);
    auto read = now();
    read.access.allows_conversation = [](const ConversationRef&) { return true; };
    Query plan;
    plan.kind = Kind::Claim;
    plan.mode = Retrieval::Lexical;
    plan.text = "planet";
    plan.planner_inputs = {author};
    const auto prepared = f.store->prepare(plan, read);
    REQUIRE(prepared.status() == Status::Ok);
    const auto delivered = f.store->deliver(prepared, read.access);
    REQUIRE(delivered.status == Status::Ok && delivered.planner_inputs == Proof{author});
    REQUIRE(delivered.hits.size() == 1 && delivered.hits[0].finding.grounds == Proof{text});
    const auto context = f.store->context(prepared, read.access, 7);
    REQUIRE(context.status == Status::Ok && context.text == "Planet\n");
    REQUIRE(context.planner_inputs == Proof{author} && context.citations == Proof({decision, text}));
    REQUIRE(context.retrieved == Proof{decision} && context.included == context.retrieved);
    const auto too_small = f.store->context(prepared, read.access, 6);
    REQUIRE(too_small.status == Status::Exhausted && too_small.text.empty() && too_small.citations.empty() &&
            too_small.retrieved.empty() && too_small.included.empty() && too_small.planner_inputs.empty());
    Query raw;
    raw.kind = Kind::Observation;
    const auto evidence = f.store->context(f.store->prepare(raw, read), read.access, 1024);
    REQUIRE(evidence.status == Status::Ok && evidence.retrieved == Proof({elsewhere, text, blank, alternate}));
    REQUIRE(evidence.included == Proof({elsewhere, text, alternate}) && evidence.citations == evidence.included);
    auto denied = read;
    denied.access.allows_conversation = [](const ConversationRef& conversation) {
        return conversation.id.value() != 101;
    };
    REQUIRE(f.store->deliver(prepared, audience()).status == Status::Stale);
    REQUIRE(f.store->deliver(prepared, denied.access).status == Status::Unavailable);
    REQUIRE(f.store->context(prepared, denied.access, 64).text.empty());
    REQUIRE(f.store->prepare(plan, denied).status() == Status::Unavailable);
    REQUIRE(f.store->history(elsewhere.id, denied, 20).events.empty());
    REQUIRE(!f.has(author, denied) && !f.has(elsewhere, denied) && f.has(decision, denied));
    f.search(by(a), {}, denied);
    auto direct = plan;
    direct.planner_inputs.clear();
    f.search(direct, {decision}, denied);
    ++denied.access.generation;
    REQUIRE(f.store->deliver(prepared, denied.access).status == Status::Stale);
    // A competing proof is legitimate for the decision, but an explicitly
    // consumed record in a plan must still be usable in its own right.
    auto other = read;
    other.access.allows_conversation = [](const ConversationRef& conversation) {
        return conversation.id.value() != 103;
    };
    const auto independent = f.store->search(plan, other);
    REQUIRE(independent.hits.at(0).finding.grounds == Proof{alternate});
    REQUIRE(f.store->deliver(prepared, other.access).status == Status::Stale);
    REQUIRE(f.store->context(prepared, other.access, 64).citations.empty());
    const auto fresh = f.store->prepare(plan, other);
    REQUIRE(f.store->context(fresh, other.access, 64).citations == Proof({decision, alternate}));
    auto explicit_basis = plan;
    explicit_basis.planner_inputs.push_back(text);
    REQUIRE(f.store->search(explicit_basis, other).status == Status::Unavailable);
    raw.page_size = 1;
    raw.planner_inputs = {author};
    const auto page = f.store->search(raw, read);
    REQUIRE(page.next);
    raw.planner_inputs = {alternate};
    REQUIRE(f.store->search(raw, read, page.next).status == Status::Stale);
    auto malformed = plan;
    malformed.planner_inputs = {author, author};
    REQUIRE(f.store->search(malformed, read).status == Status::Invalid);
    malformed.planner_inputs = {author};
    malformed.planner_inputs[0].space.instance = "foreign";
    REQUIRE(f.store->search(malformed, read).status == Status::Invalid);
    auto measured = read;
    std::size_t visits = 0;
    for (; visits < 256; ++visits) {
        measured.max_visits = visits;
        if (f.store->search(direct, measured).status == Status::Ok) break;
    }
    REQUIRE(visits && visits < 256);
    REQUIRE(f.store->search(plan, measured).status == Status::Exhausted);
    REQUIRE(f.store->prepare(plan, measured).status() == Status::Exhausted);
    const auto previous = f.store->cut();
    auto old = read;
    old.known_at = previous;
    f.change(elsewhere, Action::Erase);
    REQUIRE(f.store->deliver(prepared, read.access).status == Status::Stale);
    REQUIRE(f.store->search(plan, old).status == Status::Unavailable);
    REQUIRE(f.store->search(plan, read).status == Status::Unavailable);
    f.search(direct, {decision}, read);
}

void tokenless_document() {
    Fixture f;
    auto basis = f.evidence();
    auto lexical_hit = f.put(card(a, "coffee", {basis}), Action::Publish);
    auto symbol = f.put(card(b, "!", {basis}), Action::Publish);
    f.search(ranked(Retrieval::Lexical), {lexical_hit});
    f.search(ranked(Retrieval::Hybrid), {lexical_hit, symbol});
    auto punctuation = ranked(Retrieval::Lexical);
    punctuation.text = "?";
    f.search(punctuation, {});
    REQUIRE(f.store->get(symbol.id, now()).findings.front().record.content.text == "!");
}

void configured_scoring() {
    Fixture f;
    auto basis = f.evidence();
    auto weak = card(a, "coffee coffee light", {basis});
    weak.embedding = {0, 1};
    auto first = f.put(weak, Action::Publish);
    auto second = f.put(card(b, "coffee dark", {basis}), Action::Publish);
    auto hidden = card(c, "coffee coffee coffee dark", {basis});
    hidden.access = "staff";
    auto secret = f.put(hidden, Action::Publish);

    auto q = ranked(Retrieval::Hybrid);
    q.fusion = {1, 3, 1};
    auto page = f.store->search(q, now());
    REQUIRE(page.status == Status::Ok && page.hits.size() == 2);
    REQUIRE(page.hits[0].finding.record.version == first);
    REQUIRE(page.hits[0].score == (3.0/2.0 + 1.0/3.0));
    REQUIRE(page.hits[1].score == (3.0/3.0 + 1.0/2.0));
    q.fusion = {1, 1, 3};
    f.search(q, {second, first});
    q.fusion = {60, 0, 1};
    q.text.clear();
    f.search(q, {second, first});
    q.fusion = {60, 0, 0};
    REQUIRE(f.store->search(q, now()).status == Status::Invalid);
    q.fusion = {60, 1, std::numeric_limits<double>::quiet_NaN()};
    q.text = "coffee";
    REQUIRE(f.store->search(q, now()).status == Status::Invalid);
    q.fusion = {60, 1, 0};
    q.embedding.clear();
    f.search(q, {first, second});
    REQUIRE(!f.has(secret));
    auto floor = ranked(Retrieval::Vector);
    floor.min_cosine = 0.0F;
    f.search(floor, {second, first});
    floor.min_cosine = 1.0F;
    f.search(floor, {second});
    floor.embedding = {-1, 0};
    f.search(floor, {});
    floor.min_cosine = -1.0F;
    f.search(floor, {first, second});
    floor.min_cosine = std::numeric_limits<float>::quiet_NaN();
    REQUIRE(f.store->search(floor, now()).status == Status::Invalid);
    floor.min_cosine = 1.01F;
    REQUIRE(f.store->prepare(floor, now()).status() == Status::Invalid);
    floor = ranked(Retrieval::Hybrid);
    floor.min_cosine = 0.5F;
    f.search(floor, {second, first}); // The weak vector still has lexical evidence.
    floor.text = "absent";
    f.search(floor, {second});
    floor.embedding = {-1, 0};
    f.search(floor, {});

    for (auto mode : {Retrieval::All, Retrieval::Lexical, Retrieval::Vector, Retrieval::Hybrid}) {
        auto filter = ranked(mode);
        filter.include_terms = {"COFFEE", "dark"};
        f.search(filter, {second});
        filter.exclude_terms = {"dark"};
        f.search(filter, {});
        filter.include_terms.clear();
        f.search(filter, {first});
        filter.exclude_terms = {"two words"};
        REQUIRE(f.store->search(filter, now()).status == Status::Invalid);
        filter.exclude_terms = {"!"};
        REQUIRE(f.store->prepare(filter, now()).status() == Status::Invalid);
    }
    q = ranked(Retrieval::Hybrid);
    q.include_terms = {"coffee"};
    q.exclude_terms = {"tea"};
    q.max_candidates = 2;
    q.max_lexical_bytes = 6 + 3 + 6 + 19 + 11;
    q.max_tokens = 1 + 1 + 1 + 3 + 2;
    q.page_size = 1;
    const auto one = f.store->search(q, now());
    REQUIRE(one.status == Status::Ok && one.next && one.examined == 2);
    auto prepared = f.store->prepare(q, now(), one.next);
    REQUIRE(f.store->deliver(prepared, audience()).status == Status::Ok);
    auto stale = [&](Query changed) {
        REQUIRE(f.store->search(changed, now(), one.next).status == Status::Stale);
        REQUIRE(f.store->prepare(changed, now(), one.next).status() == Status::Stale);
    };
    auto changed = q;
    changed.token_options.emit_symbol_tokens = true;
    stale(changed);
    changed = q; changed.analysis_id = "new"; stale(changed);
    changed = q; changed.fusion.constant = 50; stale(changed);
    changed = q; changed.fusion.lexical = 0.1; stale(changed);
    changed = q; changed.min_cosine = 0.0F; stale(changed);
    changed = q; changed.exclude_terms.clear(); stale(changed);
    changed = q; ++changed.max_tokens; stale(changed);
    changed = q; ++changed.max_candidates; stale(changed);
    changed = q; ++changed.max_lexical_bytes; stale(changed);
    for (auto budget : {&Query::max_tokens, &Query::max_lexical_bytes, &Query::max_candidates}) {
        auto less = q;
        --(less.*budget);
        const auto exhausted = f.store->search(less, now(), one.next);
        REQUIRE(exhausted.status == Status::Exhausted && !exhausted.next && exhausted.hits.empty());
        const auto empty = f.store->prepare(less, now());
        REQUIRE(empty.status() == Status::Exhausted && f.store->context(empty, audience(), 100).text.empty());
    }
    REQUIRE(f.store->search(q, now(), one.next).status == Status::Ok);
}

void shared_analysis() {
    struct Stem final : ITokenizer {
        TokenizationResult tokenize(std::string_view text, const TokenizeOptions& options) const override {
            REQUIRE(text.find("staff") == std::string_view::npos);
            auto words = StandardTokenizer{}.tokenize(text, options);
            for (auto& word : words.tokens)
                if (word.text == "coffees") word.text = "coffee";
            return words;
        }
    };
    Fixture f;
    auto basis = f.evidence();
    auto one = f.put(card(a, "Coffees", {basis}), Action::Publish);
    auto two = f.put(card(b, "coffee", {basis}), Action::Publish);
    auto denied = card(c, "staff coffees", {basis});
    denied.access = "staff";
    f.put(denied, Action::Publish);
    auto q = ranked(Retrieval::Lexical);
    f.search(q, {two});
    q.tokenizer = std::make_shared<Stem>();
    REQUIRE(f.store->search(q, now()).status == Status::Invalid);
    q.analysis_id = "fixture:stem/v1";
    q.text = "coffees";
    f.search(q, {one, two});
    q.page_size = 1;
    auto page = f.store->search(q, now());
    REQUIRE(page.next && page.hits.front().finding.record.content.text == "Coffees");
    auto prepared = f.store->prepare(q, now());
    q.tokenizer = std::make_shared<Stem>();
    REQUIRE(f.store->search(q, now(), page.next).status == Status::Stale);
    q.tokenizer.reset();
    REQUIRE(f.store->context(prepared, audience(), 64).text == "Coffees\n");
}

void token_phrase() {
    Fixture f;
    const auto basis = f.evidence();
    auto add = [&](std::uint64_t id, const std::string& text, bool hide = false) {
        auto row = card(actor(id), text, {basis});
        if (hide) row.access = "staff";
        return f.put(row, Action::Publish);
    };
    add(2, "doctor helps pilot");
    add(3, "pilot never helps doctor");
    add(4, "pilot helps doctor", true);
    auto good = add(5, "Pilot helps doctor");
    const auto two = add(6, "very very hot");
    add(7, "very hot very");
    add(8, "read_only");
    auto read = add(9, "read only");
    auto punctuated = add(11, "read, only");

    for (auto mode : {Retrieval::All, Retrieval::Lexical, Retrieval::Vector, Retrieval::Hybrid}) {
        auto q = ranked(mode);
        q.text = "pilot helps doctor";
        q.page_size = 1;
        q.required_phrase = q.text;
        REQUIRE(f.store->search(q, now()).status == Status::Invalid);
        q.token_options.emit_identifier_parts = false;
        f.search(q, {good});
        q.exclude_terms = {"pilot"};
        f.search(q, {});
        q.exclude_terms.clear();
        q.include_terms = {"never"};
        f.search(q, {});
        q.include_terms.clear();
        q.required_phrase = q.text = "VERY very hot";
        f.search(q, {two});
        q.required_phrase = q.text = "read only";
        q.page_size = 2;
        f.search(q, {read, punctuated});
        q.token_options.emit_symbol_tokens = true;
        f.search(q, {read});
        q.token_options.emit_symbol_tokens = false;
        q.required_phrase = "";
        REQUIRE(f.store->search(q, now()).status == Status::Invalid);
        q.required_phrase = "!";
        REQUIRE(f.store->prepare(q, now()).status() == Status::Invalid);
    }

    auto q = ranked(Retrieval::Vector);
    q.token_options.emit_identifier_parts = false;
    q.required_phrase = "pilot helps doctor";
    auto& route = q.binary.emplace();
    route.encoder = std::make_shared<CoordinateSignBinaryEncoder>(CoordinateSignBinaryEncoderOptions{2});
    route.shortlist = 1;
    auto page = f.store->search(q, now());
    REQUIRE(page.status == Status::Ok && page.hits.size() == 1 && page.binary_work);
    REQUIRE(page.binary_work->population == 1 && page.hits.front().finding.record.version == good);

    q.binary.reset();
    auto more = add(10, "Pilot helps doctor again");
    q.page_size = 1;
    page = f.store->search(q, now());
    REQUIRE(page.next && page.hits.front().finding.record.version == good);
    const auto later = f.store->prepare(q, now(), page.next);
    const auto kept = f.store->context(later, audience(), 512);
    REQUIRE(kept.included == Proof{more} && kept.text == "Pilot helps doctor again\n");
    q.required_phrase = "doctor helps pilot";
    REQUIRE(f.store->prepare(q, now(), page.next).status() == Status::Stale);
    q.required_phrase.reset();
    REQUIRE(f.store->search(q, now(), page.next).status == Status::Stale);
    f.change(basis, Action::Block);
    REQUIRE(f.store->context(later, audience(), 512).text.empty());

    Fixture limits;
    auto root = limits.evidence();
    auto book = limits.put(card(a, "read only", {root}), Action::Publish);
    q = ranked(Retrieval::All);
    q.token_options.emit_identifier_parts = false;
    q.required_phrase = "READ only";
    q.max_lexical_bytes = 18;
    q.max_tokens = 4;
    limits.search(q, {book});
    for (auto budget : {&Query::max_tokens, &Query::max_lexical_bytes}) {
        auto less = q;
        --(less.*budget);
        const auto exhausted = limits.store->search(less, now());
        REQUIRE(exhausted.status == Status::Exhausted && exhausted.hits.empty() && !exhausted.next);
        REQUIRE(limits.store->prepare(less, now()).status() == Status::Exhausted);
    }
    q = ranked(Retrieval::All);
    q.token_options.emit_identifier_parts = false;
    std::string phrase;
    for (int i = 0; i < 64; ++i) phrase += "read ";
    q.required_phrase = phrase;
    limits.search(q, {});
    q.required_phrase = phrase + "only";
    REQUIRE(limits.store->search(q, now()).status == Status::Invalid);

    struct Overlap final : ITokenizer {
        TokenizationResult tokenize(std::string_view text, const TokenizeOptions& options) const override {
            auto result = StandardTokenizer{}.tokenize(text, options);
            if (text == "read only") result.tokens.at(1).source_range.offset = 0;
            return result;
        }
    };
    q.required_phrase = "READ only";
    q.tokenizer = std::make_shared<Overlap>();
    q.analysis_id = "fixture:overlap/v1";
    REQUIRE(limits.store->prepare(q, now()).status() == Status::Invalid);
}

void binary_admission() {
    Fixture f;
    auto q = ranked(Retrieval::Vector);
    q.embedding = {1,1,-1,-1};
    const auto evidence = f.evidence();
    auto add = [&](const Target& target, std::vector<float> embedding, std::string label = "public") {
        auto row = card(target, "coffee", {evidence});
        row.access = std::move(label);
        row.embedding = std::move(embedding);
        return f.put(row, Action::Publish);
    };
    add(actor(7), q.embedding, "hidden"); // exact match, never a candidate
    auto signs = add(a, {20,1,-0.01F,-0.01F});
    auto nearest = add(b, {1,1,0.01F,-1});
    auto other = add(c, {1,-1,-1,-1});
    // Independent cosine order: .86, .52, .50. Hamming order: 0,1,1.
    f.search(q, {nearest, signs, other});
    REQUIRE(!f.store->search(q, now()).binary_work);
    auto& route = q.binary.emplace();
    route.encoder = std::make_shared<CoordinateSignBinaryEncoder>(CoordinateSignBinaryEncoderOptions{4});
    route.shortlist = 3;
    route.max_bytes = 32;
    f.search(q, {nearest, signs, other});
    const auto base = f.store->search(q, now());
    REQUIRE(base.binary_work && !base.binary_work->multiprobe && base.binary_work->reranked);
    REQUIRE(base.binary_work->signature_bytes == 32 && base.binary_work->population == 3);
    REQUIRE(base.binary_work->shortlisted == 3 && base.binary_work->compared == 3);
    route.max_bytes = 31;
    auto denied = f.store->search(q, now());
    REQUIRE(denied.status == Status::Exhausted && denied.hits.empty() && !denied.binary_work);
    route.max_bytes = 32;
    route.rerank_cosine = false;
    f.search(q, {signs, nearest, other});
    auto hamming = f.store->search(q, now());
    REQUIRE(hamming.hits[0].score == 1 && hamming.hits[1].score == 0.75);
    q.min_cosine = 0.7F;
    REQUIRE(f.store->prepare(q, now()).status() == Status::Invalid);
    route.rerank_cosine = true;
    f.search(q, {nearest});
    q.min_cosine.reset();
    route.shortlist = 1;
    f.search(q, {signs}); // exact rescore cannot repair a lost candidate
    route.shortlist = 3;
    auto& probes = route.probes.emplace();
    probes.table_count = 1;
    probes.bits_per_table = 4;
    probes.max_probe_radius = 0;
    f.search(q, {signs});
    auto matched = f.store->search(q, now());
    REQUIRE(matched.binary_work->multiprobe && matched.binary_work->compared == 1);
    REQUIRE(matched.binary_work->postings == 1 && matched.binary_work->shortlisted == 1);
    probes.max_probe_radius = 1;
    f.search(q, {nearest, signs, other});
    q.page_size = 1;
    auto first = f.store->search(q, now());
    auto ticket = f.store->prepare(q, now());
    REQUIRE(first.next && ticket.status() == Status::Ok);
    REQUIRE(f.store->deliver(ticket, audience()).hits.front().finding.record.version == nearest);
    auto next = f.store->search(q, now(), first.next);
    REQUIRE(next.hits.at(0).finding.record.version == signs);
    ++route.max_bytes;
    REQUIRE(f.store->search(q, now(), first.next).status == Status::Stale);
    --route.max_bytes;
    probes.max_probe_radius = 0;
    REQUIRE(f.store->search(q, now(), first.next).status == Status::Stale);
    q.page_size = 10;
    q.mode = Retrieval::Hybrid;
    f.search(q, {signs, nearest, other}); // lexical channel can recover both
    probes.signature_info.emplace();
    REQUIRE(f.store->search(q, now()).status == Status::Invalid);
    probes.signature_info.reset();
    q.exclude_terms = {"coffee"};
    f.search(q, {});
    q.exclude_terms.clear();
    f.change(evidence, Action::Erase);
    REQUIRE(f.store->deliver(ticket, audience()).status == Status::Stale);
    REQUIRE(f.store->context(ticket, audience(), 64).text.empty());
    f.search(q, {});
}

void recall_arithmetic() {
    DecayPolicy p;
    REQUIRE(decay_factor(p, 100000) == 1.0);
    p.half_life_ms = 100;
    for (auto mode : {DecayMode::Linear, DecayMode::Exponential, DecayMode::Logistic}) {
        p.mode = mode;
        REQUIRE(decay_factor(p, 0) == 1.0);
        REQUIRE(std::abs(decay_factor(p, 100) - 0.5) < 1e-14);
        REQUIRE(decay_factor(p, 101) < decay_factor(p, 100));
        REQUIRE(decay_factor(p, std::numeric_limits<std::uint64_t>::max()) == 0.0);
    }
    REQUIRE(std::abs(decay_factor(p, 200) - 0.2) < 1e-14);
    p.mode = DecayMode::Exponential;
    REQUIRE(decay_factor(p, 200) == 0.25);
    p.mode = DecayMode::Linear;
    REQUIRE(decay_factor(p, 200) == 0.0);
    p.mode = DecayMode::Exponential;
    p.cooldown_ms = 10;
    p.cooldown_factor = 0.125;
    p.self_echo_factor = 0.5;
    p.use_boost = 1;
    p.reinforcement_boost = 1;
    p.max_boost = 0.75;
    RecallSignal s;
    s.self_echo = true;
    s.usage.since_ms = 10;
    REQUIRE(!s.usage.record(UsageEvent::Used, 9));
    REQUIRE(s.usage.record(UsageEvent::Delivered, 105));
    auto recent = recall_score(p, s, 110, 1.0);
    REQUIRE(recent.decay == 0.5 && recent.suppression == 0.0625 && recent.value == 0.03125);
    REQUIRE(recall_score(p, s, 115, 1).suppression == 0.5);
    REQUIRE(!s.usage.uses && !s.usage.reinforcements);
    REQUIRE(s.usage.record(UsageEvent::Used, 115));
    REQUIRE(s.usage.record(UsageEvent::Reinforced, 116));
    REQUIRE(!s.usage.record(UsageEvent::Delivered, 114));
    REQUIRE(s.usage.uses == 1 && s.usage.reinforcements == 1);
    REQUIRE(recall_score(p, s, 116, 1).boost == 0.75);
    s.usage.uses = std::numeric_limits<std::uint64_t>::max();
    REQUIRE(!s.usage.record(UsageEvent::Used, 117) && s.usage.last_use == 115);
    REQUIRE(recall_score(p, s, 100000, 1).value <= 0.375);

    // Independent host-owned cells. One lock per test session, not per hit.
    UsageStats usage;
    std::mutex guard;
    std::vector<std::thread> writers;
    for (int i = 0; i != 4; ++i) writers.emplace_back([&] {
        for (int j = 0; j != 100; ++j) {
            std::lock_guard<std::mutex> hold(guard);
            REQUIRE(usage.record(UsageEvent::Used, 12));
        }
    });
    for (auto& writer : writers) writer.join();
    REQUIRE(usage.uses == 400 && usage.reinforcements == 0);
    auto transferred = usage;
    usage = {};
    REQUIRE(!usage.uses && transferred.uses == 400);
}

void recall_is_not_evidence() {
    Fixture f;
    auto cause = f.evidence();
    auto old = f.put(card(a, "coffee", {cause}), Action::Publish);
    auto fresh = f.put(card(b, "coffee", {cause}), Action::Publish);
    auto hidden = card(c, "coffee", {cause});
    hidden.access = "other";
    auto denied = f.put(hidden, Action::Publish);
    auto q = ranked(Retrieval::Hybrid);
    f.search(q, {old, fresh});

    RecallProfile p;
    p.frontier = f.store->cut();
    p.audience = audience().audience;
    p.generation = audience().generation;
    p.now_ms = 100;
    p.policy.mode = DecayMode::Exponential;
    p.policy.half_life_ms = 100;
    std::size_t visits = 0;
    p.signal = [&](const Version& v) -> std::optional<RecallSignal> {
        REQUIRE(!(v == denied));
        ++visits;
        RecallSignal info;
        if (v == old) return info;
        return std::nullopt;
    };
    auto held = std::make_shared<const RecallProfile>(p);
    q.activation = held;
    for (auto mode : {Retrieval::All, Retrieval::Lexical, Retrieval::Vector, Retrieval::Hybrid}) {
        q.mode = mode;
        visits = 0;
        auto page = f.store->search(q, now());
        REQUIRE(page.status == Status::Ok && visits == 2 && page.hits.size() == 2);
        REQUIRE(page.hits[0].finding.record.version == fresh && page.hits[1].finding.record.version == old);
        REQUIRE(page.hits[1].recall->decay == 0.5);
        REQUIRE(page.hits[0].recall->value > page.hits[1].recall->value);
        if (mode == Retrieval::Hybrid) REQUIRE(page.hits[1].score > page.hits[0].score);
    }
    auto negative = q;
    negative.mode = Retrieval::Vector;
    negative.embedding = {-1,1};
    auto reduced = f.store->search(negative, now());
    REQUIRE(reduced.hits.size() == 2 && reduced.hits.front().finding.record.version == fresh);
    REQUIRE(reduced.hits[0].score < 0 && reduced.hits[0].score == reduced.hits[1].score);
    REQUIRE(reduced.hits[0].recall->value > reduced.hits[1].recall->value);
    auto tiny = q;
    tiny.max_candidates = 1;
    visits = 0;
    REQUIRE(f.store->search(tiny, now()).status == Status::Exhausted);
    REQUIRE(visits == 0);
    q.page_size = 1;
    auto first = f.store->search(q, now());
    auto prepared = f.store->prepare(q, now());
    REQUIRE(first.next && prepared.status() == Status::Ok);
    REQUIRE(f.store->deliver(prepared, audience()).hits.front().finding.record.version == fresh);
    auto next = f.store->search(q, now(), first.next);
    REQUIRE(next.hits.front().finding.record.version == old);
    REQUIRE(f.store->search(q, {audience(true), 20, {}}, {}).status == Status::Stale);
    auto other = q;
    auto alias = std::make_shared<const RecallProfile>(p);
    other.activation = alias;
    REQUIRE(f.store->search(other, now(), first.next).status == Status::Stale);
    held.reset();
    REQUIRE(f.store->search(q, now(), first.next).status == Status::Stale);
    REQUIRE(f.store->deliver(prepared, audience()).status == Status::Stale);
    REQUIRE(f.store->context(prepared, audience(), 64).text.empty());

    p.adjust = [](const Version&, const RecallSignal&, double) { return -1.0; };
    held = std::make_shared<const RecallProfile>(p);
    q.activation = held;
    REQUIRE(f.store->prepare(q, now()).status() == Status::Invalid);
    p.adjust = [&](const Version& v, const RecallSignal&, double base) {
        return v == old ? 1e6 : base;
    };
    held = std::make_shared<const RecallProfile>(p);
    q.activation = held;
    REQUIRE(f.store->search(q, now()).hits.at(0).finding.record.version == old);
    f.change(cause, Action::Erase);
    REQUIRE(f.store->search(q, now()).status == Status::Stale);
    p.frontier = f.store->cut();
    held = std::make_shared<const RecallProfile>(p);
    q.activation = held;
    visits = 0;
    f.search(q, {});
    REQUIRE(visits == 0);
}

void recall_across_revisions() {
    Fixture f;
    auto one = message("one"), two = message("two");
    auto x = f.put(body(Kind::Observation, one, "rare"));
    auto y = f.put(body(Kind::Observation, two, "frequent"));
    auto ev = f.evidence();
    f.put(relation(one, a, x));
    auto author = f.put(relation(two, b, y));
    auto merged = f.put(relation(a, b, ev, Role::Same));
    auto q = by(a);
    RecallProfile p;
    p.frontier = f.store->cut();
    p.audience = audience().audience;
    p.generation = audience().generation;
    p.now_ms = 100000;
    p.policy = {DecayMode::Exponential, 100, 1, 0, 0.75, 1};
    p.signal = [=](const Version& v) -> std::optional<RecallSignal> {
        RecallSignal s;
        if (v == x) s.importance = 1;
        else if (v == y) {
            for (int i = 0; i != 10; ++i) REQUIRE(s.usage.record(UsageEvent::Used, 100000));
        } else return std::nullopt;
        return s;
    };
    auto freeze = [&] {
        auto snapshot = std::make_shared<const RecallProfile>(p);
        q.activation = snapshot;
        return snapshot;
    };
    auto held = freeze();
    const auto joined = p.frontier;
    auto page = f.store->search(q, now());
    REQUIRE(page.hits.size() == 2 && page.hits[0].finding.record.version == y);
    REQUIRE(page.hits[0].recall->value == 2 && page.hits[1].recall->value == 0.75);
    auto split = f.change(merged, Action::Withdraw);
    REQUIRE(f.store->search(q, now()).status == Status::Stale);
    f.search(q, {y, x}, then(joined));
    p.frontier = f.store->cut();
    held = freeze();
    f.search(q, {x});
    REQUIRE(f.store->search(q, now()).hits.at(0).recall->value == 0.75);
    f.change(split, Action::Reinstate);
    auto blocked = f.change(y, Action::Block);
    auto restored = f.change(blocked, Action::Reinstate);
    f.change(author, Action::Correct, relation(two, b, restored));
    REQUIRE(f.store->search(q, now()).status == Status::Stale);
    p.frontier = f.store->cut();
    held = freeze();
    page = f.store->search(q, now());
    REQUIRE(page.hits.size() == 2 && page.hits[0].finding.record.version == restored);
    REQUIRE(page.hits[0].recall->value == 1 && page.hits[0].recall->boost == 0);
}

void relevance_not_truth() {
    Fixture f;
    auto basis = f.evidence();
    auto high = f.put(card(a, "coffee", {basis}), Action::Publish);
    auto remaining = f.put(card(b, "coffee", {basis}), Action::Publish);
    auto low = f.change(high, Action::Demote);
    for (auto mode : {Retrieval::All, Retrieval::Lexical, Retrieval::Vector, Retrieval::Hybrid}) {
        f.search(ranked(mode), {remaining,low});
    }
    auto hidden = f.change(low, Action::Archive);
    REQUIRE(f.has(hidden));
    f.search(ranked(Retrieval::All), {remaining});
    auto statement = relation(a, b, basis, Role::Participant);
    auto v = f.put(statement);
    auto withdrawn = f.change(v, Action::Withdraw);
    auto blocked = f.change(withdrawn, Action::Block);
    auto unblocked = f.change(blocked, Action::Reinstate);
    REQUIRE(!f.has(unblocked));
    auto accepted = f.change(unblocked, Action::Reinstate);
    REQUIRE(f.has(accepted));
}

void invalid_inputs() {
    Fixture f;
    auto ev = f.evidence();
    auto invalid = card(a, "data", {ev});
    for (auto v : {0.0F, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
        invalid.embedding = {0, v};
        f.apply(f.edit(f.store->next(), Action::Publish, invalid), Status::Invalid);
        auto q = ranked(Retrieval::Vector);
        q.embedding = invalid.embedding;
        REQUIRE(f.store->search(q, now()).status == Status::Invalid);
    }
    auto proposal = relation(a,b,ev,Role::Participant);
    auto accepted = f.put(proposal);
    auto other = proposal;
    other.role = Role::Observer;
    f.apply(f.edit(accepted, Action::Correct, other), Status::Invalid);
    other = proposal;
    other.target = c;
    f.apply(f.edit(accepted, Action::Correct, other), Status::Invalid);
    other = proposal;
    other.cardinality = Cardinality::Many;
    f.apply(f.edit(accepted, Action::Correct, other), Status::Invalid);
    other = proposal;
    other.valid.precision = static_cast<Precision>(99);
    f.apply(f.edit(accepted, Action::Correct, other), Status::Invalid);
    auto wrong = f.edit(accepted, Action::Correct, proposal);
    wrong.expected.space.instance = "other";
    f.apply(wrong, Status::Invalid);
    auto foreign = now();
    foreign.known_at = Cut{{"another", space.scope}, 1};
    REQUIRE(f.store->get(accepted.id, foreign).status == Status::HistoryUnavailable);
}

void mandatory_retention() {
    Fixture f;
    auto source = body(Kind::Observation, message("archived"), "raw");
    source.artifact = ArtifactId{"original"};
    source.preserve_source = true;
    auto incompatible = f.edit(f.store->next(), Action::Create, source);
    incompatible.retention = Retention::RevisionOnly;
    f.apply(incompatible, Status::Invalid);
    auto first = f.put(source);
    auto reduce = f.edit(first, Action::SetRetention);
    reduce.retention = Retention::Journal;
    f.apply(reduce, Status::Invalid);
    f.apply(f.edit(first, Action::Erase), Status::Invalid);
    auto previous = f.store->cut();
    source.text = "corrected import";
    auto second = f.change(first, Action::CorrectImport, source);
    std::get<ExternalRecord>(source.target).revision = 2;
    source.text = "edited by publisher";
    f.apply(f.edit(second, Action::EditSource, source), Status::Invalid);
    source.artifact = ArtifactId{"new"};
    f.apply(f.edit(second, Action::CorrectImport, source), Status::Invalid);
    auto third = f.change(second, Action::EditSource, source);
    REQUIRE(f.has(third));
    REQUIRE(f.store->get(third.id, then(previous)).findings.front().record.content.artifact
            == ArtifactId{"original"});
    auto blocked = f.change(third, Action::Block);
    REQUIRE(!f.has(third, then(previous)));
    f.apply(f.edit(blocked, Action::Erase), Status::Invalid);
}

void historical_erasure() {
    Fixture f;
    auto old = f.evidence("retired");
    auto independent = f.evidence("independent");
    auto card1 = f.put(card(a, "old summary", {old}), Action::Publish, Retention::Full);
    auto stale = f.put(card(b, "old derivative", {card1}), Action::Publish, Retention::Full);
    auto kept = f.put(card(c, "old copy", {stale}), Action::Publish, Retention::Full);
    auto previous = f.store->cut();
    auto card2 = f.change(card1, Action::Publish, card(a, "new summary", {independent}));
    auto live = f.change(kept, Action::Publish, card(c, "independent answer", {card2}));
    REQUIRE(f.has(stale, then(previous)) && f.has(kept, then(previous)));
    auto erase = f.apply(f.edit(old, Action::Erase));
    REQUIRE(erase.cleanup.dependent_rows_removed == 1);
    REQUIRE(f.has(card2) && f.has(live) && f.has(independent));
    REQUIRE(!f.has(stale) && !f.has(stale, then(previous)));
    REQUIRE(!f.has(card1, then(previous)) && !f.has(kept, then(previous)));
    auto visible = f.store->history(live.id, now(), 32);
    REQUIRE(visible.events.size() == 1 && visible.events.front().version == live);
    auto work = f.store->pending();
    REQUIRE(std::none_of(work.begin(), work.end(), [&](const Version& v) { return v.id == stale.id; }));
}

void do_not_reconstruct() {
    Fixture f;
    auto msg = body(Kind::Observation, message("explicit-author"));
    msg.observed_at = 9;
    msg.account = Account{key("account", "temporary")};
    const auto obs = f.put(msg);
    f.put(relation(*msg.account, a, f.evidence()));
    auto proposed = f.put(relation(msg.target, b, obs), Action::Propose);
    f.change(proposed, Action::Erase);
    f.expect(role(msg.target), a);
    auto accepted = f.put(relation(msg.target, a, obs));
    auto original = f.store->cut();
    auto blocked = f.change(accepted, Action::Block);
    f.search(by(a), {});
    f.search(by(a), {}, then(original));
    f.change(blocked, Action::Erase);
    f.search(by(a), {});
    f.search(by(a), {}, then(original));
    f.apply(f.edit(f.store->next(), Action::Create, relation(msg.target, a, obs)), Status::Unavailable);
    REQUIRE(f.store->resolve(role(msg.target), now()).truth == Truth::Unknown);
    REQUIRE(f.has(obs));
}

void queued_suggestion() {
    for (auto action : {Action::Block, Action::Erase}) {
        Fixture f;
        const auto msg = message("queued");
        auto obs = f.put(body(Kind::Observation, msg));
        auto first = f.put(relation(msg, a, obs));
        auto other = f.put(relation(msg, b, obs));
        auto staged = f.put(relation(msg, a, obs), Action::Propose);
        f.change(first, action);
        f.expect(role(msg), b);
        f.apply(f.edit(staged, Action::Accept), Status::Unavailable);
        f.change(staged, Action::Dismiss);
        f.expect(role(msg), b);
        f.search(by(a), {});
        REQUIRE(f.has(other));
    }
}

void attachment_affinity() {
    // Two attached copies can have the same externally supplied Space and
    // equal local counters. A prepared result belongs to one attachment.
    Fixture f, g;
    f.evidence("one");
    f.evidence("two");
    g.evidence("other-one");
    g.evidence("other-two");
    REQUIRE(f.store->cut() == g.store->cut());
    Query q;
    q.page_size = 1;
    auto first = f.store->search(q, now());
    auto ready = f.store->prepare(q, now());
    REQUIRE(first.next && ready.status() == Status::Ok);
    REQUIRE(f.store->deliver(ready, audience()).status == Status::Ok);
    REQUIRE(g.store->deliver(ready, audience()).status == Status::Stale);
    REQUIRE(g.store->context(ready, audience(), 512).text.empty());
    REQUIRE(g.store->search(q, now(), first.next).status == Status::Stale);
    REQUIRE(g.store->prepare(q, now(), first.next).status() == Status::Stale);
}

void contested_cards() {
    Fixture f;
    auto msg = message("conflicting-author");
    auto obs = f.put(body(Kind::Observation, msg, "source"));
    auto writer = f.put(relation(msg, a, obs));
    auto card1 = f.put(card(a, "coffee", {writer,obs}), Action::Publish, Retention::Full);
    const auto old = f.store->cut();
    auto second = f.put(relation(msg, b, obs));
    REQUIRE(f.store->resolve(role(msg), now()).truth == Truth::Disputed);
    REQUIRE(!f.has(card1));
    REQUIRE(f.store->get(writer.id, now()).truth == Truth::Disputed);
    for (auto mode : {Retrieval::All, Retrieval::Lexical, Retrieval::Vector, Retrieval::Hybrid}) {
        auto q = ranked(mode);
        f.search(q, {});
        auto prepared = f.store->prepare(q, now());
        REQUIRE(f.store->context(prepared, audience(), 512).text.empty());
        f.search(q, {card1}, then(old));
    }
    auto join = f.put(relation(a, b, f.evidence(), Role::Same));
    REQUIRE(f.has(card1));
    f.change(join, Action::Withdraw);
    REQUIRE(!f.has(card1));
    f.change(second, Action::Withdraw);
    REQUIRE(f.has(card1));
}

void moving_or_mistaken() {
    Fixture f;
    auto basis = f.evidence("address");
    auto home = body(Kind::Claim, a, "Kazan");
    home.cardinality = Cardinality::Exclusive;
    home.property = "home";
    home.valid.start = Endpoint::known(601);
    home.valid.precision = Precision::Month;
    home.alternatives = {{basis}};
    auto lived = f.put(home);
    auto mistaken = home;
    mistaken.target = b;
    mistaken.text = "Omsk";
    mistaken.valid.end = Endpoint::known(701);
    auto wrong = f.put(mistaken);
    const auto before = f.store->cut();
    auto old = home;
    old.valid.end = Endpoint::known(701);
    auto bounded = f.change(lived, Action::ChangePeriod, old);
    home.valid.start = Endpoint::known(701);
    home.text = "Omsk";
    f.put(home);
    mistaken.text = "Kazan";
    auto late = f.edit(wrong, Action::Correct, mistaken);
    late.audit.recorded_at = 9; // Earlier than the preceding decision's clock.
    late.audit.reason = 31;
    const auto repaired = f.apply(late).version;

    auto place = [&](const Target& subject, Read read) {
        const auto answer = f.store->resolve({subject, Role::Property, "home", {}}, read);
        REQUIRE(answer.status == Status::Ok && answer.truth == Truth::Supported);
        REQUIRE(answer.findings.size() == 1);
        return answer.findings.front().record.content.text;
    };
    REQUIRE(place(a, then(before, 627)) == "Kazan");
    REQUIRE(place(a, now(627)) == "Kazan" && place(a, now(701)) == "Omsk");
    REQUIRE(place(b, then(before, 627)) == "Omsk" && place(b, now(627)) == "Kazan");
    REQUIRE(f.store->resolve({b, Role::Property, "home", {}}, now(701)).truth == Truth::Unknown);
    const auto moved = f.store->history(bounded.id, now(), 32);
    REQUIRE(moved.events.back().action == Action::ChangePeriod);
    const auto corrected = f.store->history(repaired.id, now(), 32);
    REQUIRE(corrected.events.back().action == Action::Correct && corrected.events.back().reason == 31);
    REQUIRE(corrected.events.front().recorded_at > corrected.events.back().recorded_at);
    REQUIRE(corrected.events.front().since.sequence < corrected.events.back().since.sequence);
}

void statement_or_extraction() {
    Fixture f;
    auto stated = f.put(body(Kind::Observation, message("self"), "I have diabetes"));
    auto report = body(Kind::Claim, a, "self report");
    report.property = "health";
    report.alternatives = {{stated}};
    auto claim = f.put(report);
    auto previous = f.store->cut();
    f.apply(f.edit(claim, Action::Refute), Status::Invalid);
    auto update = f.put(body(Kind::Observation, message("follow-up"), "Diagnosis was ruled out"));
    report.alternatives = {{update}};
    auto different = report;
    different.text = "different statement";
    f.apply(f.edit(claim, Action::Refute, different), Status::Invalid);
    auto revised = f.edit(claim, Action::Refute, report);
    revised.audit.reason = 40;
    auto refuted = f.apply(revised).version;
    REQUIRE(f.has(stated) && f.has(claim, then(previous)));
    REQUIRE(f.store->resolve({a, Role::Property, "health", {}}, now()).truth == Truth::Refuted);
    auto corrected = f.store->history(refuted.id, now(), 10);
    REQUIRE(corrected.events.back().reason == 40);
    REQUIRE(corrected.events.front().details->content.alternatives.at(0) == Proof{stated});
    REQUIRE(corrected.events.back().details->content.alternatives.at(0) == Proof{update});
    f.apply(f.edit(refuted, Action::Reinstate), Status::Invalid);
    report.alternatives = {{stated}};
    auto affirmed = f.change(refuted, Action::Correct, report);
    REQUIRE(f.has(affirmed));

    auto real = f.put(body(Kind::Observation, message("relative"), "My brother has diabetes"));
    auto algorithm = f.put(body(Kind::Rule, entity("extract"), "subject detector v1"));
    auto inferred = body(Kind::Claim, b, "diagnosis");
    inferred.property = "health";
    inferred.alternatives = {{real, algorithm}};
    auto error = f.put(inferred);
    auto card1 = f.put(derived(b, "incorrect summary", {error}), Action::Publish);
    auto edit = f.edit(error, Action::Withdraw);
    edit.audit.reason = 41;
    auto removed = f.apply(edit).version;
    inferred.target = c;
    inferred.alternatives = {{real}};
    auto about_relative = f.put(inferred);
    REQUIRE(f.has(real) && !f.has(card1) && f.has(about_relative));
    REQUIRE(f.store->resolve({b, Role::Property, "health", {}}, now()).truth == Truth::Unknown);
    auto trace = f.store->history(removed.id, now(), 12);
    REQUIRE(trace.events.back().reason == 41 && trace.events.back().action == Action::Withdraw);
    REQUIRE(trace.events.front().details->content.alternatives.at(0) == Proof({real, algorithm}));
    REQUIRE(f.store->get(real.id, now()).findings.at(0).record.content.text == "My brother has diabetes");
}

void opposing_positions() {
    for (auto cardinality : {Cardinality::Many, Cardinality::Exclusive}) {
        Fixture f;
        auto initial = f.evidence("observation");
        auto review = f.evidence("counterexample");
        auto claim = body(Kind::Claim, a, "blue");
        claim.property = "colour";
        claim.cardinality = cardinality;
        claim.alternatives = {{initial}};
        auto yes = f.put(claim);
        auto copy = f.put(claim);
        auto result = f.put(derived(a, "blue copy", {yes}), Action::Publish);
        auto old = f.store->cut();
        claim.alternatives = {{review}};
        auto no = f.change(copy, Action::Refute, claim);
        Selector selector{a, Role::Property, "colour", {}};
        auto dispute = f.store->resolve(selector, now());
        REQUIRE(dispute.truth == Truth::Disputed && dispute.findings.size() == 1);
        REQUIRE(dispute.rebuttals.size() == 1 && dispute.rebuttals.at(0).grounds == Proof{review});
        REQUIRE(f.store->get(yes.id, now()).truth == Truth::Disputed);
        REQUIRE(!f.has(result) && f.has(result, then(old)));
        Query cards;
        cards.kind = Kind::Projection;
        f.search(cards, {});
        auto denied = now();
        denied.access.allows = [review](const Version& v, std::string_view) {
            return v.id != review.id;
        };
        REQUIRE(f.store->resolve(selector, denied).truth == Truth::Supported);
        REQUIRE(f.store->resolve(selector, denied).rebuttals.empty());
        f.search(cards, {result}, denied);
        f.change(yes, Action::Withdraw);
        REQUIRE(f.store->resolve(selector, now()).truth == Truth::Refuted);
        REQUIRE(f.store->get(no.id, now()).truth == Truth::Refuted);
        f.change(review, Action::Withdraw);
        REQUIRE(f.store->resolve(selector, now()).truth == Truth::Unknown);
    }
}

void period_is_not_a_decision() {
    for (auto action : {Action::Refute, Action::Withdraw}) {
        Fixture f;
        auto premise = f.evidence("initial");
        auto correction = f.evidence("negative");
        auto claim = body(Kind::Claim, a, "blue");
        claim.alternatives = {{premise}};
        auto first = f.put(claim);
        if (action == Action::Refute) claim.alternatives = {{correction}};
        auto inactive = action == Action::Refute ? f.change(first, action, claim) : f.change(first, action);
        claim.valid = Validity::between(10, 30);
        f.apply(f.edit(inactive, Action::ChangePeriod, claim), Status::Invalid);
        auto answer = f.store->resolve(role(a, Role::Property), now());
        REQUIRE(answer.truth == (action == Action::Refute ? Truth::Refuted : Truth::Unknown));
        REQUIRE(answer.findings.empty());
        claim.alternatives = {{premise}};
        REQUIRE(f.has(f.change(inactive, Action::Correct, claim)));
    }
}

void retry_identity() {
    Fixture f;
    auto content = body(Kind::Evidence, entity("receipt"), "present");
    const auto request = f.edit(f.store->next(), Action::Create, content);
    auto accepted = f.apply(request).version;
    f.apply(request, Status::Duplicate);
    auto changed = request;
    ++changed.audit.reason;
    f.apply(changed, Status::Conflict);
    changed = request;
    changed.audit.actor = actor(8);
    f.apply(changed, Status::Conflict);
    changed = request;
    changed.content.reset();
    f.apply(changed, Status::Conflict);
    auto publish = f.edit(f.store->next(), Action::Publish, derived(a, "receipt", {accepted}));
    f.apply(publish);
    f.apply(publish, Status::Duplicate);
    publish.policy.reset();
    f.apply(publish, Status::Conflict);
}

// The expected answers come from this small Boolean circuit, not another
// View, reverse posting list or memoization table. Re-evaluate every path.
void independent_proofs() {
    Fixture f;
    struct Term {
        unsigned mask;
        Tick start;
        Tick end;
        std::vector<std::vector<unsigned>> proofs;
    };
    const std::vector<Term> terms{
        {1, 0, 40, {}}, {2, 0, 40, {}}, {4, 10, 30, {}},
        {0, 0, 40, {{0}, {1}}}, {0, 0, 40, {{3, 2}}},
        {0, 0, 40, {{4, 0}, {1}}}, {0, 15, 25, {{3, 5}}},
        {0, 0, 40, {{6, 4}, {5, 0}}}, {0, 0, 40, {{3, 4, 5, 6, 7}}}
    };
    Proof versions;
    for (const auto& term : terms) {
        auto c = body(term.proofs.empty() ? Kind::Evidence : Kind::Claim,
                      actor(100 + versions.size()), "term");
        c.valid = Validity::between(term.start, term.end);
        c.access = std::to_string(term.mask);
        if (versions.size() == 3) c.cardinality = Cardinality::Exclusive;
        c.context = "local";
        for (const auto& conjunction : term.proofs) {
            Proof inputs;
            for (auto i : conjunction) inputs.push_back(versions.at(i));
            c.alternatives.push_back(std::move(inputs));
        }
        versions.push_back(f.put(c));
    }
    const auto before = f.store->cut();
    auto rival = body(Kind::Claim, actor(103), "alternative");
    rival.alternatives = {{versions[2]}};
    rival.access = "0";
    rival.cardinality = Cardinality::Exclusive;
    rival.context = "elsewhere";
    f.put(rival);
    const auto separate = f.store->cut();
    rival.context = "local";
    f.put(rival);
    for (const auto& cut : {before, separate, f.store->cut()}) {
        for (Tick t : {9, 10, 15, 24, 25, 30}) {
            for (unsigned grants = 0; grants < 8; ++grants) {
                auto r = then(cut, t);
                r.access.generation = grants + 1;
                r.access.allows = [grants](const Version&, std::string_view label) {
                    return label == "0" || (label.size() == 1 && (grants & unsigned(label[0] - '0')) != 0);
                };
                const auto check = [&](auto&& recurse, unsigned i) -> bool {
                    const auto& term = terms[i];
                    if (term.start > t || term.end <= t || (term.mask && !(term.mask & grants))) return false;
                    if (i == 3 && cut.sequence > separate.sequence && recurse(recurse, 2)) return false;
                    if (term.proofs.empty()) return true;
                    for (const auto& proof : term.proofs) {
                        if (std::all_of(proof.begin(), proof.end(), [&](auto j) { return recurse(recurse, j); }))
                            return true;
                    }
                    return false;
                };
                Proof expected;
                for (unsigned i = 3; i < terms.size(); ++i) {
                    const auto admitted = check(check, i);
                    REQUIRE(f.has(versions[i], r) == admitted);
                    if (admitted) expected.push_back(versions[i]);
                }
                Query q;
                q.mode = Retrieval::Lexical;
                q.text = "term";
                q.kind = Kind::Claim;
                q.page_size = 16;
                f.search(q, expected, r);
                const auto prepared = f.store->prepare(q, r);
                auto different = r.access;
                ++different.generation;
                REQUIRE(f.store->deliver(prepared, different).status == Status::Stale);
                const auto page = f.store->deliver(prepared, r.access);
                REQUIRE(page.status == Status::Ok && page.hits.size() == expected.size());
                for (std::size_t i = 0; i < expected.size(); ++i)
                    REQUIRE(page.hits[i].finding.record.version == expected[i]);
            }
        }
    }
}

void continuation_ceiling() {
    Fixture f;
    Proof messages;
    for (auto key : {"first", "second", "third"}) {
        const auto source = f.put(body(Kind::Observation, message(key), key));
        messages.push_back(source);
        f.put(relation(message(key), a, source));
    }
    Query indexed = by(a);
    indexed.page_size = 1;
    auto scan = indexed;
    scan.full_scan = true;
    auto bounded = now();
    bounded.max_visits = 0;
    Page first;
    do {
        ++bounded.max_visits;
        first = f.store->search(indexed, bounded);
        REQUIRE(bounded.max_visits < 256);
    } while (first.status == Status::Exhausted);
    REQUIRE(first.status == Status::Ok && first.hits.at(0).finding.record.version == messages[0] && first.next);
    REQUIRE(f.store->search(scan, bounded).status == Status::Exhausted);
    REQUIRE(f.store->search(scan, now()).status == Status::Ok);
    const auto refused = f.store->search(scan, now(), first.next);
    REQUIRE(refused.status == Status::Exhausted && !refused.next && refused.hits.empty() && !refused.examined);
    const auto denied = f.store->prepare(scan, now(), first.next);
    REQUIRE(denied.status() == Status::Exhausted && f.store->deliver(denied, bounded.access).hits.empty());
    auto smaller = bounded;
    --smaller.max_visits;
    REQUIRE(f.store->prepare(indexed, smaller, first.next).status() == Status::Exhausted);
    const auto prepared = f.store->prepare(indexed, now(), first.next);
    REQUIRE(prepared.status() == Status::Ok);
    const auto second = f.store->deliver(prepared, bounded.access);
    REQUIRE(second.status == Status::Ok && second.hits.at(0).finding.record.version == messages[1] && second.next);
    REQUIRE(f.store->search(scan, now(), second.next).status == Status::Exhausted);
    auto changed = bounded.access;
    ++changed.generation;
    REQUIRE(f.store->context(prepared, changed, 128).status == Status::Stale);
    REQUIRE(f.store->context(prepared, bounded.access, 128).text == "second\n");
    const auto third = f.store->search(indexed, bounded, second.next);
    REQUIRE(third.status == Status::Ok && third.hits.at(0).finding.record.version == messages[2] && !third.next);
}

void shared_work_limit() {
    Fixture f;
    Proof layer{f.evidence("left"), f.evidence("right")};
    for (std::uint64_t i = 0; i < 16; ++i) {
        layer = {f.put(derived(actor(20 + i), "left", layer), Action::Publish),
                 f.put(derived(actor(40 + i), "right", layer), Action::Publish)};
    }
    auto cut = f.store->cut();
    Query q;
    q.kind = Kind::Projection;
    q.page_size = 1;
    for (auto r : {now(), then(cut)}) {
        r.max_visits = 65;
        REQUIRE(f.has(layer[0], r));
        auto denied = r;
        denied.access.allows = [](const Version&, std::string_view) { return false; };
        REQUIRE(f.store->get(layer[0].id, denied).status == Status::Unavailable);
        r.max_visits = 16;
        auto missing = f.store->get(layer[0].id, r);
        REQUIRE(missing.status == Status::Exhausted);
        REQUIRE(missing.findings.empty() && missing.rebuttals.empty() && missing.truth == Truth::Unknown);
        REQUIRE(f.store->history(layer[0].id, r, 1000000).status == Status::Exhausted);
        for (bool scan : {false,true}) {
            q.full_scan = scan;
            r.max_visits = 1200;
            auto first = f.store->search(q, r);
            REQUIRE(first.status == Status::Ok && first.next && first.hits.size() == 1);
            auto prepared = f.store->prepare(q, r);
            REQUIRE(f.store->context(prepared, r.access, 64).status == Status::Ok);
            r.max_visits = 80;
            auto short_page = f.store->search(q, r, first.next);
            REQUIRE(short_page.status == Status::Exhausted && short_page.hits.empty());
            REQUIRE(!short_page.next && short_page.examined == 0);
            auto failed = f.store->prepare(q, r);
            REQUIRE(failed.status() == Status::Exhausted);
            REQUIRE(f.store->deliver(failed, r.access).status == Status::Exhausted);
            REQUIRE(f.store->context(failed, r.access, 64).text.empty());
            r.max_visits = 1200;
            REQUIRE(f.store->search(q, r, first.next).status == Status::Ok);
            auto count = q;
            count.max_candidates = 1;
            auto limited = f.store->search(count, r);
            REQUIRE(limited.status == Status::Exhausted && !limited.next);
            REQUIRE(limited.examined == 0 && limited.hits.empty());
        }
    }
}

void wide_admission() {
    Fixture f;
    Proof all;
    auto alternative = body(Kind::Claim, a, "one");
    for (std::uint64_t id = 0; id < 64; ++id) {
        auto evidence = body(Kind::Evidence, actor(100 + id), "input");
        if (id != 63) evidence.access = "other";
        all.push_back(f.put(evidence));
        alternative.alternatives.push_back({all.back()});
    }
    auto one = f.put(alternative);
    auto joined = f.put(derived(b, "all", all), Action::Publish);
    auto read = now();
    read.max_visits = 65;
    REQUIRE(f.store->get(one.id, read).status == Status::Exhausted);
    read.max_visits = 66;
    auto answer = f.store->get(one.id, read);
    REQUIRE(answer.status == Status::Ok && answer.findings.front().grounds == Proof{all.back()});
    REQUIRE(f.store->get(joined.id, read).status == Status::Unavailable);
    read.access = audience(true);
    read.max_visits = 64;
    REQUIRE(f.store->get(joined.id, read).status == Status::Exhausted);
    read.max_visits = 65;
    REQUIRE(f.has(joined, read));
    auto statement = role(a, Role::Property);
    read.max_visits = 1;
    REQUIRE(f.store->resolve(statement, read).status == Status::Exhausted);
    auto at = f.store->cut();
    auto why = f.store->explain(statement, b, read, at, at, 100000);
    REQUIRE(why.status == Status::Exhausted && why.events.empty() && !why.before && !why.after);
    read.max_visits = 0;
    unsigned calls = 0;
    read.access.allows = [&](const Version&, std::string_view) { ++calls; return true; };
    REQUIRE(f.store->get(one.id, read).status == Status::Exhausted);
    REQUIRE(f.store->history(one.id, read, 100).status == Status::Exhausted);
    REQUIRE(calls == 0);
}

void unrelated_history_gap() {
    Fixture f;
    auto old = f.put(body(Kind::Evidence, entity("unrelated"), "unrelated"),
                     Action::Create, Retention::RevisionOnly);
    auto relevant = f.evidence("relevant");
    auto claim = body(Kind::Claim, a, "answer");
    claim.alternatives = {{relevant}};
    auto answer = f.put(claim);
    const auto past = then(f.store->cut());
    f.change(old, Action::Demote);
    auto read = past;
    read.max_visits = 8;
    Query q;
    q.kind = Kind::Claim;
    q.page_size = 10;
    auto result = f.store->search(q, read);
    REQUIRE(result.status == Status::Ok && result.hits.size() == 1);
    REQUIRE(result.hits.front().finding.record.version == answer);
    // At an older cut, an absent local selector must still scan for
    // truncated rows. A scan already paid for is not a second proof.
    read.max_visits = 3;
    REQUIRE(f.store->resolve(role(b, Role::Property), read).status == Status::Exhausted);
    read.max_visits = 6;
    REQUIRE(f.store->resolve(role(b, Role::Property), read).status == Status::Ok);
}

void proof_depth_boundary() {
    Fixture f;
    auto last = f.evidence("leaf");
    Version prior;
    for (std::uint64_t depth = 2; depth <= 128; ++depth) {
        auto c = body(Kind::Claim, actor(1000 + depth), "link");
        c.alternatives = {{last}};
        prior = last;
        // Reopen at the boundary, not after each of 127 setup commits.
        auto result = f.store->apply(f.edit(f.store->next(), Action::Create, c));
        REQUIRE(result.status == Status::Ok);
        last = result.version;
    }
    f.reload();
    REQUIRE(f.has(last));
    REQUIRE(f.store->history(last.id, now(), 128).status == Status::Ok);
    REQUIRE(f.store->history(last.id, now(), 127).status == Status::Exhausted);
    auto next = body(Kind::Claim, a, "too deep");
    next.alternatives = {{last}};
    auto expected = f.store->next();
    f.apply(f.edit(expected, Action::Create, next), Status::Invalid);
    // The shallow visit of 'prior' must not mask its deeper occurrence.
    next.alternatives = {{last}, {prior}};
    f.apply(f.edit(expected, Action::Create, next), Status::Invalid);
    REQUIRE(f.store->next() == expected);
    next.alternatives = {{prior}};
    auto accepted = f.put(next);
    REQUIRE(f.has(accepted) && f.has(last));
    REQUIRE(f.store->pending().empty());
}

void nested_rival() {
    Fixture f;
    auto first = f.evidence("first");
    auto second = f.evidence("second");
    auto claim = body(Kind::Claim, a, "Omsk");
    claim.property = "city";
    claim.cardinality = Cardinality::Exclusive;
    claim.alternatives = {{first}};
    auto city = f.put(claim);
    // Construct two independent chains with different selectors. Reload
    // at observation points, not after each intermediate setup edit.
    auto extend = [&](Version input, std::uint64_t id, unsigned count) {
        while (count--) {
            auto step = body(Kind::Claim, actor(id++), "step");
            step.alternatives = {{input}};
            auto r = f.store->apply(f.edit(f.store->next(), Action::Create, step));
            REQUIRE(r.status == Status::Ok);
            input = r.version;
        }
        return input;
    };
    auto parent = extend(city, 1000, 125);
    auto other = f.put(derived(c, "independent", {first}), Action::Publish);
    auto card = f.put(derived(a, "visit Omsk", {parent}), Action::Publish);
    Query q;
    q.kind = Kind::Projection;
    const auto prior = f.store->cut();
    auto expect = [&](Read r, bool supported) {
        const auto truth = supported ? Truth::Supported : Truth::Disputed;
        REQUIRE(f.store->get(city.id, r).truth == truth);
        REQUIRE(f.has(parent, r) == supported);
        REQUIRE(f.has(card, r) == supported);
        f.search(q, supported ? Proof{other, card} : Proof{other}, r);
        auto context = f.store->context(f.store->prepare(q, r), r.access, 256);
        REQUIRE(context.status == Status::Ok);
        REQUIRE(context.text == (supported ? "independent\nvisit Omsk\n" : "independent\n"));
        REQUIRE(context.citations == (supported ? Proof{other, first, card, parent} : Proof{other, first}));
    };
    expect(now(), true);
    claim.text = "Tomsk";
    claim.alternatives = {{second}};
    auto rival = f.put(claim);
    auto contested = f.store->cut();
    expect(now(), false);
    f.change(rival, Action::Withdraw);
    expect(now(), true);
    expect(then(contested), false);
    expect(then(prior), true);

    auto review = body(Kind::Claim, b, "positive");
    review.cardinality = Cardinality::Exclusive;
    review.alternatives = {{second}};
    auto signed_off = f.put(review);
    auto long_path = extend(signed_off, 2000, 125);
    claim.alternatives = {{long_path}};
    auto long_rival = f.put(claim);
    expect(now(), false);

    // A further independent dispute can exceed the bounded read. It
    // must not decide a fact, or publish a partial page or context.
    review.text = "negative";
    review.access = "review";
    auto reader = now();
    reader.access = audience(true);
    review.alternatives = {{f.evidence("third")}};
    auto boundary = f.put(review);
    expect(reader, true); // exactly 256 active records is still conclusive
    review.alternatives = {{extend(f.evidence("fourth"), 3000, 3)}};
    auto extra = f.change(boundary, Action::Correct, review);
    expect(now(), false); // the extra review is not visible to this reader
    REQUIRE(f.store->get(card.id, reader).status == Status::Exhausted);
    REQUIRE(f.has(other, reader));
    auto nested = f.store->resolve(role(actor(1124), Role::Property), reader);
    REQUIRE(nested.status == Status::Exhausted && nested.findings.empty());
    const auto at = f.store->cut();
    const auto explanation = f.store->explain(role(actor(1124), Role::Property), a, reader, at, at, 100000);
    REQUIRE(explanation.status == Status::Exhausted && explanation.events.empty());
    for (bool scan : {false,true}) {
        q.full_scan = scan;
        auto page = f.store->search(q, reader);
        REQUIRE(page.status == Status::Exhausted && page.hits.empty() && !page.next);
        auto context = f.store->context(f.store->prepare(q, reader), reader.access, 256);
        REQUIRE(context.status == Status::Exhausted && context.text.empty() && context.citations.empty());
    }
    f.change(extra, Action::Withdraw);
    expect(reader, false);
    f.change(long_rival, Action::Withdraw);
    expect(reader, true);
}

void generated_proof_transition() {
    for (auto depth : {Retention::Full, Retention::Journal, Retention::RevisionOnly}) {
        Fixture f;
        auto retired = f.evidence("retired");
        auto independent = f.evidence("independent");
        auto claim = body(Kind::Claim, a, "survives");
        claim.alternatives = {{retired}, {independent}};
        auto initial = f.put(claim, Action::Create, depth);
        auto trigger = f.edit(retired, Action::Erase);
        trigger.audit = {actor(8), 200, 8};
        if (depth == Retention::Journal) {
            trigger.action = Action::SetRetention;
            trigger.retention = Retention::RevisionOnly;
        }
        auto cut = f.apply(trigger).cut;
        auto current = f.store->get(initial.id, now());
        REQUIRE(current.status == Status::Ok && current.findings.size() == 1);
        auto& kept = current.findings.front();
        auto& reduced = kept.record;
        REQUIRE(kept.grounds == Proof{independent});
        REQUIRE(reduced.since == cut && reduced.version.revision.value() == 2);
        REQUIRE(reduced.action == Action::PruneProof && reduced.audit.actor == ActorRef{});
        REQUIRE(!reduced.audit.recorded_at && !reduced.audit.reason);
        f.apply(f.edit(reduced.version, Action::PruneProof), Status::Invalid);
        auto request = f.edit(reduced.version, Action::Demote);
        request.audit.recorded_at.reset();
        f.apply(request, Status::Invalid);
        request.audit.recorded_at = 0;
        f.apply(request);
        auto read = now();
        read.access = audience(true);
        auto trace = f.store->history(initial.id, read, 32);
        if (depth == Retention::RevisionOnly) {
            REQUIRE(trace.status == Status::HistoryUnavailable && trace.events.empty());
            continue;
        }
        REQUIRE(trace.status == Status::Ok && trace.events.size() == 2);
        const auto& lost = trace.events.front();
        REQUIRE(lost.action == Action::PruneProof && lost.since == cut);
        REQUIRE(!lost.recorded_at && !lost.reason);
        REQUIRE(lost.details.has_value() == (depth == Retention::Full));
        REQUIRE(trace.events.back().recorded_at == 0 && trace.events.back().reason == 4);
    }
}

void run() {
    shared_work_limit();
    wide_admission();
    unrelated_history_gap();
    independent_proofs();
    continuation_ceiling();
    proof_depth_boundary();
    nested_rival();
    generated_proof_transition();
    diamond_provenance();
    symmetric_identity_dispute();
    period_is_not_a_decision();
    retry_identity();
    opposing_positions();
    moving_or_mistaken();
    statement_or_extraction();
    contested_cards();
    attachment_affinity();
    queued_suggestion();
    do_not_reconstruct();
    historical_erasure();
    mandatory_retention();
    between_conversations();
    planning_dependencies();
    tokenless_document();
    configured_scoring();
    shared_analysis();
    token_phrase();
    binary_admission();
    recall_arithmetic();
    recall_is_not_evidence();
    recall_across_revisions();
    relevance_not_truth();
    invalid_inputs();
    changed_membership();
    source_revisions();
    exact_addresses();
    independent_history();
    event_time_and_rebuttal();
    historical_gap();
    missing_indirect_history();
    missing_rival_history();
    lost_role_proof();
    independent_role_history();
    trim_and_recompute();
    source_boundary();
    concurrent();
    absent();
    access();
    recipe();
    retention();
    forget();
    perspectives();
    other_entities();
    time_semantics();
    negation();
    proofs();
    book();
    operator_interval();
    collision(false);
    collision(true);
    proposal();
    aliases();
}

} // namespace

int main(int argc, char** argv) try {
    if (argc > 1) root = argv[1];
#if defined(AM_REVISION_REOPEN)
    REQUIRE(!root.empty() && !std::filesystem::exists(root));
#endif
    run();
    rebuild = true;
    run();
    std::cout << "PASS " << test_number << " revision fixtures including rebuilt current indexes\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "fixture " << test_number << ": " << e.what() << '\n';
    return 1;
}
