#include <agent_memory/infrastructure/mdbx/MdbxConversationImportSink.hpp>
#include <mdbx_containers/common.hpp>
#include <mdbx_containers/common/Config.hpp>

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace am = agent_memory;

int main(int argc, char** argv) try {
    if(argc != 3 || (std::string_view{argv[1]} != "create" && std::string_view{argv[1]} != "verify")) {
        std::cerr << "usage: conversation_durable <create|verify> <environment-file>\n";
        return 2;
    }
    const bool create = std::string_view{argv[1]} == "create";
    if(!create && !std::filesystem::is_regular_file(argv[2]))
        throw std::invalid_argument("verify requires an existing environment file");

    // The host configures the environment; the Conversation adapter neither
    // creates the connection nor changes its geometry and durability flags.
    constexpr std::uint64_t map_upper = 64U * 1024U * 1024U;
    constexpr std::uint64_t map_growth = 1024U * 1024U;
    mdbxc::Config config;
    config.pathname = argv[2];
    config.no_subdir = true;
    config.max_dbs = am::kDefaultMdbxMaxDbs;
    config.size_upper = map_upper;
    config.growth_step = map_growth;
    const auto connection = mdbxc::Connection::create(config);
    auto context = am::MdbxStorageContext::attach(connection);
    const am::ConversationDurableProfileOptions profile{
        "public-example", {16, 128, 8, 1024U * 1024U, 128, 1024U * 1024U}, map_upper, map_growth};
    auto sink = create ? am::create_mdbx_conversation_import_sink(context, profile) :
        am::open_mdbx_conversation_import_sink(context, profile);

    // The host has authorized this scope and retained the source evidence.
    // History and continuations do not act as an authorization grant.
    const am::ConversationStoreAccess access{am::ScopeId{"example-scope"}, "host-policy-v1"};
    const am::ConversationRef conversation{"public-example", am::ConversationId{std::uint64_t{1}}};
    am::ConversationSourceObservation record;
    record.conversation = conversation;
    record.scope = access.scope;
    record.source.revision = am::SourceRevisionId{"retained-transcript@1"};
    record.source.adapter_recipe = "example-transcript-v1";
    record.source.evidence = {am::ArtifactBindingId{"retained-record@1"}, "records/0"};
    record.producer = "example-exporter-v1";
    record.payload = am::ConversationSourceMessage{
        am::ConversationSourceMessageKind::Snapshot, {std::string{"Prefer C++17."}, {}}};

    if(create && sink->create_conversation(access, conversation).status != am::ConversationWriteStatus::Applied)
        throw std::runtime_error("conversation creation was refused");
    const auto result = sink->import_observation(access, record);
    const auto expected = create ? am::ConversationWriteStatus::Applied : am::ConversationWriteStatus::NoChange;
    if(result.status != expected || !result.ref || result.ref->entry.value() != 1 ||
        result.ref->revision.value() != 1 || result.commit_generation != 2)
        throw std::runtime_error("admission or retained replay receipt differs");

    const auto& history = sink->history();
    const auto exact = history.read_exact(access, *result.ref);
    if(exact.status != am::ConversationReadStatus::Complete || exact.records.size() != 1)
        throw std::runtime_error("exact source history is unavailable");
    const auto current = history.read_current(access, conversation);
    if(current.status != am::ConversationReadStatus::Complete || current.messages.size() != 1 ||
        !current.messages.front().content || current.messages.front().content->text != "Prefer C++17.")
        throw std::runtime_error("bounded Current did not return the expected snapshot");

    std::cout << "public durable conversation " << argv[1] << ": PASS\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr << "public durable conversation: " << error.what() << '\n';
    return 1;
}
