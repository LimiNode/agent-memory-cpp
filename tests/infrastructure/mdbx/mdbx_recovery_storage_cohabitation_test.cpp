#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxArtifactCatalog.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxCanonicalContentStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxConversationImportSink.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxDerivedPublicationStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitTypedStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxProjectionStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxRecoveryArtifactHolds.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceArtifactBindingStore.hpp>

#include <mdbx_containers/KeyValueTable.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <random>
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
constexpr std::int64_t kCanonicalDbis = 4;
constexpr std::int64_t kDerivedAndProjectionDbis = 1;
constexpr std::int64_t kResourceBindingDbis = 1;
constexpr auto kOccupied = kConversationDbis + kRecordDbis + kCatalogDbis + kHoldDbis + kKnowledgeDbis +
                           kCanonicalDbis + kDerivedAndProjectionDbis + kResourceBindingDbis;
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
const am::DocumentId kDocument{"cohabitation-source"};
const am::ContentBlockId kFirst{"first"};
constexpr auto kModelSeed = 0xD15C0DEU;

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

am::ArtifactCatalogIngestRequest document_version(unsigned version) {
    auto request = artifact_request();
    const auto suffix = std::to_string(version);
    request.source_revision_id = am::SourceRevisionId{"document@" + suffix};
    request.binding_id = am::ArtifactBindingId{"retained@" + suffix};
    request.role = "source-original";
    request.body = version == 1 ? "canonical origin" : "canonical successor";
    return request;
}

am::ResourceArtifactBinding binding_for(unsigned version) {
    const auto retained = document_version(version);
    am::ResourceBodyDigest body;
    body.bytes = am::sha256(retained.body);
    return {{am::ResourceId{"fixture:knowledge-source"}, version, body},
        retained.source_revision_id, retained.binding_id};
}

void retained_documents(am::MdbxArtifactCatalog& catalog, am::MdbxResourceArtifactBindingStore& joins,
                        bool create) {
    for(const unsigned version : {1U, 2U}) {
        const auto request = document_version(version);
        const auto binding = binding_for(version);
        if(create) {
            const auto admitted = catalog.ingest(request);
            expect(admitted.status == am::ArtifactCatalogStatus::Ok && admitted.record,
                   "retention of exact document failed");
            joins.put(binding);
            joins.put(binding);
        }
        const auto joined = joins.find(binding.resource_revision);
        expect(joined && *joined == binding, "document revision lost its exact artifact binding");
        const auto raw = catalog.read_body(joined->artifact_binding_id);
        expect(raw.status == am::ArtifactCatalogStatus::Ok && raw.bytes == request.body,
               "retained document unavailable or replaced with latest");
        auto wrong = binding.resource_revision;
        wrong.body_digest.bytes[0] ^= 1U;
        expect(!joins.find(wrong), "wrong revision digest resolved");
    }
}

am::KnowledgeUnitCreateRequest knowledge_request() {
    am::KnowledgeUnitCreateRequest value;
    value.kind = am::KnowledgeUnitKind::Chunk;
    value.scope_id = kScope;
    value.primary_text = document_version(1).body;
    value.display_text = value.primary_text;
    value.created_at_ms = 1;
    value.observed_at_ms = 1;
    am::SourceRefSummary source;
    source.resource_revision = binding_for(1).resource_revision;
    source.resource_id = source.resource_revision->resource_id;
    source.uri = "urn:fixture:cohabitation";
    source.preview = value.primary_text;
    source.quote_hash = am::compute_quote_hash(source.preview);
    source.excerpt = am::TextRange{0, source.preview.size()};
    source.confidence = 1.0;
    value.sources.push_back(std::move(source));
    return value;
}

// The oracle owns just (id, text) vectors. Neither snapshot generation nor
// expected edit outcomes use the library editor, codecs, or in-memory backend.
using Blocks = std::vector<std::pair<std::string, std::string>>;

void check_document(const std::optional<am::CanonicalDocumentRevision>& actual,
                    const Blocks& expected, std::size_t revision) {
    expect(actual && actual->document_id == kDocument && actual->revision == revision &&
           actual->blocks.size() == expected.size(), "canonical revision shape differs from model");
    for(std::size_t i = 0; i < expected.size(); ++i) {
        const auto& block = actual->blocks[i];
        expect(block.id == am::ContentBlockId{expected[i].first} && block.text == expected[i].second &&
               !block.parent_id && block.kind == am::ContentBlockKind::Paragraph,
               "canonical block order or content differs from model");
    }
}

std::size_t canonical_history(am::MdbxCanonicalContentStore& store, bool create) {
    using Outcome = am::CanonicalEditStatus;
    const auto paragraph = am::ContentBlockKind::Paragraph;
    std::mt19937 rng(kModelSeed);
    std::vector<Blocks> revisions{{{"first", "canonical origin"}}};
    if(create) {
        am::CanonicalDocumentRevision initial{kDocument, 0, {}, {{kFirst, 1, paragraph, {}, "canonical origin"}}};
        expect(store.create_document(initial) && !store.create_document(initial),
               "repeated create overwrote an immutable document");
    }
    for(unsigned step = 0; step < 96; ++step) {
        auto next = revisions.back();
        const auto index = rng() % next.size();
        const am::ContentBlockId id{next[index].first};
        const auto current = revisions.size() - 1;
        am::CanonicalEditRequest edit{kDocument, current, {}};
        auto expected = Outcome::Ok;
        const auto text = "value-" + std::to_string(step);
        const auto action = rng() % 6;
        if(action == 0 || (action == 1 && next.size() == 1)) {
            const auto key = "insert-" + std::to_string(step);
            const auto position = rng() % (next.size() + 1);
            edit.operations.emplace_back(am::InsertBlock{
                {am::ContentBlockId{key}, 1, paragraph, {}, text}, position});
            next.insert(next.begin() + position, {key, text});
        } else if(action == 1) {
            edit.operations.emplace_back(am::DeleteBlock{id});
            next.erase(next.begin() + index);
        } else if(action == 2) {
            edit.operations.emplace_back(am::ReplaceBlockText{id, text});
            next[index].second = text;
        } else if(action == 3) {
            edit.operations.emplace_back(am::ReplaceBlockText{id, next[index].second});
            expected = Outcome::NoChange;
        } else if(action == 4) {
            edit.expected_revision = current ? current - 1 : 1;
            edit.operations.emplace_back(am::ReplaceBlockText{id, text});
            expected = Outcome::Conflict;
        } else {
            edit.operations.emplace_back(am::ReplaceBlockText{id, text});
            edit.operations.emplace_back(am::DeleteBlock{am::ContentBlockId{"absent"}});
            expected = Outcome::InvalidEdit;
        }
        if(create) expect(store.commit(edit).status == expected, "canonical edit status differs from oracle");
        if(expected == Outcome::Ok) revisions.push_back(std::move(next));
        const auto point = rng() % revisions.size();
        check_document(store.read_revision(kDocument, point), revisions[point], point);
        if(create) check_document(store.read_current(kDocument), revisions.back(), revisions.size() - 1);
    }
    for(std::size_t n = 0; n < revisions.size(); ++n)
        check_document(store.read_revision(kDocument, n), revisions[n], n);
    check_document(store.read_current(kDocument), revisions.back(), revisions.size() - 1);
    expect(!store.read_revision(kDocument, revisions.size()), "unexpected revision after refused edits");
    return revisions.size() - 1;
}

std::string hash_text(std::string_view text) {
    constexpr char alphabet[] = "0123456789abcdef";
    std::string result;
    for(const auto byte : am::sha256(text)) {
        result.push_back(alphabet[byte >> 4U]);
        result.push_back(alphabet[byte & 15U]);
    }
    return result;
}

enum class Action { Seed, Verify, Evict, Rebuild, Misbind };

void derived_history(am::MdbxDerivedPublicationStore& publications, am::MdbxProjectionStore& projections,
                     const am::KnowledgeUnitEnvelope& unit, Action action) {
    const bool create = action == Action::Seed;
    am::DerivedPublicationRequest request;
    request.scope_id = kScope;
    request.publication_id = "cohabitation.summary";
    request.kind = am::ProjectionKind::Summary;
    request.output_revision = 1;
    request.generation = 1;
    request.dependency_frontier = hash_text(unit.primary_text);
    request.inputs.push_back({unit.id, unit.revision, 1, request.dependency_frontier});
    request.body = "Summary A: " + unit.primary_text;
    auto alternative = request;
    alternative.body = "Summary B: " + unit.primary_text;
    if(create) {
        std::promise<void> start;
        const auto gate = start.get_future().share();
        const auto publish = [&](am::DerivedPublicationRequest candidate) {
            gate.wait();
            try { publications.publish(std::move(candidate)); }
            catch(const std::invalid_argument&) { return false; }
            return true;
        };
        auto first = std::async(std::launch::async, publish, request);
        start.set_value();
        const bool second = publish(alternative);
        expect(first.get() != second, "conflicting publishers did not produce exactly one winner");
    }
    const auto stored = publications.read(kScope, request.publication_id, request.inputs, request.dependency_frontier);
    expect(stored.status == am::DerivedPublicationReadStatus::StoredMatch && stored.publication &&
           (stored.publication->request.body == request.body || stored.publication->request.body == alternative.body),
           "lost or inconsistent published winner");
    const auto& winner = stored.publication->request;
    am::SearchProjection projection;
    projection.unit_id = unit.id;
    projection.scope_id = kScope;
    projection.kind = request.kind;
    projection.version = {unit.revision, 1, winner.generation, winner.dependency_frontier};
    projection.body = winner.body;
    if(create) {
        publications.publish(winner);
        projections.put(projection);
    }
    if(action == Action::Evict) {
        expect(projections.delete_revision(kScope, unit.id, request.kind, 1) &&
               projections.list(kScope, unit.id, request.kind).empty(), "derived view could not be evicted");
        const auto unchanged = publications.read(kScope, request.publication_id, request.inputs, request.dependency_frontier);
        expect(unchanged.status == am::DerivedPublicationReadStatus::StoredMatch && unchanged.publication &&
               unchanged.publication->request.body == winner.body, "eviction damaged authoritative publication");
        return;
    }
    if(action == Action::Rebuild) {
        expect(projections.list(kScope, unit.id, request.kind).empty(), "unexpected prior projection");
        projections.put(projection);
    }
    const auto rows = projections.list(kScope, unit.id, request.kind);
    expect(rows.size() == 1 && rows[0].body == winner.body && rows[0].version.unit_revision_at_build == unit.revision &&
           rows[0].version.derivation_generation == winner.generation &&
           rows[0].version.derivation_fingerprint == winner.dependency_frontier, "summary projection lost exact source");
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

// The child supplies the exact, bounded logical inventory. The parent records
// the closed file separately: reopening MDBX can change its physical bytes.
void report(const am::MdbxArtifactCatalog& catalog, const Inventory& tables, const am::EntryRef& ref,
            const am::KnowledgeUnitEnvelope& unit, std::size_t canonical_revision) {
    std::cout << "FRONTIER " << kScope.value() << ' ' << ref.conversation.allocation_namespace << ' '
              << ref.conversation.id.value() << ' ' << ref.entry.value() << ' ' << ref.revision.value() << ' '
              << kBatch.name << " 1 " << kStream.name << " 1 " << unit.id.value() << ' ' << unit.revision
              << " cohabitation-source " << canonical_revision << " cohabitation.summary 1\n";
    for(const auto& item : tables) {
        std::string bytes;
        for(const auto& row : item.second) {
            bytes += std::to_string(row.first.size()) + ":" + row.first;
            bytes += std::to_string(row.second.size()) + ":" + row.second;
        }
        std::cout << "TABLE " << item.first << ' ' << item.second.size() << ' ' << hash_text(bytes) << '\n';
    }
    for(const auto& req : {artifact_request(), document_version(1), document_version(2)}) {
        const auto metadata = catalog.read_binding_metadata(req.binding_id);
        expect(metadata.status == am::ArtifactCatalogStatus::Ok && metadata.record &&
               metadata.record->receipt_finalized &&
               metadata.record->binding.source_revision_id == req.source_revision_id &&
               metadata.record->binding.id == req.binding_id &&
               metadata.record->binding.retention == am::ArtifactRetentionClass::SourceOriginal &&
               metadata.record->binding.artifact_id == metadata.record->artifact.id &&
               metadata.record->artifact.id.value() == "sha256:" + hash_text(req.body) &&
               metadata.record->artifact.size_bytes == req.body.size(), "invalid retained artifact");
        const auto size = req.body.size();
        const auto exact = catalog.read_body_range(req.binding_id, 0, size, size);
        const auto short_read = catalog.read_body_range(req.binding_id, 0, 1, size - 1);
        expect(exact.status == am::ArtifactCatalogStatus::Ok && exact.bytes == req.body &&
               short_read.status == am::ArtifactCatalogStatus::VerificationBudgetExceeded && short_read.bytes.empty(),
               "catalog exceeded a budget or leaked a partial result");
        std::cout << "CAS " << req.source_revision_id.value() << ' ' << req.binding_id.value() << ' '
                  << metadata.record->artifact.id.value() << ' ' << size << '\n';
    }
}

void run(const std::filesystem::path& root, Action action) {
    const bool create = action == Action::Seed;
    expect(create != std::filesystem::exists(root / "cohabitation.mdbx"), "wrong source/restore mode");
    mdbxc::Config config;
    config.pathname = (root / "cohabitation.mdbx").string();
    config.no_subdir = true;
    config.relative_to_exe = false;
    config.page_size = 4096;
    config.max_dbs = kMaximum;
    config.size_upper = kMapUpper;
    config.growth_step = kMapGrowth;
    // Inspect unopened physical rows independently. A native DBI probe must
    // not install handles of unknown comparator provenance in the host.
    const auto unopened = inventory(mdbxc::Connection::create(config));
    const auto connection = mdbxc::Connection::create(config);
    auto context = am::MdbxStorageContext::attach(connection);
    if(!create) expect(unopened.size() == kOccupied, "incomplete snapshot before opening adapters");
    if(action == Action::Misbind) {
        // Test-only substitution: two valid retained values, wrong exact revision.
        mdbxc::KeyValueTable<std::string, std::string> joins(connection, "raw_resource_artifact_bindings");
        Rows rows;
        joins.load(rows);
        expect(rows.size() == 2 && rows[0].second != rows[1].second, "missing distinct revision bindings");
        joins.insert_or_assign(rows.front().first, rows.back().second);
        return;
    }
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
    am::MdbxResourceArtifactBindingStoreOptions joins_options;
    joins_options.context = context;
    joins_options.table_prefix = "raw";
    am::MdbxResourceArtifactBindingStore joins(joins_options);
    am::MdbxCanonicalContentStoreOptions canonical_options;
    canonical_options.context = context;
    canonical_options.table_prefix = "reference";
    am::MdbxCanonicalContentStore canonical(canonical_options);
    am::MdbxDerivedPublicationStoreOptions pub_options;
    pub_options.context = context;
    pub_options.table_prefix = "knowledge";
    am::MdbxDerivedPublicationStore publications(pub_options);
    am::MdbxProjectionStoreOptions projection_options;
    projection_options.context = context;
    projection_options.table_prefix = pub_options.table_prefix;
    am::MdbxProjectionStore projections(projection_options);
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

    retained_documents(catalog, joins, create);
    const auto head = canonical_history(canonical, create);
    std::cout << "seed=" << kModelSeed << " canonical head=" << head << '\n';
    const auto observation = conversation->import_observation(kAccess, conversation_observation());
    expect(observation.status == (create ? am::ConversationWriteStatus::Applied : am::ConversationWriteStatus::NoChange) &&
           observation.ref, "co-resident Conversation replay failed");
    const auto history = conversation->history().read_exact(kAccess, *observation.ref);
    expect(history.status == am::ConversationReadStatus::Complete && history.records.size() == 1,
           "co-resident exact Conversation history unavailable");
    const auto& meta = history.records.front().envelope.metadata;
    expect(meta.ref == *observation.ref && meta.source && meta.source->revision == artifact.source_revision_id &&
           meta.source->evidence.artifact == kBinding, "conversation evidence binding changed");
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
    expect(unit && unit->primary_text == knowledge_request().primary_text && unit->sources.size() == 1 &&
           unit->sources.front().resource_revision &&
           joins.find(*unit->sources.front().resource_revision) == std::optional{binding_for(1)},
           "co-resident Knowledge content differed");
    derived_history(publications, projections, *unit, action);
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
    if(action == Action::Verify)
        expect(unopened == before, "verification silently repaired or changed restored rows");
    report(catalog, before, *observation.ref, *unit, head);
    conversation.reset();
    expect(inventory(connection) == before, "adapter shutdown changed a co-resident table");
}
} // namespace

int main(int argc, char** argv) try {
    if(argc == 3) {
        const std::string mode = argv[1];
        const std::filesystem::path root{argv[2]};
        expect(std::filesystem::is_regular_file(root / ".fixture"), "not a fixture root");
        if(mode == "seed") run(root, Action::Seed);
        else if(mode == "verify") run(root, Action::Verify);
        else if(mode == "evict") run(root, Action::Evict);
        else if(mode == "rebuild") run(root, Action::Rebuild);
        else if(mode == "misbind") run(root, Action::Misbind);
        else throw std::invalid_argument("unknown check");
        return 0;
    }
    expect(argc == 1, "invalid arguments");
    TempTree tree;
    run(tree.root, Action::Seed);
    run(tree.root, Action::Evict);
    run(tree.root, Action::Rebuild);
    run(tree.root, Action::Verify);
    return 0;
} catch(const std::exception& error) {
    std::cerr << "recovery storage cohabitation: " << error.what() << '\n';
    return 1;
}
