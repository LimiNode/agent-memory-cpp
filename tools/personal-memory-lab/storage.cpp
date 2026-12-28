// Separate lab control: no production changes and no direct MDBX operations.
#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxDerivedPublicationStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxConversationEpisodeMemory.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxConversationImportSink.hpp>
#include <agent_memory/lexical/ExactLexicalIndex.hpp>
#include <agent_memory/retrieval/HybridRetrievalEngine.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace am = agent_memory;
namespace ex = am::experimental;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using State = ex::EpisodeReadStatus;
using Sink = am::IConversationImportSink;

constexpr std::uint64_t upper = 64U * 1024U * 1024U;
constexpr std::uint64_t growth = 128U * 1024U;
const am::ConversationStoreAccess auth{am::ScopeId{"synthetic"}, "pm1-fixture"};

void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

struct Message {
    unsigned id, day, seen;
    std::string chat, account, body;
    am::ConversationRef conversation;
    am::ActorRef speaker;
    am::EntryRef ref;
    am::KnowledgeUnitId unit;
};


std::vector<Message> load(const fs::path& file) {
    std::ifstream input(file);
    std::string line;
    std::getline(input, line);
    std::map<std::string, std::uint64_t> chats, accounts;
    std::vector<Message> events(1); // The fixture uses one-based ids.
    while (std::getline(input, line)) {
        Message m{};
        std::istringstream row(line);
        row >> m.id >> m.day >> m.seen >> m.chat >> m.account;
        check(row.get() == '\t' && m.id == events.size(), "invalid fixture row");
        std::getline(row, m.body);
        if (!m.body.empty() && m.body.back() == '\r') m.body.pop_back();
        const auto chat = chats.emplace(m.chat, chats.size() + 1).first->second;
        const auto actor = accounts.emplace(m.account, accounts.size() + 1).first->second;
        m.conversation = {"pm1", am::ConversationId{chat}};
        m.speaker = {"accounts", am::ActorId{actor}};
        events.push_back(m);
    }
    check(events.size() == 82, "missing fixture");
    return events;
}

std::shared_ptr<am::MdbxStorageContext> open_db(const fs::path& path) {
    mdbxc::Config config;
    config.pathname = path.string();
    config.no_subdir = true;
    config.relative_to_exe = false;
    config.max_dbs = 32;
    config.page_size = 4096;
    config.size_upper = upper;
    config.growth_step = growth;
    return am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
}


am::ConversationSourceObservation observe(const Message& m, const std::string& id) {
    am::ConversationSourceObservation result;
    result.conversation = m.conversation;
    result.scope = auth.scope;
    result.actor = m.speaker;
    result.llm_role = m.account == "bot" ? am::ConversationLlmRole::Assistant : am::ConversationLlmRole::User;
    result.observer = am::ActorRef{"service", am::ActorId{std::uint64_t{1}}};
    result.producer = "pm1";
    result.source_unix_us = m.day * 86400000000LL;
    result.observed_unix_us = m.seen * 86400000000LL;
    result.source.identity = am::ConversationSourceIdentity::ExternalEvent;
    result.source.event = am::ExternalObjectRef{"fixture", "local", "pm1", "message", std::nullopt,
        am::ExternalObjectKey{id}};
    result.source.revision = am::SourceRevisionId{"synthetic-v1"};
    result.source.adapter_recipe = "pm1-v1";
    result.source.evidence = {am::ArtifactBindingId{"messages-tsv"}, id};
    result.payload = am::ConversationSourceMessage{am::ConversationSourceMessageKind::Created, {m.body, {}}};
    return result;
}

struct Samples {
    std::vector<double> us;

    template<class Operation>
    void measure(Operation operation) {
        const auto start = Clock::now();
        operation();
        us.push_back(std::chrono::duration<double, std::micro>(Clock::now() - start).count());
    }

    void report(const char* label) {
        std::sort(us.begin(), us.end());
        std::cout << label << " n=" << us.size() << " us_p50_95_99";
        for (auto p : {50, 95, 99}) std::cout << ' ' << us[(p * us.size() + 99) / 100 - 1];
        std::cout << '\n';
    }
};


void cross_chat(const std::vector<Message>& events, Sink& sink, ex::MdbxConversationEpisodeMemory& memory) {
    // The host grants Alex's private request access to the stage group, not other DMs.
    am::ExactLexicalIndex index;
    for (std::size_t i = 1; i < events.size(); ++i) {
        const auto& m = events[i];
        if ((m.chat != "stage" && m.chat != "dm:alex") || m.seen > 5) continue;
        const auto read = memory.inspect(sink.history(), auth, m.unit);
        check(read.status == State::Current && read.hit && read.hit->body == m.body,
              "required evidence unavailable");
        am::Metadata metadata;
        metadata.set("author", m.account);
        metadata.set("scope", "alex-private");
        std::vector<am::Token> tokens;
        std::istringstream input(read.hit->body);
        for (std::string word; input >> word;) {
            const auto n = tokens.size();
            tokens.push_back({word, am::TextRange{n, 1}, n, am::TokenKind::Word});
        }
        const auto key = std::to_string(i);
        index.upsert({am::ChunkId{key}, {am::ResourceId{key}, 1, 11, 17}, tokens, metadata});
    }
    const am::HybridRetrievalEngine engine(index);
    const auto request = [&](const std::string& query, unsigned id) {
        const auto reply = engine.retrieve({query, 1, {{"author", "al"}, {"scope", "alex-private"}}});
        check(reply.size() == 1 && reply.items[0].lexical.chunk_id == am::ChunkId{std::to_string(id)},
              "K=1 did not preserve the scoped source");
    };
    request(u8"первую", 8);
    request(u8"сделал", 11);
    check(engine.retrieve({u8"сделал", 1, {{"scope", "other"}}}).empty(), "wrong audience");
}


void correct(Sink& sink, Message& m) {
    auto envelope = sink.history().read_exact(auth, m.ref).records.at(0).envelope;
    envelope.metadata.ref.revision = am::EventRevision{std::uint64_t{2}};
    envelope.payload = am::ConversationPayload{am::ConversationMessageCreated{
        {std::string{"No such relationship."}, {}}}};
    auto result = sink.correct(auth, envelope, m.ref.revision, "fixture");
    check(result.status == am::ConversationWriteStatus::Applied && result.ref, "correction failed");
    m.ref = *result.ref;
}

void remove_source(Sink& sink, const Message& m) {
    auto erase = observe(m, "tombstone");
    erase.payload = am::ConversationTombstoned{m.ref};
    const auto result = sink.import_observation(auth, erase);
    check(result.status == am::ConversationWriteStatus::Applied && result.ref, "tombstone failed");
}

// Optional matched replay. The host supplies normalized terms and the permitted
// partition only. BM25 k1 is explicit because the library default is different.
void compare_bm25(const fs::path& requests, const std::vector<Message>& messages,
                  Sink& sink, ex::MdbxConversationEpisodeMemory& memory) {
    std::ifstream input(requests);
    unsigned count = 0, roots = 0;
    for (std::string line; std::getline(input, line);) {
        std::istringstream header(line);
        std::string number, terms, expected;
        std::getline(header, number, '\t');
        std::getline(header, terms, '\t');
        std::getline(header, expected, '\t');
        unsigned n = 0;
        header >> n;
        check(header && n < messages.size(), "invalid partition size");
        am::ExactLexicalIndex index({{1.2F, 0.75F}});
        for (unsigned i = 0; i < n; ++i) {
            std::getline(input, line);
            std::istringstream record(line);
            unsigned id = 0;
            record >> id;
            const auto& m = messages.at(id);
            const auto current = memory.inspect(sink.history(), auth, m.unit);
            check(current.status == State::Current && current.hit && m.body == current.hit->body &&
                  current.hit->sources.at(0).content == m.ref, "lexical source changed");
            std::vector<am::Token> tokens;
            for (std::string word; record >> word;) {
                const auto pos = tokens.size();
                tokens.push_back({word, am::TextRange{pos, 1}, pos, am::TokenKind::Word});
            }
            am::Metadata metadata;
            metadata.set("partition", number);
            const std::string key = std::to_string(id + 1000);
            index.upsert({am::ChunkId{key}, {am::ResourceId{key}, 1, 11, 17}, tokens, metadata});
            ++roots;
        }
        const am::HybridRetrievalEngine engine(index);
        const auto reply = engine.retrieve({terms, 4, {{"partition", number}}});
        std::istringstream ids(expected);
        unsigned id = 0;
        std::size_t rank = 0;
        while (ids >> id) {
            if (rank >= reply.size() ||
                reply.items[rank].lexical.chunk_id != am::ChunkId{std::to_string(id + 1000)})
                throw std::runtime_error("BM25 disagreement on " + number + " at " + std::to_string(rank));
            ++rank;
        }
        check(rank == reply.size(), "BM25 excess results");
        ++count;
    }
    check(count == 80, "incomplete BM25 replay");
    std::cout << "matched_bm25=" << count << " hydrated=" << roots << '\n';
}

// Diagnostic only. Do not feed a partial page or a filtered history facade back
// into the stock episode recipe. Check the original evidence under one host lease.
struct Walk {
    bool complete = false;
    bool same = false;
    std::size_t visits = 0;
    std::size_t pages = 0;
    std::size_t decoded = 0;
    std::size_t output = 0;
};

Walk paged(const am::IConversationHistory& history, const am::EntryRef& expected,
           std::size_t visits = 2048, std::size_t page_size = 64) {
    constexpr std::size_t decoded = 8U * 1024U * 1024U;
    constexpr std::size_t output = 512U * 1024U;
    Walk walk;
    std::optional<am::ConversationContinuation> cursor;
    unsigned matches = 0;
    do {
        if (walk.visits >= visits || walk.decoded >= decoded ||
            walk.output >= output || walk.pages == 32) return walk;
        const am::ConversationReadLimits limits{
            page_size, output - walk.output, visits - walk.visits, decoded - walk.decoded};
        const auto page = history.read_current(auth, expected.conversation, limits, cursor);
        check(page.visited_records <= limits.max_visited_records &&
              page.decoded_bytes <= limits.max_decoded_bytes &&
              page.output_bytes <= limits.max_output_bytes, "charge outside budget");
        ++walk.pages;
        walk.visits += page.visited_records;
        walk.decoded += page.decoded_bytes;
        walk.output += page.output_bytes;
        const auto wanted = page.continuation ? am::ConversationReadStatus::Partial
                                              : am::ConversationReadStatus::Complete;
        if (page.status != wanted || (page.messages.empty() && page.continuation)) return walk;
        for (const auto& m : page.messages) {
            if (m.origin.entry == expected.entry && m.status == am::ConversationMessageState::Live &&
                m.state == expected && m.content_ref == expected && m.content && m.content->text)
                ++matches;
        }
        cursor = page.continuation;
    } while (cursor);
    walk.complete = true;
    walk.same = matches == 1;
    return walk;
}

// Compare one long conversation to many independent short ones. A continuation
// is not authority to mark either the first or the last message current.
void boundary(const fs::path& path, const Message& prototype, bool cached) {
    am::ConversationDurableProfileOptions profile{
        "pm1", {64, 1024, 8, 2U * 1024U * 1024U, 1024, 2U * 1024U * 1024U}, upper, growth};
    profile.other_profile_peak_dbis = 7;
    if (cached) profile.max_current_cache_bytes = 8U * 1024U * 1024U;
    auto env = open_db(path);
    auto sink = am::create_mdbx_conversation_import_sink(env, profile);
    const auto chat = prototype.conversation;
    check(sink->create_conversation(auth, chat).status == am::ConversationWriteStatus::Applied,
          "cannot create boundary conversation");
    ex::MdbxConversationEpisodeMemory memory(env, "pm1_episodes");
    am::EntryRef first, last_source;
    am::KnowledgeUnitId original;
    for (unsigned i = 1; i <= 512; ++i) {
        auto m = prototype;
        m.body = "source number " + std::to_string(i);
        m.day = m.seen = i;
        auto event = sink->import_observation(auth, observe(m, std::to_string(i)));
        check(event.status == am::ConversationWriteStatus::Applied && event.ref, "boundary import failed");
        if (i == 1) {
            first = *event.ref;
            original = memory.publish(sink->history(), auth, chat, {first.entry});
        }
        if (i != 1 && i != 16 && i != 32 && i != 63 && i != 64 && i != 65 &&
            i != 128 && i != 256 && i != 320 && i != 341 && i != 342 && i != 384 && i != 512) continue;
        last_source = *event.ref;
        if (cached && i > 1) {
            check(!paged(sink->history(), first, i - 1).same, "short cold allowance accepted");
            const auto cold = paged(sink->history(), first);
            const auto warm = paged(sink->history(), first);
            std::cout << "cached=" << i << " cold_visits=" << cold.visits
                      << " warm_visits=" << warm.visits << " pages=" << warm.pages
                      << " output=" << warm.output << '\n';
            check(cold.same && warm.same && cold.visits == i && warm.output == cold.output,
                  "cached walk did not preserve the source or charges");
        }
        const auto page = sink->history().read_current(auth, chat, {64, 512*1024, 2048, 8*1024*1024});
        const auto exact = sink->history().read_exact(auth, first, {});
        check(exact.status == am::ConversationReadStatus::Complete && exact.records.size() == 1,
              "history unexpectedly lost the first source");
        const auto inspect = memory.inspect(sink->history(), auth, original);
        const auto walk = paged(sink->history(), first);
        const auto wide = paged(sink->history(), first, 2048, 512);
        const auto last = paged(sink->history(), *event.ref);
        std::cout << "walk=" << i << " pages=" << walk.pages << " visits=" << walk.visits
                  << " decoded=" << walk.decoded << " output=" << walk.output
                  << " first=" << walk.same << " last=" << last.same
                  << " one_pass_visits=" << wide.visits << '\n';
        check(wide.same && walk.same == last.same, "inconsistent walk");
        check(walk.same == (cached || i <= 341), "unexpected diagnostic walk boundary");
        if (!cached) check(!paged(sink->history(), first, walk.visits - 1).same, "short budget accepted");
        const auto search = memory.search(sink->history(), auth, {original}, "source");
        unsigned refused = 0;
        for (auto key : {first.entry, event.ref->entry}) {
            try {
                const auto id = memory.publish(sink->history(), auth, chat, {key});
                check(i <= 64 && id.value(), "publication admitted an incomplete fold");
            } catch (const std::invalid_argument& error) {
                if (std::string(error.what()) != "episode requires bounded live source evidence") throw;
                ++refused;
            }
        }
        std::cout << "messages=" << i << " page=" << page.messages.size()
                  << " next=" << bool(page.continuation) << " denied_publish=" << refused
                  << " current=" << (inspect.status == State::Current)
                  << " unavailable=" << (inspect.status == State::Unavailable)
                  << " visits=" << page.visited_records << '\n';
        if (i <= 64) {
            check(!page.continuation && !refused && inspect.status == State::Current &&
                  search.hits.size() == 1, "unexpected refusal inside page");
        } else {
            check(page.continuation && refused == 2 && inspect.status == State::Unavailable &&
                  !inspect.hit && search.status == ex::EpisodeSearchStatus::Unavailable &&
                  search.hits.empty(), "incomplete fold was not fail-closed");
        }
    }
    const am::ConversationReadLimits half{256, 512*1024, 2048, 8*1024*1024};
    const auto old_page = sink->history().read_current(auth, chat, half);
    check(old_page.continuation.has_value(), "expected an old snapshot");
    auto changed = prototype;
    changed.ref = last_source;
    correct(*sink, changed);
    const auto old_tail = sink->history().read_current(auth, chat, half, old_page.continuation);
    check(old_tail.status == am::ConversationReadStatus::Complete && !old_tail.messages.empty() &&
          old_tail.commit_generation == old_page.commit_generation &&
          old_tail.messages.back().content_ref == last_source, "old continuation not pinned");
    const auto stale = paged(sink->history(), last_source, 2048, 512);
    const auto fresh = paged(sink->history(), changed.ref, 2048, 512);
    check(stale.complete && !stale.same && fresh.same, "fresh correction not visible");
    std::cout << "old_snapshot=" << old_tail.commit_generation << " latest_rejects_old=1\n";
}

std::string body_digest(const std::string& body) {
    std::string hex;
    for (const auto byte : am::sha256(body)) {
        hex.push_back("0123456789abcdef"[byte >> 4]);
        hex.push_back("0123456789abcdef"[byte & 15]);
    }
    return hex;
}

// Private fixture ledger, never a provider payload. Recheck all roots on
// the same writer-serialized thread. Do not retain bytes of refused rows.
void witnesses(const char* phase, const std::vector<Message>& messages,
               Sink& sink, ex::MdbxConversationEpisodeMemory& memory) {
    for (std::size_t i = 1; i < messages.size(); ++i) {
        const auto& m = messages[i];
        const auto read = memory.inspect(sink.history(), auth, m.unit);
        std::cout << "witness " << phase << ' ' << i << ' ' << m.unit.value();
        if (read.status == State::Stale && !read.hit) {
            std::cout << " stale\n";
            continue;
        }
        check(read.status == State::Current && read.hit && read.hit->sources.size() == 1,
              "unknown witness status");
        const auto& source = read.hit->sources.front();
        check(source.content == m.ref && source.state == m.ref && source.root == m.ref.entry &&
              read.hit->unit == m.unit && read.hit->body == m.body, "invalid witness");
        const auto record = sink.history().read_exact(auth, source.content);
        check(record.status == am::ConversationReadStatus::Complete && record.records.size() == 1,
              "missing witness metadata");
        const auto& meta = record.records.front().envelope.metadata;
        const auto role = m.account == "bot" ? am::ConversationLlmRole::Assistant : am::ConversationLlmRole::User;
        check(meta.actor == m.speaker && meta.observer == am::ActorRef{"service", am::ActorId{std::uint64_t{1}}} &&
              meta.llm_role == role && meta.ref == m.ref && meta.scope == auth.scope,
              "witness attribution mismatch");
        std::cout << " current " << source.content.conversation.id.value() << ' '
                  << source.content.entry.value() << ' ' << source.content.revision.value() << ' '
                  << source.state.revision.value() << ' ' << meta.actor->id.value() << ' '
                  << meta.source_unix_us.value() << ' ' << meta.observed_unix_us.value() << ' '
                  << body_digest(read.hit->body) << '\n';
    }
}

// Lab storage-only publication. These two alternatives require separate
// ordered sets. Neither a body nor its storage marker authorizes release.
am::DerivedPublicationRequest proof(const Message& child, const Message& parent) {
    am::DerivedPublicationRequest request;
    request.scope_id = auth.scope;
    request.publication_id = "pm1-grandchild-" + std::to_string(child.id);
    request.kind = am::ProjectionKind::Summary;
    request.generation = request.output_revision = 1;
    request.body = "IF accepted(son(p,ol)) AND accepted(daughter(ol,val)) THEN grandson(p,val)";
    request.dependency_frontier = "pm1-kinship-v1";
    for (const auto* m : {&child, &parent}) {
        // Single-revision, first-generation episode fixtures.
        request.inputs.push_back({m->unit, 1, 1, body_digest(m->body)});
    }
    return request;
}

unsigned matches(const am::MdbxDerivedPublicationStore& store,
                 const std::vector<am::DerivedPublicationRequest>& outputs) {
    using Status = am::DerivedPublicationReadStatus;
    unsigned n = 0;
    for (const auto& item : outputs) {
        const auto read = [&](const am::ScopeId& scope, const auto& roots, const std::string& frontier) {
            return store.read(scope, item.publication_id, roots, frontier);
        };
        auto reversed = item.inputs;
        std::reverse(reversed.begin(), reversed.end());
        check(read(auth.scope, reversed, item.dependency_frontier).status == Status::StoredMismatch &&
              read(auth.scope, item.inputs, "pm1-v2").status == Status::StoredMismatch &&
              read(am::ScopeId{"other"}, item.inputs, item.dependency_frontier).status ==
                  Status::ScopeMismatch, "publication lost scope, order or recipe");
        const auto result = read(auth.scope, item.inputs, item.dependency_frontier);
        check(result.status == Status::StoredMatch && result.publication &&
              !result.publication->fenced_admission && result.publication->request.body == item.body,
              "storage-only publication changed");
        ++n;
    }
    return n;
}

void run(const fs::path& path, std::vector<Message> events, const fs::path& requests) {
    const std::uint64_t copies = (events.size() - 1) / 81;
    am::ConversationDurableProfileOptions profile{
        "pm1", {64 * copies, 256 * copies, 8, 1024U * 1024U * copies,
                256 * copies, 1024U * 1024U * copies}, upper, growth};
    profile.other_profile_peak_dbis = 7;
    Samples ingest, publish, inspect, change;
    am::KnowledgeUnitId original, alternative;
    {
        auto env = open_db(path);
        auto sink = am::create_mdbx_conversation_import_sink(env, profile);
        std::map<std::string, bool> opened;
        for (std::size_t i = 1; i < events.size(); ++i) {
            auto& m = events[i];
            if (opened.emplace(m.chat, true).second)
                check(sink->create_conversation(auth, m.conversation).status ==
                      am::ConversationWriteStatus::Applied, "create conversation failed");

            auto observation = observe(m, std::to_string(i));
            ingest.measure([&] {
                auto result = sink->import_observation(auth, observation);
                check(result.status == am::ConversationWriteStatus::Applied && result.ref, "import failed");
                m.ref = *result.ref;
            });
        }
        std::cout << "raw_messages=" << events.size() - 1 << " chats=" << opened.size()
                  << " raw_file_bytes=" << fs::file_size(path) << '\n';
        ex::MdbxConversationEpisodeMemory memory(env, "pm1_episodes");
        for (std::size_t i = 1; i < events.size(); ++i) {
            auto& m = events[i];
            publish.measure([&] {
                m.unit = memory.publish(sink->history(), auth, m.conversation, {m.ref.entry});
            });
        }
        original = memory.publish(sink->history(), auth, events[32].conversation,
                                  {events[32].ref.entry, events[33].ref.entry});
        alternative = memory.publish(sink->history(), auth, events[34].conversation,
                                     {events[34].ref.entry, events[33].ref.entry});
        std::cout << "with_episodes_file_bytes=" << fs::file_size(path) << '\n';
    }
    const auto support_checks = requests == "--supports";
    const auto emit = requests == "--witnesses";
    std::vector<am::DerivedPublicationRequest> manifests;
    if (support_checks) {
        const auto env = open_db(path);
        am::MdbxDerivedPublicationStoreOptions options;
        options.context = env;
        options.table_prefix = "pm1_episodes";
        am::MdbxDerivedPublicationStore store(options);
        manifests = {proof(events[32], events[33]), proof(events[34], events[33])};
        for (const auto& item : manifests) store.publish(item);
        check(matches(store, manifests) == 2, "proof publication failed");
    }
    {
        auto env = open_db(path);
        auto sink = am::open_mdbx_conversation_import_sink(env, profile);
        ex::MdbxConversationEpisodeMemory memory(env, "pm1_episodes");
        for (std::size_t i = 1; i < events.size(); ++i) {
            const auto& m = events[i];
            const auto& meta = sink->history().read_exact(auth, m.ref).records;
            check(meta.size() == 1, "missing source");
            const auto& observed = meta.front().envelope.metadata;
            check(observed.actor == m.speaker && observed.observer &&
                  observed.observed_unix_us == m.seen * 86400000000LL &&
                  observed.source_unix_us == m.day * 86400000000LL, "source metadata mismatch");

            inspect.measure([&] {
                const auto read = memory.inspect(sink->history(), auth, m.unit);
                check(read.status == State::Current && read.hit && read.hit->body == m.body &&
                      read.hit->sources.at(0).content == m.ref && read.hit->sources.at(0).state == m.ref,
                      "body or revision mismatch");
            });
        }
        cross_chat(events, *sink, memory);
        if (emit) witnesses("initial", events, *sink, memory);
        else if (!requests.empty() && !support_checks) compare_bm25(requests, events, *sink, memory);
        const auto status = [&](am::KnowledgeUnitId unit) {
            return memory.inspect(sink->history(), auth, unit).status;
        };
        check(status(original) == State::Current && status(alternative) == State::Current, "not current");
        const auto old = events[32].ref;
        change.measure([&] { correct(*sink, events[32]); });
        if (emit) witnesses("edited", events, *sink, memory);
        check(status(original) == State::Stale && status(alternative) == State::Current,
              "an independent support was lost or stale facts remained current");
        const auto historical = memory.inspect(sink->history(), auth, original, true);
        check(historical.status == State::Historical && historical.hit &&
              historical.hit->sources.at(0).content == old, "incorrect historical evidence");
        const am::ConversationStoreAccess foreign{am::ScopeId{"other"}, "other"};
        check(memory.inspect(sink->history(), foreign, alternative).status == State::Denied, "scope leak");
        change.measure([&] { remove_source(*sink, events[33]); });
        if (emit) witnesses("deleted", events, *sink, memory);
        check(status(alternative) == State::Stale && status(events[34].unit) == State::Current,
              "shared root not withdrawn locally");
    }
    {
        auto env = open_db(path);
        auto sink = am::open_mdbx_conversation_import_sink(env, profile);
        ex::MdbxConversationEpisodeMemory memory(env, "pm1_episodes");
        if (emit) witnesses("reopened", events, *sink, memory);
        for (auto unit : {original, alternative, events[32].unit, events[33].unit}) {
            const auto result = memory.inspect(sink->history(), auth, unit);
            check(result.status == State::Stale && !result.hit, "stale episode revived on reopen");
        }
        if (support_checks) {
            am::MdbxDerivedPublicationStoreOptions options;
            options.context = env;
            options.table_prefix = "pm1_episodes";
            am::MdbxDerivedPublicationStore store(options);
            check(matches(store, manifests) == 2, "lost historical publication marker");
            std::cout << "matching_stored_manifests=2 complete_current_supports=0\n";
        }
        cross_chat(events, *sink, memory);
    }

    ingest.report("import");
    publish.report("publish");
    inspect.report("reopen_inspect");
    std::cout << "correction_us=" << change.us[0] << " tombstone_us=" << change.us[1]
              << " changed_file_bytes=" << fs::file_size(path) << '\n';
}
} // namespace

int main(int argc, char** argv) try {
    check(argc >= 3 && argc <= 5, "usage: pm1_storage messages.tsv scratch_directory [queries.tsv [copies]]");
    auto messages = load(argv[1]);
    if (argc == 5) {
        const auto copies = std::string(argv[4]);
        check(copies == "1" || copies == "4" || copies == "16", "expected 1, 4 or 16 copies");
        const auto original = messages;
        for (int j = 1; j < std::stoi(copies); ++j) {
            for (std::size_t i = 1; i < original.size(); ++i) {
                auto m = original[i];
                m.id += 81 * j;
                m.chat += "-" + std::to_string(j);
                m.conversation.id = am::ConversationId{m.conversation.id.value() + 100ULL * j};
                m.day += 500 * j;
                m.seen += 500 * j;
                messages.push_back(m);
            }
        }
    }
    auto dir = fs::path(argv[2]) / ("pm1-" + std::to_string(Clock::now().time_since_epoch().count()));
    check(fs::create_directory(dir), "scratch directory already exists");
    if (argc == 4 && (std::string(argv[3]) == "--boundary" || std::string(argv[3]) == "--cached"))
        boundary(dir / "control.mdbx", messages[1], std::string(argv[3]) == "--cached");
    else
        run(dir / "control.mdbx", std::move(messages), argc >= 4 ? argv[3] : "");
    std::cout << "pm1: PASS\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "pm1: " << e.what() << '\n';
    return 1;
}
