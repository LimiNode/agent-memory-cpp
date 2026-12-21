// Separate lab control: no production changes and no direct MDBX operations.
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

void run(const fs::path& path, std::vector<Message> events, const fs::path& requests) {
    am::ConversationDurableProfileOptions profile{
        "pm1", {64, 256, 8, 1024U * 1024U, 256, 1024U * 1024U}, upper, growth};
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
        if (!requests.empty()) compare_bm25(requests, events, *sink, memory);
        const auto status = [&](am::KnowledgeUnitId unit) {
            return memory.inspect(sink->history(), auth, unit).status;
        };
        check(status(original) == State::Current && status(alternative) == State::Current, "not current");
        const auto old = events[32].ref;
        change.measure([&] { correct(*sink, events[32]); });
        check(status(original) == State::Stale && status(alternative) == State::Current,
              "an independent support was lost or stale facts remained current");
        const auto historical = memory.inspect(sink->history(), auth, original, true);
        check(historical.status == State::Historical && historical.hit &&
              historical.hit->sources.at(0).content == old, "incorrect historical evidence");
        const am::ConversationStoreAccess foreign{am::ScopeId{"other"}, "other"};
        check(memory.inspect(sink->history(), foreign, alternative).status == State::Denied, "scope leak");
        change.measure([&] { remove_source(*sink, events[33]); });
        check(status(alternative) == State::Stale && status(events[34].unit) == State::Current,
              "shared root not withdrawn locally");
    }
    {
        auto env = open_db(path);
        auto sink = am::open_mdbx_conversation_import_sink(env, profile);
        ex::MdbxConversationEpisodeMemory memory(env, "pm1_episodes");
        for (auto unit : {original, alternative, events[32].unit, events[33].unit}) {
            const auto result = memory.inspect(sink->history(), auth, unit);
            check(result.status == State::Stale && !result.hit, "stale episode revived on reopen");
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
    check(argc == 3 || argc == 4, "usage: pm1_storage messages.tsv scratch_directory [queries.tsv]");
    auto dir = fs::path(argv[2]) / ("pm1-" + std::to_string(Clock::now().time_since_epoch().count()));
    check(fs::create_directory(dir), "scratch directory already exists");
    run(dir / "control.mdbx", load(argv[1]), argc == 4 ? argv[3] : "");
    std::cout << "pm1: PASS\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "pm1: " << e.what() << '\n';
    return 1;
}
