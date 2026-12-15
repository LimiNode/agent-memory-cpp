#include <agent_memory/infrastructure/mdbx/MdbxConversationEpisodeMemory.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxConversationImportSink.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitTypedStore.hpp>
#include <agent_memory/domain/SearchProjection.hpp>
#include <mdbx_containers/common.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>

namespace allocation_probe {
thread_local bool enabled = false;
thread_local std::size_t largest = 0;
}

void* operator new(std::size_t size) {
    if(allocation_probe::enabled && size > allocation_probe::largest) allocation_probe::largest = size;
    if(auto* value = std::malloc(size ? size : 1)) return value;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* value) noexcept { std::free(value); }
void operator delete[](void* value) noexcept { std::free(value); }
void operator delete(void* value, std::size_t) noexcept { std::free(value); }
void operator delete[](void* value, std::size_t) noexcept { std::free(value); }

namespace {
namespace am = agent_memory;
namespace ex = am::experimental;
constexpr std::size_t kOversizedBytes = 512U * 1024U;
constexpr std::uint64_t kMapUpper = 64U * 1024U * 1024U;
constexpr std::uint64_t kMapGrowth = 1024U * 1024U;

void require(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

struct Scratch final {
    std::filesystem::path directory;
    Scratch() {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        for(unsigned i = 0; i != 64; ++i) {
            auto path = std::filesystem::temp_directory_path() /
                ("am-episode-copy-" + std::to_string(nonce) + "-" + std::to_string(i));
            if(std::filesystem::create_directory(path)) { directory = std::move(path); return; }
        }
        throw std::runtime_error("cannot create isolated destination-copy fixture");
    }
    ~Scratch() {
        std::error_code ignored;
        std::filesystem::remove(directory / "copy.mdbx", ignored);
        std::filesystem::remove(directory / "copy.mdbx-lck", ignored);
        std::filesystem::remove(directory, ignored);
    }
};

void field(std::string& out, std::string_view value) {
    out += std::to_string(value.size()) + ":";
    out.append(value.data(), value.size());
}
void number(std::string& out, std::uint64_t value, unsigned width) {
    for(unsigned i = width; i; --i) out.push_back(static_cast<char>(value >> (8 * (i - 1))));
}

struct Row final { std::string table; std::string key; bool numeric = false; };

std::string replace(const std::shared_ptr<am::MdbxStorageContext>& context,
    const Row& row, const std::string& replacement) {
    auto txn = context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    MDBX_dbi db = 0;
    require(mdbx_dbi_open(txn.handle(), row.table.c_str(), row.numeric ? MDBX_INTEGERKEY : MDBX_DB_DEFAULTS,
        &db) == MDBX_SUCCESS, "copy fixture table missing");
    MDBX_val key{}, value{};
    key.iov_base = const_cast<char*>(row.key.data());
    key.iov_len = row.key.size();
    require(mdbx_get(txn.handle(), db, &key, &value) == MDBX_SUCCESS, "copy fixture row missing");
    std::string original(static_cast<const char*>(value.iov_base), value.iov_len);
    value.iov_base = const_cast<char*>(replacement.data());
    value.iov_len = replacement.size();
    require(mdbx_put(txn.handle(), db, &key, &value, MDBX_UPSERT) == MDBX_SUCCESS, "copy fixture write failed");
    txn.commit();
    return original;
}

void check() {
    const Scratch scratch;
    mdbxc::Config config;
    config.pathname = (scratch.directory / "copy.mdbx").string();
    config.no_subdir = true;
    config.relative_to_exe = false;
    config.page_size = 4096;
    config.max_dbs = 32;
    config.size_upper = kMapUpper;
    config.growth_step = kMapGrowth;
    auto context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    const am::ConversationStoreAccess access{am::ScopeId{"copy-scope"}, "copy-policy"};
    const am::ConversationRef conversation{"copy-test", am::ConversationId{std::uint64_t{1}}};
    am::ConversationDurableProfileOptions profile{
        "copy-test", {16, 128, 8, 1024U * 1024U, 128, 1024U * 1024U}, kMapUpper, kMapGrowth};
    profile.other_profile_peak_dbis = 7;
    auto sink = am::create_mdbx_conversation_import_sink(context, profile);
    require(sink->create_conversation(access, conversation).status == am::ConversationWriteStatus::Applied,
        "copy fixture conversation failed");
    am::ConversationSourceObservation source;
    source.conversation = conversation;
    source.scope = access.scope;
    source.producer = "copy-fixture";
    source.source.identity = am::ConversationSourceIdentity::ExternalEvent;
    source.source.event = am::ExternalObjectRef{"fixture", "local", "copy", "message", std::nullopt,
        am::ExternalObjectKey{"one"}};
    source.source.revision = am::SourceRevisionId{"one"};
    source.source.adapter_recipe = "copy-fixture-v1";
    source.source.evidence = {am::ArtifactBindingId{"transcript"}, "one"};
    source.payload = am::ConversationSourceMessage{am::ConversationSourceMessageKind::Created, {"Orbit copy", {}}};
    const auto admitted = sink->import_observation(access, source);
    require(admitted.status == am::ConversationWriteStatus::Applied && admitted.ref, "copy fixture import failed");
    ex::MdbxConversationEpisodeMemory memory(context, "copy_memory");
    const auto unit = memory.publish(sink->history(), access, conversation, {admitted.ref->entry});
    am::MdbxKnowledgeUnitTypedStoreOptions typed_options;
    typed_options.context = context;
    typed_options.table_prefix = "copy_memory";
    am::MdbxKnowledgeUnitTypedStore typed(typed_options);
    const auto envelope = typed.find(unit);
    require(envelope.has_value(), "copy fixture typed unit missing");
    std::string projection;
    field(projection, access.scope.value());
    number(projection, unit.value(), 8);
    number(projection, static_cast<std::uint16_t>(am::ProjectionKind::Summary), 8);
    number(projection, 1, 8);
    std::string publication{"derived_publication:"};
    field(publication, "selected-conversation-episode.v1:" + std::to_string(unit.value()));
    const auto id = unit.value();
    const std::string numeric(reinterpret_cast<const char*>(&id), sizeof(id));
    std::string content, kind;
    field(content, am::to_string(envelope->kind));
    field(content, access.scope.value());
    content.append(reinterpret_cast<const char*>(envelope->content_hash.bytes.data()), envelope->content_hash.bytes.size());
    field(kind, access.scope.value());
    number(kind, static_cast<std::uint16_t>(envelope->kind), 2);
    number(kind, id, 8);
    const std::vector<Row> rows{
        {"copy_memory_unit_projections", projection},
        {"copy_memory_unit_projections", publication + 'b'},
        {"copy_memory_unit_projections", publication + 'm'},
        {"copy_memory_unit_projections", publication + 'a'},
        {"copy_memory_ku_typed_v1", numeric, true},
        {"copy_memory_ku_typed_v1_used", numeric, true},
        {"copy_memory_ku_typed_v1_meta", "@schema_version"},
        {"copy_memory_ku_typed_v1_content", content},
        {"copy_memory_ku_typed_v1_kind", kind}};
    const std::string oversized(kOversizedBytes, 'x');
    allocation_probe::largest = 0;
    allocation_probe::enabled = true;
    {
        const std::string witness(kOversizedBytes, '!');
        volatile char observed = witness.back();
        (void)observed;
    }
    allocation_probe::enabled = false;
    require(allocation_probe::largest >= kOversizedBytes, "owning-copy allocation probe is not active");
    for(const auto& row : rows) {
        const auto original = replace(context, row, oversized);
        allocation_probe::largest = 0;
        allocation_probe::enabled = true;
        ex::ConversationEpisodeSearchResult result;
        try { result = memory.search(sink->history(), access, {unit}, "orbit"); }
        catch(...) {
            allocation_probe::enabled = false;
            (void)replace(context, row, original);
            throw;
        }
        allocation_probe::enabled = false;
        const auto largest = allocation_probe::largest;
        (void)replace(context, row, original);
        require(largest < kOversizedBytes, "oversized destination copied before bounded validation");
        require(result.status == ex::EpisodeSearchStatus::Unavailable && result.hits.empty(),
            "oversized required destination evidence was not refused");
        const auto restored = memory.search(sink->history(), access, {unit}, "orbit");
        require(restored.status == ex::EpisodeSearchStatus::Complete && restored.hits.size() == 1,
            "destination copy control did not restore its exact original row");
    }
    std::cout << "all nine destination row families refused before oversized owning copy\n";
}
} // namespace

int main() try { check(); return 0; }
catch(const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
