#include <agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.hpp>
#include <mdbx_containers/common.hpp>

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace am = agent_memory;
namespace cd = agent_memory::detail::conversation_durable;
namespace {
void require(bool condition, const char* message) { if(!condition) throw std::runtime_error(message); }
void checked(int code) { require(code == MDBX_SUCCESS, mdbx_strerror(code)); }
am::ByteBuffer snapshot(const std::shared_ptr<am::MdbxStorageContext>& context) {
    am::ByteBuffer result;
    auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    const auto append = [&](const MDBX_val& value) {
        for(unsigned i = 0; i < 8; ++i) result.push_back(static_cast<std::uint8_t>(value.iov_len >> (8U * i)));
        const auto* first = static_cast<const std::uint8_t*>(value.iov_base);
        if(value.iov_len) result.insert(result.end(), first, first + value.iov_len);
    };
    for(const auto* name : {"agent_memory_conversation_meta_v1", "agent_memory_conversation_events_v1",
        "agent_memory_conversation_sources_v1"}) {
        MDBX_dbi table{};
        checked(mdbx_dbi_open(txn.handle(), name, MDBX_DB_ACCEDE, &table));
        MDBX_cursor* cursor = nullptr;
        checked(mdbx_cursor_open(txn.handle(), table, &cursor));
        MDBX_val key{}, value{};
        int code = mdbx_cursor_get(cursor, &key, &value, MDBX_FIRST);
        while(code == MDBX_SUCCESS) {
            append(key); append(value);
            code = mdbx_cursor_get(cursor, &key, &value, MDBX_NEXT);
        }
        mdbx_cursor_close(cursor);
        require(code == MDBX_NOTFOUND, "snapshot cursor failed");
    }
    return result;
}
} // namespace
int main(int argc, char** argv) {
    try {
        require(argc == 3, "usage: profile-probe create|verify|refuse DB");
        const std::string mode = argv[1], path = argv[2];
        require(mode == "create" || std::filesystem::exists(path), "existing fixture required");
        require(mode != "create" || !std::filesystem::exists(path), "refuse to overwrite fixture");
        auto context = am::MdbxStorageContext::open(path, false, 96);
        MDBX_envinfo info{};
        checked(mdbx_env_info_ex(context->connection()->env_handle(), nullptr, &info, sizeof(info)));
        cd::DurableOptions options(context, "profile-probe", {4, 64, 16, 16U * 1024U * 1024U, 64,
            16U * 1024U * 1024U}, {info.mi_geo.upper, info.mi_geo.grow});
        options.allow_initialize = true;
        const am::ConversationStoreAccess access{am::ScopeId{"profile-probe-scope"}, "profile-probe-policy"};
        const am::ConversationRef conversation{"profile-probe", am::ConversationId{std::uint64_t{1}}};
        if(mode == "refuse") {
            const auto before = snapshot(context);
            bool is_refused = false;
            try { cd::MdbxConversationDurable sink(options); }
            catch(const cd::CodecError& error) { require(error.code() == cd::CodecCode::UnsupportedSchema,
                "wrong refusal classification"); is_refused = true; }
            require(is_refused && snapshot(context) == before, "incompatible open accepted or modified contents");
            const auto digest = cd::source_digest({before.data(), before.size()});
            std::cout << "refused-without-logical-mutation snapshot_bytes=" << before.size() << " sha256=";
            static constexpr char digits[] = "0123456789abcdef";
            for(auto byte : digest) std::cout << digits[byte >> 4] << digits[byte & 15];
            std::cout << '\n';
        } else {
            cd::MdbxConversationDurable sink(options);
            if(mode == "create") {
                require(sink.create_conversation(access, conversation).status == am::ConversationWriteStatus::Applied,
                    "create conversation failed");
                am::ConversationSourceObservation input;
                input.conversation = conversation; input.scope = access.scope; input.producer = "profile-probe-v1";
                input.source.identity = am::ConversationSourceIdentity::ExternalEvent;
                input.source.event = am::ExternalObjectRef{"fixture", "profile-probe", "run", "event", std::nullopt,
                    am::ExternalObjectKey{std::string("occurrence")}};
                input.source.revision = am::SourceRevisionId{"original@1"};
                input.source.adapter_recipe = "profile-probe-v1";
                input.source.evidence = {am::ArtifactBindingId{"authored-probe"}, "records/1"};
                input.payload = am::ConversationSourceMessage{am::ConversationSourceMessageKind::Created,
                    {std::string("immutable populated historical profile"), {}}};
                require(sink.import_observation(access, input).status == am::ConversationWriteStatus::Applied,
                    "populated import failed");
            }
            const auto history = sink.read_history(access, conversation);
            require(history.status == am::ConversationReadStatus::Complete && history.records.size() == 1 &&
                history.commit_generation == 2 && history.records[0].envelope.metadata.ref.entry.value() == 1,
                "populated history did not survive reopen/refusal");
            std::cout << mode << " profile=" << cd::kSchemaMarker << " records=1 generation=2\n";
        }
    } catch(const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
