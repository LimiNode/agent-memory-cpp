// Author and independently verify plain messages beyond the in-memory oracle.
// No raw inserts. This binary links the unmodified reader and writer.
#include "current_probe_support.hpp"

namespace {
am::EntryRef exact(Id id) {
    return {conversation(), am::EntryId{id}, am::EventRevision{Id{1}}};
}
std::string plain(Id id) {
    return "root-" + std::to_string(id) + std::string(64, 'x');
}
void create(const std::string& path, Id count) {
    require(!std::filesystem::exists(path) && !std::filesystem::exists(path + "-lck"), "fresh path required");
    Store store(path, true, true, 0, {true});
    auto& sink = *store.sink;
    require(sink.create_conversation(access(), conversation()).status == am::ConversationWriteStatus::Applied,
        "creation failed");
    for(Id id = 1; id <= count; ++id) {
        const auto result = sink.import_observation(access(), observation(id, plain(id)));
        require(result.status == am::ConversationWriteStatus::Applied && result.ref == exact(id) &&
            result.commit_generation == id + 1, "wrong admission");
    }
}
void verify(const std::string& path, Id count) {
    require(std::filesystem::is_regular_file(path), "missing fixture");
    Store store(path, false, true, 0, {true});
    const auto& sink = *store.sink;
    for(Id id = 1; id <= count; ++id) {
        const auto read = sink.read_exact(access(), exact(id));
        require(read.status == am::ConversationReadStatus::Complete && read.records.size() == 1,
            "missing or corrupt admission");
        const auto& row = read.records.front();
        am::ConversationEnvelope expected;
        expected.metadata.ref = exact(id);
        expected.metadata.scope = access().scope;
        expected.metadata.source = am::copy_conversation_source_binding(observation(id, plain(id)).source);
        expected.metadata.llm_role = am::ConversationLlmRole::User;
        expected.payload = am::ConversationPayload{am::ConversationMessageCreated{{plain(id), {}}}};
        require(!row.correction && row.commit_generation == id + 1 &&
            am::serialize_conversation_envelope(row.envelope) == am::serialize_conversation_envelope(expected),
            "canonical envelope differs from authored data");
    }
    const auto current = sink.read_current(access(), conversation(), limits(kPage, false));
    require(current.status == am::ConversationReadStatus::BudgetExhausted && current.messages.empty() &&
        current.commit_generation == count + 1 && current.visited_records == 4096 && current.continuation,
        "default budget changed");
}
} // namespace

int main(int argc, char** argv) try {
    require(argc == 4, "usage: large create|verify DB 65536|131072");
    const std::string action(argv[1]);
    const Id count = std::stoull(argv[3]);
    require(count == 65536 || count == 131072, "unsupported size");
    const auto start = Clock::now();
    if(action == "create") create(argv[2], count);
    else if(action == "verify") verify(argv[2], count);
    else throw std::invalid_argument("unknown mode");
    std::cout << "{\"mode\":\"" << action << "\",\"roots\":" << count
        << ",\"entry_quota\":131072,\"map_mib\":512,\"elapsed_ms\":" << elapsed(start) << "}\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr << "large fixture: " << e.what() << '\n';
    return 1;
}
