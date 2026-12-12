#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxArtifactCatalog.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxConversationImportSink.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitTypedStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxRecoveryArtifactHolds.hpp>

#include <mdbx_containers/common.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
namespace am = agent_memory;
namespace ex = am::experimental;

constexpr std::int64_t kConversationDbis = 3;
constexpr std::int64_t kRecordDbis = 3;
constexpr std::int64_t kCatalogDbis = 6;
constexpr std::int64_t kHoldDbis = 1;
constexpr std::int64_t kKnowledgeDbis = 5;
constexpr auto kOccupied = kConversationDbis + kRecordDbis + kCatalogDbis + kHoldDbis + kKnowledgeDbis;
constexpr auto kMaximum = kOccupied + 16;
constexpr std::uint64_t kMapUpper = 64U * 1024U * 1024U;
constexpr std::uint64_t kMapGrowth = 1024U * 1024U;
const am::ScopeId kScope{"cohabitation-tenant"};
const am::ConversationStoreAccess kAccess{kScope, "fixture-host-policy"};
const am::ConversationRef kConversation{"conv-fixture", am::ConversationId{std::uint64_t{1}}};
const am::RecordStreamId kStream{kScope, "runtime-owner/workflow"};
const am::RecordStreamId kGuard{kScope, "runtime-owner/authority"};
const am::RecordBatchId kBatch{kScope, "runtime-admission-1"};
const am::RecordRef kRecord{kStream, 1};
const am::ByteBuffer kRecordBytes{0, 0x80, 0xff};
const am::ArtifactBindingId kBinding{"fixture-binding@1"};
const am::RecoveryArtifactHoldRef kHold{kBinding, "workflow-a", "required-evidence-1"};

void expect(bool condition, const char* message) {
    if(!condition) throw std::runtime_error(message);
}

void check(int code) { expect(code == MDBX_SUCCESS, mdbx_strerror(code)); }

struct TempTree final {
    TempTree() {
        const auto parent = std::filesystem::absolute(std::filesystem::temp_directory_path());
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = parent / ("am-storage-cohabitation-" + std::to_string(stamp));
        if(!std::filesystem::create_directory(root)) throw std::runtime_error("test directory exists");
        std::ofstream owner(root / ".owner");
        if(!owner) throw std::runtime_error("cannot create test directory owner marker");
    }
    ~TempTree() {
        std::error_code error;
        if(std::filesystem::is_regular_file(std::filesystem::symlink_status(root / ".owner", error)))
            std::filesystem::remove_all(root, error);
    }
    std::filesystem::path root;
};

std::string copy(const MDBX_val& value) {
    return {static_cast<const char*>(value.iov_base), value.iov_len};
}

using Rows = std::vector<std::pair<std::string, std::string>>;
Rows read_rows(MDBX_txn* tx, MDBX_dbi dbi) {
    MDBX_cursor* opened = nullptr;
    check(mdbx_cursor_open(tx, dbi, &opened));
    std::unique_ptr<MDBX_cursor, decltype(&mdbx_cursor_close)> cursor(opened, &mdbx_cursor_close);
    Rows rows;
    MDBX_val key{}, value{};
    auto status = mdbx_cursor_get(cursor.get(), &key, &value, MDBX_FIRST);
    while(status == MDBX_SUCCESS) {
        rows.emplace_back(copy(key), copy(value));
        status = mdbx_cursor_get(cursor.get(), &key, &value, MDBX_NEXT);
    }
    if(status != MDBX_NOTFOUND) check(status);
    return rows;
}

using Inventory = std::vector<std::pair<std::string, Rows>>;
Inventory inventory(const std::shared_ptr<mdbxc::Connection>& connection) {
    auto txn = connection->transaction(mdbxc::TransactionMode::READ_ONLY);
    MDBX_dbi main = 0;
    check(mdbx_dbi_open(txn.handle(), nullptr, MDBX_DB_DEFAULTS, &main));
    Inventory result;
    for(const auto& entry : read_rows(txn.handle(), main)) {
        MDBX_dbi named = 0;
        check(mdbx_dbi_open(txn.handle(), entry.first.c_str(), MDBX_DB_ACCEDE, &named));
        result.emplace_back(entry.first, read_rows(txn.handle(), named));
    }
    return result;
}

am::ConversationDurableProfileOptions conversation_options() {
    am::ConversationDurableProfileOptions options{
        "conv-fixture", {16, 128, 8, 1024U * 1024U, 128, 1024U * 1024U}, kMapUpper, kMapGrowth};
    options.table_prefix = "conv";
    options.other_profile_peak_dbis = kOccupied - kConversationDbis;
    return options;
}

ex::MdbxDurableRecordOptions record_options(std::shared_ptr<am::MdbxStorageContext> context) {
    ex::MdbxDurableRecordOptions options;
    options.context = std::move(context);
    options.table_prefix = "runtime";
    options.identity = {{"test", "local", "cohabitation", "runtime-profile", {}, {std::uint64_t{1}}}, {1}};
    options.limits.scope = kScope;
    options.companion_peak_dbis = kOccupied - kRecordDbis;
    return options;
}

am::RecoveryArtifactHoldOptions hold_options() {
    am::RecoveryArtifactHoldOptions options;
    options.logical_catalog = {"test", "local", "cohabitation", "catalog", {}, {std::uint64_t{1}}};
    options.catalog_incarnation.back() = 1;
    return options;
}

am::ConversationSourceObservation conversation_observation() {
    am::ConversationSourceObservation value;
    value.conversation = kConversation;
    value.scope = kScope;
    value.source.revision = am::SourceRevisionId{"source@1"};
    value.source.adapter_recipe = "cohabitation-transcript-v1";
    value.source.evidence = {kBinding, "events/0"};
    value.producer = "cohabitation-fixture";
    value.payload = am::ConversationSourceMessage{am::ConversationSourceMessageKind::Snapshot,
                                                 {std::string{"Persist C++17 memory."}, {}}};
    return value;
}

am::ArtifactCatalogIngestRequest artifact_request() {
    am::ArtifactCatalogIngestRequest value;
    value.source_revision_id = am::SourceRevisionId("source@1");
    value.binding_id = kBinding;
    value.role = "recovery";
    value.retention = am::ArtifactRetentionClass::SourceOriginal;
    value.body = std::string("a\0\xff", 3);
    return value;
}

am::KnowledgeUnitCreateRequest knowledge_request() {
    am::KnowledgeUnitCreateRequest value;
    value.kind = am::KnowledgeUnitKind::Chunk;
    value.scope_id = kScope;
    value.primary_text = "Revision-bound co-resident knowledge";
    value.display_text = value.primary_text;
    value.created_at_ms = 1;
    value.observed_at_ms = 1;
    am::SourceRefSummary source;
    source.resource_id = am::ResourceId{"fixture:knowledge-source"};
    am::ResourceBodyDigest body;
    body.bytes = am::sha256("independent knowledge source");
    source.resource_revision = am::ResourceRevisionRef{source.resource_id, 1, body};
    source.uri = "urn:fixture:cohabitation";
    source.preview = value.primary_text;
    source.quote_hash = am::compute_quote_hash(source.preview);
    source.excerpt = am::TextRange{0, source.preview.size()};
    source.confidence = 1.0;
    value.sources.push_back(std::move(source));
    return value;
}

void check_refusals(const std::shared_ptr<am::MdbxStorageContext>& context,
                    am::MdbxArtifactCatalog& catalog) {
    const auto connection = context->connection();
    const auto before = inventory(connection);
    auto conversation = conversation_options();
    ++conversation.quotas.entries;
    bool wrong_conv = false;
    try { auto refused = am::open_mdbx_conversation_import_sink(context, conversation); }
    catch(const am::ConversationDurableProfileError& error) {
        wrong_conv = error.code() == am::ConversationDurableProfileFailure::Incompatible;
    }
    expect(wrong_conv, "Conversation opened with wrong persisted limits");
    auto record = record_options(context);
    record.identity.incarnation.back() = 2;
    bool wrong_record = false;
    try { ex::MdbxDurableRecordStore refused(record, ex::RecordProfileOpenMode::ExistingOnly); }
    catch(const ex::RecordProfileError& error) { wrong_record = error.code() == ex::RecordProfileRefusal::Incompatible; }
    expect(wrong_record, "runtime opened with foreign identity");
    auto options = hold_options();
    options.catalog_incarnation.back() = 2;
    bool wrong_hold = false;
    try { am::MdbxRecoveryArtifactHolds refused(catalog, options, am::RecoveryHoldOpenMode::ExistingOnly); }
    catch(const std::runtime_error&) { wrong_hold = true; }
    expect(wrong_hold, "hold overlay opened with foreign catalog identity");
    expect(inventory(connection) == before, "a refused profile open mutated co-resident rows");
}

void run(const std::filesystem::path& root, bool create) {
    mdbxc::Config config;
    config.pathname = (root / "cohabitation.mdbx").string();
    config.no_subdir = true;
    config.relative_to_exe = false;
    config.page_size = 4096;
    config.max_dbs = kMaximum;
    config.size_upper = kMapUpper;
    config.growth_step = kMapGrowth;
    const auto connection = mdbxc::Connection::create(config);
    auto context = am::MdbxStorageContext::attach(connection);
    const auto key_limit = mdbx_env_get_maxkeysize_ex(connection->env_handle(), MDBX_DB_DEFAULTS);
    MDBX_dbi maximum = 0;
    check(mdbx_env_get_maxdbs(connection->env_handle(), &maximum));
    expect(maximum == kMaximum && key_limit >= 775, "host changed DBI or key geometry");
    am::MdbxArtifactCatalogOptions catalog_options;
    catalog_options.context = context;
    catalog_options.table_prefix = "raw";
    catalog_options.raw_cas_root = root / "cas";
    am::MdbxArtifactCatalog catalog(catalog_options);
    am::MdbxRecoveryArtifactHolds holds(catalog, hold_options(),
        create ? am::RecoveryHoldOpenMode::CreateOnly : am::RecoveryHoldOpenMode::ExistingOnly);
    am::MdbxKnowledgeUnitTypedStoreOptions knowledge_options;
    knowledge_options.context = context;
    knowledge_options.table_prefix = "knowledge";
    am::MdbxKnowledgeUnitTypedStore knowledge(knowledge_options);
    auto conversation = create ? am::create_mdbx_conversation_import_sink(context, conversation_options()) :
                                 am::open_mdbx_conversation_import_sink(context, conversation_options());
    const auto record_profile = record_options(context);
    ex::MdbxDurableRecordStore runtime(record_profile, create ? ex::RecordProfileOpenMode::CreateOnly :
                                                               ex::RecordProfileOpenMode::ExistingOnly);
    std::cout << "key limit=" << key_limit << ", DBIs=" << inventory(connection).size()
              << ", slots=" << maximum << "\n";
    expect(inventory(connection).size() == kOccupied, "incorrect co-resident named DBI inventory");
    const auto artifact = artifact_request();
    const am::BlobDigest artifact_digest{am::BlobDigestAlgorithm::Sha256, am::sha256(artifact.body)};

    if(create) {
        std::promise<void> start;
        const auto gate = start.get_future().share();
        std::vector<std::future<void>> writers;
        writers.reserve(4);
        const auto launch = [&](auto write) {
            try {
                writers.emplace_back(std::async(std::launch::async,
                    [gate, write = std::move(write)] { gate.wait(); write(); }));
            } catch(...) {
                // A failed launch must also release previously launched workers.
                start.set_value();
                throw;
            }
        };
        launch([&] {
            expect(conversation->create_conversation(kAccess, kConversation).status == am::ConversationWriteStatus::Applied,
                   "co-resident Conversation create failed");
        });
        launch([&] {
            const auto payload = am::digest_record_payload({"cohabitation-checkpoint", 1},
                {kRecordBytes.data(), kRecordBytes.size()});
            expect(runtime.append_batch({kBatch, {{kStream, 1, {}}, {kGuard, 1, {}}},
                {{kRecord, payload, kRecordBytes, {}}}}) == am::RecordMutationStatus::Committed,
                "co-resident Runtime append failed");
        });
        launch([&] {
            expect(holds.reserve(kHold, artifact.source_revision_id, artifact_digest, artifact.body.size()).status ==
                       am::RecoveryHoldStatus::Ok, "co-resident reservation failed");
            expect(catalog.ingest(artifact).status == am::ArtifactCatalogStatus::Ok, "co-resident catalog ingest failed");
            expect(holds.finalize(kHold, artifact.body.size()).status == am::RecoveryHoldStatus::Ok,
                   "co-resident hold verification failed");
        });
        launch([&] {
            expect(!knowledge.create_or_get_unit(knowledge_request()).id.empty(), "co-resident Knowledge create failed");
        });
        start.set_value();
        for(auto& writer : writers) writer.get();
    }

    const auto observation = conversation->import_observation(kAccess, conversation_observation());
    expect(observation.status == (create ? am::ConversationWriteStatus::Applied : am::ConversationWriteStatus::NoChange) &&
           observation.ref, "co-resident Conversation replay failed");
    const auto history = conversation->history().read_exact(kAccess, *observation.ref);
    expect(history.status == am::ConversationReadStatus::Complete && history.records.size() == 1,
           "co-resident exact Conversation history unavailable");
    const auto frontier = runtime.resolve_frontier({record_profile.identity, kBatch, 1});
    expect(frontier.frontier.has_value(), "co-resident runtime historical anchor unavailable");
    const auto stored = runtime.read_qualified({record_profile.identity, kRecord}, {}, &*frontier.frontier);
    expect(stored.record && stored.record->envelope.canonical_payload == kRecordBytes,
           "co-resident runtime bytes differed");
    const auto recovered = runtime.recover_journal({record_profile.identity, {kStream, kGuard}, 1, 1, 64, 65536});
    expect(recovered.status == am::RecordRecoveryStatus::Complete && recovered.evidence &&
           recovered.evidence->committed_records == 1 && recovered.evidence->committed_batches == 1 &&
           recovered.evidence->anchor && recovered.evidence->anchor->batch == kBatch &&
           recovered.evidence->anchor->publication_ordinal == 1 &&
           recovered.evidence->stream_heads.size() == 2 &&
           recovered.evidence->stream_heads[0].stream == kStream &&
           recovered.evidence->stream_heads[0].next_sequence == 2 &&
           recovered.evidence->stream_heads[1].stream == kGuard &&
           recovered.evidence->stream_heads[1].next_sequence == 1,
           "co-resident Verified Recovery did not close the journal and guard-only head");
    const auto retained = catalog.read_body(kBinding);
    expect(retained.status == am::ArtifactCatalogStatus::Ok && retained.bytes == artifact.body,
           "co-resident Raw CAS bytes differed");
    const auto held = holds.read(kHold);
    expect(held.hold && held.hold->state == am::RecoveryHoldState::Active,
           "co-resident recovery hold did not survive reopen");
    const auto ids = knowledge.scan_by_scope(kScope);
    expect(ids.size() == 1, "co-resident Knowledge population changed");
    const auto unit = knowledge.find(ids.front());
    expect(unit && unit->primary_text == knowledge_request().primary_text,
           "co-resident Knowledge content differed");
    check_refusals(context, catalog);
    auto wrong_access = kAccess;
    wrong_access.scope = am::ScopeId{"foreign-tenant"};
    expect(conversation->history().read_exact(wrong_access, *observation.ref).status != am::ConversationReadStatus::Complete,
           "Conversation accepted foreign access scope");
    auto wrong_ref = record_profile.identity;
    wrong_ref.incarnation.back() = 2;
    expect(runtime.read_qualified({wrong_ref, kRecord}).status == am::RecordReadStatus::ForeignStore,
           "runtime exact read accepted a foreign incarnation");

    // Drop the Conversation adapter and prove the host-owned context remains
    // live and unchanged for every other adapter.
    const auto before = inventory(connection);
    conversation.reset();
    expect(inventory(connection) == before, "adapter shutdown changed a co-resident table");
}
} // namespace

int main() try {
    TempTree tree;
    run(tree.root, true);
    run(tree.root, false);
    return 0;
} catch(const std::exception& error) {
    std::cerr << "recovery storage cohabitation: " << error.what() << '\n';
    return 1;
}
