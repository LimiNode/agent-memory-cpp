#include <agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/ingestion/ConversationSourceImporterInternal.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace am = agent_memory;
namespace cd = agent_memory::detail::conversation_durable;
namespace {
constexpr std::uint64_t kCount = 65537;
constexpr std::uint64_t kLastGeneration = kCount + 1;
constexpr std::size_t kPage = 32;
constexpr std::uint64_t kMiB = 1024 * 1024;
constexpr std::uint64_t kMapUpper = 256 * kMiB;
constexpr std::uint64_t kMapGrowth = 4 * kMiB;
constexpr std::uint64_t kChargeQuota = 128 * kMiB;
constexpr const char* kNamespace = "canonical-scale-v1";
constexpr const char* kMeta = "agent_memory_conversation_meta_v1";
constexpr const char* kEvents = "agent_memory_conversation_events_v1";
constexpr const char* kSources = "agent_memory_conversation_sources_v1";
constexpr const char* kFixture = "canonical-durable-65537-v1";
constexpr const char* kDatabase = "canonical-65537.mdbx";
constexpr const char* kFixtureMarker = "canonical-scale-fixture.marker";

void require(bool condition, const char* message) {
    if(!condition) throw std::runtime_error(message);
}

void checked(int result, const char* operation) {
    if(result != MDBX_SUCCESS) throw std::runtime_error(std::string(operation) + ": " + mdbx_strerror(result));
}

am::ConversationRef conversation() {
    return {kNamespace, am::ConversationId{std::uint64_t{1}}};
}

am::ConversationStoreAccess access() {
    return {am::ScopeId{"canonical-scale-scope"}, "canonical-scale-policy"};
}

am::EntryRef entry(std::uint64_t id) {
    return {conversation(), am::EntryId{id}, am::EventRevision{std::uint64_t{1}}};
}

cd::Quotas quotas() {
    return {1, kCount, 1, kChargeQuota, kCount, kChargeQuota};
}

std::string body(std::uint64_t id) {
    return "small admission " + std::to_string(id);
}

am::ConversationSourceObservation observation(std::uint64_t id) {
    am::ConversationSourceObservation result;
    result.conversation = conversation();
    result.scope = access().scope;
    result.source.identity = am::ConversationSourceIdentity::ExternalEvent;
    result.source.event.emplace(am::ExternalObjectRef{"fixture", kNamespace, "stream", "event",
        std::nullopt, am::ExternalObjectKey{std::to_string(id)}});
    result.source.revision = am::SourceRevisionId{"fixture-original"};
    result.source.adapter_recipe = kFixture;
    result.source.evidence = {am::ArtifactBindingId{"scale-source"}, "rows/" + std::to_string(id)};
    result.producer = "authored-scale-stream";
    result.llm_role = am::ConversationLlmRole::User;
    result.payload = am::ConversationSourceMessage{am::ConversationSourceMessageKind::Created, {body(id), {}}};
    return result;
}

// Independently construct each expected envelope, not through the durable
// importer or its normalization helper. Wire-codec golden controls are separate.
am::ConversationEnvelope expected_envelope(std::uint64_t id, const am::ConversationSourceObservation& input) {
    am::ConversationEnvelope result;
    result.metadata.ref = entry(id);
    result.metadata.scope = access().scope;
    result.metadata.source = am::copy_conversation_source_binding(input.source);
    result.metadata.llm_role = am::ConversationLlmRole::User;
    result.payload = am::ConversationPayload{am::ConversationMessageCreated{{body(id), {}}}};
    return result;
}

std::shared_ptr<am::MdbxStorageContext> open_context(const std::filesystem::path& path) {
    mdbxc::Config config;
    config.pathname = path.string();
    config.relative_to_exe = false;
    config.no_subdir = true;
    config.max_dbs = 96;
    config.size_lower = config.size_now = static_cast<std::int64_t>(kMiB);
    config.size_upper = static_cast<std::int64_t>(kMapUpper);
    config.growth_step = static_cast<std::int64_t>(kMapGrowth);
    config.shrink_threshold = 0;
    config.sync_durable = true;
    config.writemap_mode = false;
    auto context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    auto* env = context->connection()->env_handle();
    unsigned flags = 0;
    checked(mdbx_env_get_flags(env, &flags), "MDBX environment flags");
    require(!(flags & (MDBX_NOMETASYNC | MDBX_SAFE_NOSYNC | MDBX_UTTERLY_NOSYNC | MDBX_WRITEMAP)),
        "requires synchronous non-WRITEMAP environment");
    return context;
}

cd::DurableOptions options(const std::shared_ptr<am::MdbxStorageContext>& context, bool initialize) {
    MDBX_envinfo info{};
    checked(mdbx_env_info_ex(context->connection()->env_handle(), nullptr, &info, sizeof(info)), "MDBX map geometry");
    require(info.mi_geo.upper == kMapUpper && info.mi_geo.grow == kMapGrowth, "fixture map geometry differs");
    cd::DurableOptions result(context, kNamespace, quotas(), {info.mi_geo.upper, info.mi_geo.grow});
    result.allow_initialize = initialize;
    require(result.max_current_cache_bytes == 0, "fixture must use the default uncached fold");
    return result;
}

am::ByteView bytes(const am::ByteBuffer& value) {
    return {value.data(), value.size()};
}

am::ByteView read(MDBX_txn* txn, MDBX_dbi dbi, const am::ByteBuffer& key) {
    MDBX_val input{const_cast<std::uint8_t*>(key.data()), key.size()}, output{};
    checked(mdbx_get(txn, dbi, &input, &output), "expected fixture row missing");
    return {static_cast<const std::uint8_t*>(output.iov_base), output.iov_len};
}

MDBX_dbi table(MDBX_txn* txn, const char* name, std::uint64_t expected_rows) {
    MDBX_dbi dbi{};
    checked(mdbx_dbi_open(txn, name, MDBX_DB_DEFAULTS, &dbi), "open fixture table");
    MDBX_stat stat{};
    checked(mdbx_dbi_stat(txn, dbi, &stat, sizeof(stat)), "fixture table count");
    require(stat.ms_entries == expected_rows, "unexpected missing or additional rows");
    return dbi;
}

am::ByteView read_body(MDBX_txn* txn, MDBX_dbi dbi, const cd::Profile& profile,
    cd::TableKind kind, const am::ByteBuffer& key) {
    return cd::unwrap_value(profile, kind, bytes(key), read(txn, dbi, key));
}

class Cursor final {
public:
    Cursor(MDBX_txn* txn, MDBX_dbi dbi) {
        checked(mdbx_cursor_open(txn, dbi, &m_handle), "open fixture fingerprint cursor");
    }
    ~Cursor() { mdbx_cursor_close(m_handle); }
    Cursor(const Cursor&) = delete;
    Cursor& operator=(const Cursor&) = delete;
    MDBX_cursor* handle() const { return m_handle; }
private:
    MDBX_cursor* m_handle = nullptr;
};

std::string hex(const cd::Digest& digest) {
    std::string result;
    constexpr char digits[] = "0123456789abcdef";
    for(auto byte : digest) {
        result.push_back(digits[byte >> 4]);
        result.push_back(digits[byte & 15]);
    }
    return result;
}

cd::Digest fingerprint(const am::MdbxStorageContext& context) {
    auto txn = context.connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    am::Sha256Accumulator hash;
    const auto charge = [&](const MDBX_val& value) {
        char size[8];
        for(unsigned i = 0; i < 8; ++i) size[i] = static_cast<char>(
            (static_cast<std::uint64_t>(value.iov_len) >> (56U - 8U * i)) & 255U);
        hash.update({size, sizeof(size)});
        if(value.iov_len) hash.update({static_cast<const char*>(value.iov_base), value.iov_len});
    };
    const std::pair<const char*, std::uint64_t> tables[]{
        {kMeta, 2}, {kEvents, kCount + kLastGeneration}, {kSources, kCount}};
    for(const auto& item : tables) {
        const auto dbi = table(txn.handle(), item.first, item.second);
        hash.update(item.first);
        Cursor cursor(txn.handle(), dbi);
        MDBX_val key{}, value{};
        int rc = mdbx_cursor_get(cursor.handle(), &key, &value, MDBX_FIRST);
        for(; rc == MDBX_SUCCESS; rc = mdbx_cursor_get(cursor.handle(), &key, &value, MDBX_NEXT)) {
            charge(key);
            charge(value);
        }
        require(rc == MDBX_NOTFOUND, "fingerprint cursor did not reach end");
    }
    return hash.finish();
}

void check_ledger(const cd::GenerationRow& row, std::uint64_t id) {
    require(row.conversation == conversation(), "generation record conversation mismatch");
    if(!id) require(row.kind == cd::GenerationKind::Create && !row.entry, "generation 1 create mismatch");
    else {
        const auto expected = entry(id);
        require(row.kind == cd::GenerationKind::Import && row.entry &&
            row.entry->first == expected.entry && row.entry->second == expected.revision,
            "generation record does not bind exact imported revision");
    }
}

void verify_allocations(const am::MdbxStorageContext& context) {
    auto transaction = context.connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    auto* txn = transaction.handle();
    static_cast<void>(table(txn, nullptr, 3));
    const auto metadata = table(txn, kMeta, 2);
    const auto events = table(txn, kEvents, kCount + kLastGeneration);
    const auto sources = table(txn, kSources, kCount);
    const auto profile = cd::decode_profile_value(read(txn, metadata, cd::encode_profile_key()));
    require(profile.allocation_namespace == kNamespace && profile.generation == kLastGeneration &&
        profile.conversation_count == 1 && profile.entry_count == kCount && profile.mapping_count == kCount &&
        profile.revision_count == kCount && profile.quotas.conversations == 1 && profile.quotas.entries == kCount &&
        profile.quotas.mapping_rows == kCount && profile.quotas.revisions_per_entry == 1 &&
        profile.quotas.canonical_bytes == kChargeQuota && profile.quotas.mapping_bytes == kChargeQuota,
        "profile marker, quota, generation or counters mismatch");
    const auto stream = cd::decode_conversation_row(read_body(txn, metadata, profile, cd::TableKind::Metadata,
        cd::encode_conversation_key(conversation().id)));
    require(stream.scope == access().scope && stream.created_generation == 1 && stream.next_entry == kCount + 1,
        "conversation allocator counter or creation frontier mismatch");
    check_ledger(cd::decode_generation_row(read_body(txn, events, profile, cd::TableKind::Events,
        cd::encode_generation_key(1))), 0);
    std::uint64_t canonical_charge = stream.scope.value().size();
    std::uint64_t mapping_charge = 0;
    for(std::uint64_t id = 1; id <= kCount; ++id) {
        try {
            const auto expect_ref = entry(id);
            const auto input = observation(id);
            const auto expected_frame = am::serialize_conversation_envelope(expected_envelope(id, input));
            const auto row = cd::decode_revision_row_view(read_body(txn, events, profile, cd::TableKind::Events,
                cd::encode_revision_key({expect_ref.conversation.id, expect_ref.entry, expect_ref.revision})));
            require(row.generation == id + 1 && !row.receipt && row.frame.size == expected_frame.size() &&
                std::equal(expected_frame.begin(), expected_frame.end(), row.frame.data),
                "canonical revision/ref/frame mismatch");
            canonical_charge += expected_frame.size();
            check_ledger(cd::decode_generation_row(read_body(txn, events, profile, cd::TableKind::Events,
                cd::encode_generation_key(id + 1))), id);

            const auto logical_key = cd::encode_logical_source_key(input.source);
            const auto physical_key = cd::encode_source_key({expect_ref.conversation.id, cd::source_digest(bytes(logical_key)), 0});
            const auto mapped = cd::decode_source_row(read_body(txn, sources, profile, cd::TableKind::Sources, physical_key));
            require(mapped.key == logical_key && mapped.ref == expect_ref && mapped.generation == id + 1 &&
                mapped.witness == cd::encode_witness(input) &&
                am::detail::same_witness(cd::decode_witness(bytes(mapped.witness)), input),
                "source row/witness does not bind the exact original admission");
            const auto preflight = am::detail::preflight_observation(input, profile.descriptor.codec.fields,
                profile.descriptor.max_observation_bytes);
            require(preflight.status == am::ConversationWriteStatus::Applied, "fixture preflight charge refused");
            mapping_charge += preflight.bytes + am::detail::source_key(input.source).charge() + 32 +
                expect_ref.conversation.allocation_namespace.size();
        } catch(const std::exception& error) {
            throw std::runtime_error("entry " + std::to_string(id) + ": " + error.what());
        }
    }
    require(canonical_charge == profile.canonical_charge && mapping_charge == profile.mapping_charge,
        "canonical/mapping charge counters mismatch");
}

void seed(cd::MdbxConversationDurable& store) {
    const auto created = store.create_conversation(access(), conversation());
    require(created.status == am::ConversationWriteStatus::Applied && !created.ref &&
        created.commit_generation == 1, "conversation did not allocate generation 1");
    for(std::uint64_t id = 1; id <= kCount; ++id) {
        const auto admitted = store.import_observation(access(), observation(id));
        if(admitted.status != am::ConversationWriteStatus::Applied || admitted.ref != entry(id) ||
            admitted.commit_generation != id + 1)
            throw std::runtime_error("sequential durable admission failed at entry " + std::to_string(id));
    }
    std::cout << "{\"mode\":\"seed\",\"admissions\":" << kCount << ",\"generation\":" << kLastGeneration
        << ",\"explicit_entry_quota\":" << kCount << ",\"explicit_mapping_quota\":" << kCount
        << ",\"map_upper_bytes\":" << kMapUpper << ",\"map_growth_bytes\":" << kMapGrowth
        << ",\"charge_quota_each_bytes\":" << kChargeQuota << ",\"sync_durable\":true,\"passed\":true}\n";
}

void verify(cd::MdbxConversationDurable& store, const am::MdbxStorageContext& context) {
    verify_allocations(context);
    const auto before = fingerprint(context);
    for(std::uint64_t id : {std::uint64_t{1}, kCount / 2, kCount}) {
        const auto replay = store.import_observation(access(), observation(id));
        require(replay.status == am::ConversationWriteStatus::NoChange && replay.ref == entry(id) &&
            replay.commit_generation == id + 1, "replay at quota changed original admission receipt");
    }
    auto different = observation(kCount);
    different.producer = "conflicting-source-witness";
    const auto conflict = store.import_observation(access(), different);
    require(conflict.status == am::ConversationWriteStatus::Conflict && !conflict.ref &&
        !conflict.commit_generation, "quota hid source conflict or leaked an allocation");
    const auto refused = store.import_observation(access(), observation(kCount + 1));
    require(refused.status == am::ConversationWriteStatus::ResourceLimit && !refused.ref &&
        !refused.commit_generation && fingerprint(context) == before,
        "quota refusal, conflict, or replay changed retained DBI rows");

    const auto current = store.read_current(access(), conversation());
    require(current.status == am::ConversationReadStatus::BudgetExhausted && current.messages.empty() &&
        current.records.empty() && current.commit_generation == kLastGeneration && current.visited_records <=
        am::ConversationReadLimits{}.max_visited_records, "default-budget Current did not refuse incomplete input");
    auto limits = am::ConversationReadLimits{};
    limits.max_items = 1;
    const auto pin = store.read_current_at(access(), conversation(), limits, 3);
    require(pin.status == am::ConversationReadStatus::Partial && pin.commit_generation == 3 &&
        pin.messages.size() == 1 && pin.messages[0].origin == entry(1) && pin.messages[0].state == entry(1) &&
        pin.messages[0].content_ref == entry(1) && pin.messages[0].content && pin.messages[0].content->text == body(1),
        "small historical Current did not retain the exact frontier");
    std::cout << "{\"mode\":\"verify\",\"generation\":" << kLastGeneration << ",\"next_entry\":" << kCount + 1
        << ",\"revisions_checked\":" << kCount << ",\"mappings_checked\":" << kCount << ",\"ledger_rows_checked\":"
        << kLastGeneration << ",\"dbis\":3,\"logical_sha256\":\"" << hex(before)
        << "\",\"quota_replays\":3,\"conflict_precedes_quota\":true,\"over_quota_refused\":true"
        << ",\"logical_rows_unchanged\":true,\"default_current\":\"BudgetExhausted\""
        << ",\"default_current_visited_records\":" << current.visited_records
        << ",\"default_current_decoded_bytes\":" << current.decoded_bytes
        << ",\"historical_current_pinned\":true,\"passed\":true}\n";
}

void verify_page(const cd::MdbxConversationDurable& store, const std::string& mode) {
    const std::uint64_t start = mode == "first" ? 1 : (mode == "middle" ? kCount / 2 + 1 : kCount + 1 - kPage);
    am::ConversationReadLimits limits;
    limits.max_items = kPage;
    const auto result = start == 1 ? store.read_history(access(), conversation(), limits) :
        store.read_history_at(access(), conversation(), limits, kLastGeneration, start - 1, 1);
    const bool is_complete = mode == "last";
    require(result.status == (is_complete ? am::ConversationReadStatus::Complete : am::ConversationReadStatus::Partial) &&
        result.continuation.has_value() != is_complete && result.records.size() == kPage &&
        result.commit_generation == kLastGeneration, "fresh history page did not preserve bounds and frontier");
    for(std::size_t i = 0; i < result.records.size(); ++i) {
        const auto id = start + i;
        const auto& row = result.records[i];
        require(row.envelope.metadata.ref == entry(id) && row.commit_generation == id + 1 && !row.correction &&
            am::serialize_conversation_envelope(row.envelope) ==
                am::serialize_conversation_envelope(expected_envelope(id, observation(id))),
            "fresh history page skipped or substituted an exact revision");
    }
    std::cout << "{\"mode\":\"" << mode << "\",\"first_entry\":" << start << ",\"last_entry\":" << start + kPage - 1
        << ",\"generation\":" << kLastGeneration << ",\"items\":" << kPage << ",\"status\":\""
        << (is_complete ? "Complete" : "Partial") << "\",\"passed\":true}\n";
}

void require_isolated_fixture(const std::filesystem::path& path, bool initialize) {
    // The runner creates a new dedicated directory and publishes this marker
    // before spawning the first child. A raw arbitrary database argument is
    // not an authorized initialization or reopen target.
    require(path.is_absolute() && path.filename() == kDatabase && path.parent_path() ==
        std::filesystem::canonical(path.parent_path()), "fixture requires the runner's resolved destination");
    const auto marker = path.parent_path() / kFixtureMarker;
    require(std::filesystem::is_regular_file(std::filesystem::symlink_status(marker)) &&
        std::filesystem::file_size(marker) == std::char_traits<char>::length(kFixture) + 1,
        "missing fixture ownership marker");
    std::ifstream input(marker, std::ios::binary);
    std::string line;
    require(static_cast<bool>(std::getline(input, line)) && line == kFixture, "invalid fixture ownership marker");
    const auto status = std::filesystem::symlink_status(path);
    const auto lock = std::filesystem::symlink_status(path.string() + "-lck");
    const bool has_no_lock = lock.type() == std::filesystem::file_type::not_found;
    if(initialize) require(status.type() == std::filesystem::file_type::not_found && has_no_lock,
        "seed requires a fresh fixture path");
    else require(std::filesystem::is_regular_file(status) && (has_no_lock || std::filesystem::is_regular_file(lock)),
        "fixture path does not exist or contains a non-regular file");
}
} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 3, "usage: conversation-canonical-scale seed|verify|first|middle|last DB");
        const std::string mode = argv[1];
        const std::filesystem::path path(argv[2]);
        const bool initialize = mode == "seed";
        require(initialize || mode == "verify" || mode == "first" || mode == "middle" || mode == "last",
            "unknown fixture command");
        require_isolated_fixture(path, initialize);
        auto context = open_context(path);
        cd::MdbxConversationDurable store(options(context, initialize));
        if(initialize) seed(store);
        else if(mode == "verify") verify(store, *context);
        else verify_page(store, mode);
        return 0;
    } catch(const std::exception& error) {
        std::cerr << "conversation-canonical-scale: " << error.what() << '\n';
        return 1;
    }
}
