#include <agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxPersistentLexicalReadInternal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxProjectionStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceImporter.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceManifestStorage.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxSnapshotRevisionBoundRetriever.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxStorageErrors.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxKb0RetrievalFacade.hpp>
#include <agent_memory/lexical/StandardTokenizer.hpp>
#include <agent_memory/retrieval/OriginalProjection.hpp>

#if AGENT_MEMORY_HAS_MDBX

#include <mdbx_containers/KeyValueTable.hpp>
#include <mdbx_containers/common.hpp>

#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <process.h>
#endif

namespace {

[[noreturn]] void exit_without_unwind(int code) {
#ifdef _WIN32
    ::_exit(code);
#else
    std::_Exit(code);
#endif
}

using namespace agent_memory;

void expect(bool condition, const char* message) {
    if(!condition) throw std::runtime_error(message);
}

void make_removable(const std::filesystem::path& path) noexcept {
#ifdef _WIN32
    std::error_code error;
    if(std::filesystem::exists(path, error) && !error) {
        SetFileAttributesW(path.wstring().c_str(), FILE_ATTRIBUTE_NORMAL);
    }
#else
    static_cast<void>(path);
#endif
}

class TestDatabase final {
public:
    TestDatabase() {
        const auto root = std::filesystem::temp_directory_path();
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        for(std::uint64_t attempt = 0; attempt < 64; ++attempt) {
            const auto directory = root /
                ("agent_memory_snapshot_revision_bound_" +
                 std::to_string(nonce) + "_" + std::to_string(attempt));
            std::error_code error;
            if(std::filesystem::create_directory(directory, error)) {
                m_directory = directory;
                m_path = directory / "snapshot.mdbx";
                m_lock_path = std::filesystem::path{m_path.string() + "-lck"};
                return;
            }
            if(error && error != std::make_error_code(std::errc::file_exists)) {
                throw std::runtime_error(
                    "snapshot test directory creation failed: " + error.message());
            }
        }
        throw std::runtime_error("snapshot test directory reservation failed");
    }

    TestDatabase(const TestDatabase&) = delete;
    TestDatabase& operator=(const TestDatabase&) = delete;

    ~TestDatabase() {
        std::error_code ignored;
        cleanup(ignored);
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept {
        return m_path;
    }

    void cleanup_or_fail() {
        std::error_code error;
        cleanup(error);
        expect(!error && m_directory.empty(),
               "snapshot test database cleanup failed");
    }

private:
    void cleanup(std::error_code& result) noexcept {
        if(m_directory.empty()) return;
        result.clear();
        std::filesystem::remove(m_path, result);
        if(result) return;
        result.clear();
        make_removable(m_lock_path);
        std::filesystem::remove(m_lock_path, result);
        if(result) return;
        result.clear();
        std::filesystem::remove(m_directory, result);
        if(!result) {
            m_directory.clear();
            m_path.clear();
            m_lock_path.clear();
        }
    }

    std::filesystem::path m_directory;
    std::filesystem::path m_path;
    std::filesystem::path m_lock_path;
};

ObservedResource resource(std::string body) {
    ObservedResource value;
    value.scope_id = ScopeId{"tenant-a"};
    value.resource_id = ResourceId{"snapshot-resource"};
    value.source_uri = "memory://snapshot";
    value.utf8_body = std::move(body);
    return value;
}

KnowledgeUnitMutablePatch display_patch(const char* value) {
    return KnowledgeUnitMutablePatch{
        std::string{value}, std::nullopt, std::nullopt, std::nullopt, std::nullopt};
}

void update_display(
    const std::shared_ptr<MdbxStorageContext>& context,
    const KnowledgeUnitId& id,
    const char* value,
    const std::string& table_prefix
) {
    MdbxKnowledgeUnitStoreOptions options;
    options.context = context;
    options.table_prefix = table_prefix;
    MdbxKnowledgeUnitStore units(std::move(options));
    static_cast<void>(units.update_mutable_fields(id, display_patch(value)));
}

void test_persistent_snapshot(
    const std::shared_ptr<MdbxStorageContext>& context,
    const std::string& table_prefix,
    const MdbxKnowledgeUnitStore& units,
    const KnowledgeUnitEnvelope& unit,
    StandardTokenizer& tokenizer
) {
    using mdbx_detail::admit_persistent_lexical_candidate_in_transaction;
    constexpr auto original_kind = ProjectionKind::Original;
    MdbxProjectionStoreOptions projection_options;
    projection_options.context = context;
    projection_options.table_prefix = table_prefix;
    MdbxProjectionStore projections{projection_options};
    MdbxResourceManifestStorageOptions manifest_options;
    manifest_options.context = context;
    manifest_options.table_prefix = table_prefix;
    MdbxResourceManifestStorage manifests{manifest_options};
    const auto original = projections.list(unit.scope_id, unit.id, original_kind).at(0);
    const auto& revision = *unit.sources.front().resource_revision;
    MdbxPersistentLexicalIndexOptions index_options;
    index_options.context = context;
    index_options.table_prefix = table_prefix;
    std::array<std::uint8_t, 16> epoch{};
    epoch[0] = 1;
    index_options.descriptor = {{unit.scope_id, original_kind, LexicalStatisticsEpoch{epoch}},
                                "original", 1, "standard-v1", "lowercase-v1", {1}};
    MdbxPersistentLexicalIndex index{index_options};
    FlatLexicalUnitInput input{unit.scope_id, unit.id, original_kind, revision.resource_id,
                               revision.generation, unit.revision, original.version, {}};
    for(const auto& token : tokenizer.tokenize(original.body).tokens)
        input.normalized_tokens.push_back(token.text);
    index.upsert(std::move(input));

    // Both namespaces have matching content and share the same environment.
    // Content, durable revisions and the schema alone cannot separate them.
    const auto manifest = manifests.find_manifest(revision.resource_id).value();
    const auto wrong_prefix = table_prefix + "_other";
    MdbxKnowledgeUnitStoreOptions other_unit_options;
    other_unit_options.context = context;
    other_unit_options.table_prefix = wrong_prefix;
    MdbxKnowledgeUnitStore wrong_units{other_unit_options};
    wrong_units.upsert(unit);
    auto other_projection_options = projection_options;
    other_projection_options.table_prefix = wrong_prefix;
    MdbxProjectionStore wrong_projections{other_projection_options};
    wrong_projections.put(original);
    auto other_manifest_options = manifest_options;
    other_manifest_options.table_prefix = wrong_prefix;
    MdbxResourceManifestStorage wrong_manifests{other_manifest_options};
    wrong_manifests.upsert_manifest(manifest);
    mdbxc::KeyValueTable<std::string, std::string> unit_rows(
        context->connection(), table_prefix + "_knowledge_units");

    ProjectionAwareLexicalRetrieverOptions admission;
    admission.expected_manifest_schema_id =
        "agent_memory.m0_resource_importer.raw_chunks_original@" + table_prefix;
    PersistentLexicalCandidateOptions bm25;
    bm25.scoring = PersistentLexicalScoring::Bm25;
    auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    const auto view = mdbx_detail::PersistentLexicalReadAccess::capture(index, read);
    const auto window = mdbx_detail::score_persistent_lexical_window(
        view, RetrievalQuery{"projection", std::nullopt, 1, {}}, tokenizer, bm25);
    expect(window.completeness == PersistentLexicalCandidateCompleteness::Complete &&
               window.candidates.size() == 1, "persistent fixture did not produce the bound candidate");
    const auto& candidate = window.candidates.front();
    const mdbx_detail::PersistentLexicalAdmissionLimits limits{
        MdbxKnowledgeUnitStore::encode_envelope_payload(unit).size(), 16384, 16384,
        manifest.records.size() + manifest.pending_reclaim_records.size()};
    expect(limits.unit_payload_bytes > 0 && limits.manifest_records > 0, "missing admission control payloads");
    const auto admit_with_limits = [&](const PersistentLexicalCandidate& observation, const mdbxc::Transaction& txn,
                                       mdbx_detail::PersistentLexicalAdmissionLimits read_limits) {
        return admit_persistent_lexical_candidate_in_transaction(
            observation, unit.scope_id, *context, table_prefix, units, projections, manifests, txn, admission,
            read_limits);
    };
    const auto admit = [&](const PersistentLexicalCandidate& observation, const mdbxc::Transaction& txn) {
        return admit_with_limits(observation, txn, limits);
    };
    const auto refuse = [&](auto mutate) {
        auto wrong = candidate;
        mutate(wrong);
        const auto result = admit(wrong, read);
        expect(result.freshness == RevisionBoundFreshness::Stale && result.text.empty() &&
                   !result.source && result.materialization == RevisionBoundMaterialization::Unavailable,
               "persistent admission exposed content for a mismatched binding");
    };
    refuse([](auto& wrong) { wrong.scope_id = ScopeId{"another-scope"}; });
    refuse([](auto& wrong) { wrong.resource_id = ResourceId{"another-resource"}; });
    refuse([](auto& wrong) { ++wrong.resource_generation; });
    refuse([](auto& wrong) { ++wrong.projection_version.unit_revision_at_build; });
    refuse([](auto& wrong) { ++wrong.projection_version.projection_revision; });
    refuse([](auto& wrong) { ++wrong.projection_version.derivation_generation; });
    refuse([](auto& wrong) { wrong.projection_version.derivation_fingerprint += "-mismatch"; });
    refuse([](auto& wrong) {
        ++wrong.identity.unit_revision;
        ++wrong.projection_version.unit_revision_at_build;
        ++wrong.projection_version.projection_revision;
    });
    auto historical = candidate;
    ++historical.projection_version.projection_revision;
    expect(admit_with_limits(historical, read, {}).freshness == RevisionBoundFreshness::Stale,
           "intrinsically stale Original revision consumed a read budget");

    for(auto limited_budget : std::array<mdbx_detail::PersistentLexicalAdmissionLimits, 4>{{
            {limits.unit_payload_bytes - 1, 16384, 16384, limits.manifest_records},
            {limits.unit_payload_bytes, 0, 16384, limits.manifest_records},
            {limits.unit_payload_bytes, 16384, 0, limits.manifest_records},
            {limits.unit_payload_bytes, 16384, 16384, limits.manifest_records - 1}}}) {
        bool refused = false;
        try { static_cast<void>(admit_with_limits(candidate, read, limited_budget)); }
        catch(const ProjectionAwareLexicalRetrievalBudgetExceeded&) { refused = true; }
        expect(refused, "limited admission did not explicitly refuse an over-budget record");
    }

    const auto expect_invalid_transaction = [&](const mdbxc::Transaction& txn) {
        bool rejected = false;
        try { static_cast<void>(admit(candidate, txn)); }
        catch(const std::invalid_argument&) { rejected = true; }
        expect(rejected, "persistent admission accepted an invalid transaction");
    };
    const auto expect_foreign_store = [&](const auto& unit_store, const auto& projection_store,
                                          const auto& manifest_store) {
        bool rejected = false;
        try {
            static_cast<void>(admit_persistent_lexical_candidate_in_transaction(
                candidate, unit.scope_id, *context, table_prefix, unit_store, projection_store, manifest_store,
                read, admission, limits));
        } catch(const std::invalid_argument&) {
            rejected = true;
        }
        expect(rejected, "persistent admission accepted a store outside its canonical namespace");
    };
    expect_foreign_store(wrong_units, projections, manifests);
    expect_foreign_store(units, wrong_projections, manifests);
    expect_foreign_store(units, projections, wrong_manifests);
    expect_foreign_store(wrong_units, wrong_projections, wrong_manifests);
    {
        TestDatabase other;
        const auto foreign_context = MdbxStorageContext::open(other.path().string());
        auto foreign = foreign_context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        expect_invalid_transaction(foreign);
        foreign.commit();

        MdbxKnowledgeUnitStoreOptions foreign_unit_options;
        foreign_unit_options.context = foreign_context;
        foreign_unit_options.table_prefix = table_prefix;
        MdbxKnowledgeUnitStore foreign_units{foreign_unit_options};
        projection_options.context = foreign_context;
        MdbxProjectionStore foreign_projections{projection_options};
        manifest_options.context = foreign_context;
        MdbxResourceManifestStorage foreign_manifests{manifest_options};

        // A correctly owned transaction must also be rejected by each
        // foreign table before that table's native DBI is used.
        expect_foreign_store(foreign_units, projections, manifests);
        expect_foreign_store(units, foreign_projections, manifests);
        expect_foreign_store(units, projections, foreign_manifests);
    }

    auto writer = std::async(std::launch::async, [&] {
        return projections.delete_revision(unit.scope_id, unit.id, original_kind,
                                           original.version.projection_revision);
    });
    if(writer.wait_for(std::chrono::seconds(5)) != std::future_status::ready)
        exit_without_unwind(1);
    expect(writer.get(), "writer did not delete the exact Original revision");
    const auto pinned = admit(candidate, read);
    expect(pinned.freshness == RevisionBoundFreshness::Current && pinned.text == original.body &&
               pinned.root_resource_id == revision.resource_id &&
               pinned.root_generation == revision.generation && pinned.score == candidate.identity.score,
           "persistent admission reopened the snapshot after projection deletion");
    read.commit();
    expect(pinned.text == original.body, "admitted data did not own its storage");
    expect_invalid_transaction(read);
    auto writable = context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    expect_invalid_transaction(writable);
    writable.rollback();
    read.begin();
    const auto fresh = admit(candidate, read);
    expect(fresh.freshness == RevisionBoundFreshness::Stale && fresh.text.empty(),
           "fresh snapshot accepted a deleted Original projection");
    read.commit();
    projections.put(original);
    const auto unit_key = std::to_string(unit.id.value());
    const auto unit_payload = unit_rows.find(unit_key).value();
    auto inactive = unit;
    inactive.lifecycle_state = KnowledgeUnitLifecycleState::Deprecated;
    auto inactive_payload = MdbxKnowledgeUnitStore::encode_envelope_payload(inactive);
    auto early_limits = limits;
    early_limits.unit_payload_bytes = inactive_payload.size();
    unit_rows.insert_or_assign(unit_key, std::move(inactive_payload));
    read.begin();
    early_limits.projection_payload_bytes = 0;
    early_limits.manifest_payload_bytes = 0;
    const auto deprecated = admit_with_limits(candidate, read, early_limits);
    expect(deprecated.freshness == RevisionBoundFreshness::Stale && deprecated.text.empty() && !deprecated.source,
           "inactive unit did not refuse before reading projection and manifest");
    read.commit();

    unit_rows.insert_or_assign(unit_key, std::string(limits.unit_payload_bytes + 1, 'x'));
    read.begin();
    bool budget_first = false;
    try { static_cast<void>(admit(candidate, read)); }
    catch(const ProjectionAwareLexicalRetrievalBudgetExceeded&) { budget_first = true; }
    expect(budget_first, "over-budget malformed unit was decoded before its size was checked");
    auto wide = limits;
    ++wide.unit_payload_bytes;
    bool corrupt = false;
    try { static_cast<void>(admit_with_limits(candidate, read, wide)); }
    catch(const MdbxPersistedMetadataError&) { corrupt = true; }
    expect(corrupt, "malformed unit within budget did not report corrupt storage");
    read.commit();
    unit_rows.insert_or_assign(unit_key, unit_payload);
}

} // namespace

int main() {
    TestDatabase database;
    const auto& path = database.path();

    const ScopeId scope{"tenant-a"};
    const std::string table_prefix = "snapshot_custom";
    StandardTokenizer tokenizer;
    RetrievalQuery query;
    query.text = "projection alpha";
    query.limit = 4;
    auto context = MdbxStorageContext::open(path.string());
    KnowledgeUnitId unit_id;

    {
    MdbxResourceImporterOptions importer_options;
    importer_options.context = context;
    importer_options.table_prefix = table_prefix;
    importer_options.publication_profile =
        ResourceImportPublicationProfile::LexicalWithRawAndOriginalProjections;
    MdbxResourceImporter importer(std::move(importer_options));
    const auto imported = importer.import(
        resource("snapshot projection alpha evidence"));
    expect(imported.raw_units.size() == 1, "snapshot fixture did not publish one raw unit");
    unit_id = imported.raw_units.front();

    MdbxKnowledgeUnitStoreOptions unit_options;
    unit_options.context = context;
    unit_options.table_prefix = table_prefix;
    MdbxKnowledgeUnitStore units(std::move(unit_options));
    const auto initial = units.find(unit_id);
    expect(initial && initial->revision == 1, "snapshot fixture revision is not one");
    test_persistent_snapshot(context, table_prefix, units, *initial, tokenizer);
    ProjectionAwareLexicalCandidate candidate{
        unit_id, initial->revision, ProjectionKind::Original, 0.75F};

    {
    ProjectionAwareLexicalRetrieverOptions retriever_options;
    retriever_options.expected_manifest_schema_id =
        "agent_memory.m0_resource_importer.raw_chunks_original@" + table_prefix;
    MdbxSnapshotRevisionBoundRetriever retriever(
        context, scope, tokenizer, retriever_options, table_prefix);
    const auto current = retriever.admit_candidate(candidate);
    expect(current.freshness == RevisionBoundFreshness::Current &&
               current.materialization == RevisionBoundMaterialization::SummaryOnly &&
               current.text == initial->primary_text,
           "A@1 was not admitted from one snapshot");

    MdbxKb0RetrievalFacade facade(
        context, scope, tokenizer, retriever_options, table_prefix);
    const auto traced = facade.retrieve_with_trace(query);
    expect(traced.response.completeness == RevisionBoundCompleteness::Complete &&
               traced.trace.query_identity.rfind("kb0.retrieval.v1:", 0) == 0 &&
               traced.trace.query_digest.size() == 64 &&
               traced.trace.scope_id == scope && traced.trace.limit == query.limit &&
               traced.trace.max_candidates == retriever_options.max_candidates &&
               traced.trace.projection_kind == ProjectionKind::Original &&
               traced.trace.final_admission_snapshot_consistent &&
               !traced.trace.ranking_snapshot_consistent &&
               traced.trace.admitted_count > 0 && !traced.trace.hits.empty() &&
               traced.trace.hits.front().unit_revision == initial->revision &&
               traced.trace.hits.front().root_generation ==
                   initial->sources.front().resource_revision->generation &&
               traced.trace.hits.front().freshness == RevisionBoundFreshness::Current &&
               traced.trace.hits.front().materialization ==
                   RevisionBoundMaterialization::SummaryOnly,
           "KB-0 trace did not retain exact A@1 admission evidence");

    RetrievalQuery unsupported = query;
    unsupported.metadata_filters.push_back(MetadataFilter{"kind", "chunk"});
    const auto unsupported_trace = facade.retrieve_with_trace(unsupported);
    expect(unsupported_trace.response.completeness ==
               RevisionBoundCompleteness::UnsupportedQuery &&
               !unsupported_trace.trace.final_admission_snapshot_consistent &&
               unsupported_trace.trace.ranking_snapshot_consistent == false &&
               unsupported_trace.response.results.empty() &&
               !unsupported_trace.trace.diagnostic.empty(),
           "unsupported KB-0 query was not traced explicitly");

    auto over_budget = query;
    over_budget.limit = retriever_options.max_candidates + 1U;
    const auto budget_trace = facade.retrieve_with_trace(over_budget);
    expect(budget_trace.response.completeness ==
               RevisionBoundCompleteness::BudgetExceeded &&
               !budget_trace.trace.final_admission_snapshot_consistent &&
               budget_trace.response.results.empty(),
           "over-budget KB-0 query was not traced explicitly");

    const auto updated = units.update_mutable_fields(
        unit_id, display_patch("updated display at revision two"));
    expect(updated.revision == 2, "unit mutation did not advance revision");
    const auto stale = retriever.admit_candidate(candidate);
    expect(stale.freshness == RevisionBoundFreshness::Stale && stale.text.empty(),
           "A@1 remained Current after A@2");

    MdbxProjectionStoreOptions projection_options;
    projection_options.context = context;
    projection_options.table_prefix = table_prefix;
    MdbxProjectionStore projections(std::move(projection_options));
    projections.put(make_original_projection(updated, updated.revision));
    candidate.unit_revision = updated.revision;
    const auto republished = retriever.admit_candidate(candidate);
    expect(republished.freshness == RevisionBoundFreshness::Current &&
               republished.unit_revision == updated.revision,
           "republished A@2 was not admitted");

    std::promise<void> writer_start;
    auto writer_start_future = writer_start.get_future();
    std::promise<void> writer_done;
    auto writer_done_future = writer_done.get_future();
    std::exception_ptr writer_error;
    std::thread writer([&] {
        try {
            writer_start_future.wait();
            update_display(context, unit_id, "updated display at revision three", table_prefix);
        } catch(...) {
            writer_error = std::current_exception();
        }
        writer_done.set_value();
    });
    bool writer_started = false;
    const auto release_writer = [&] {
        if(writer_started) return;
        writer_started = true;
        writer_start.set_value();
    };
    retriever.set_read_hook_for_testing([&] {
        release_writer();
        if(writer_done_future.wait_for(std::chrono::seconds(3)) !=
           std::future_status::ready) {
            std::cerr << "snapshot writer wait timed out\n";
            exit_without_unwind(124);
        }
    });
    RevisionBoundRetrievalResponse raced;
    std::exception_ptr read_error;
    try {
        raced = retriever.retrieve_detailed(query);
    } catch(...) {
        read_error = std::current_exception();
        release_writer();
    }
    if(writer_done_future.wait_for(std::chrono::seconds(3)) !=
       std::future_status::ready) {
        std::cerr << "snapshot writer completion timed out\n";
        exit_without_unwind(125);
    }
    writer.join();
    if(writer_error) std::rethrow_exception(writer_error);
    if(read_error) std::rethrow_exception(read_error);
    retriever.set_read_hook_for_testing({});
    expect(!raced.results.empty() &&
               raced.results.front().freshness == RevisionBoundFreshness::Current &&
               raced.results.front().unit_revision == updated.revision,
           "final admission did not preserve the pre-write snapshot");

    const auto revision_three = units.find(unit_id);
    expect(revision_three && revision_three->revision == 3,
           "writer did not publish revision three");
    const auto after_race = retriever.admit_candidate(candidate);
    expect(after_race.freshness == RevisionBoundFreshness::Stale &&
               after_race.text.empty(),
           "post-race candidate did not become stale");
    projections.put(make_original_projection(*revision_three, revision_three->revision));
    candidate.unit_revision = revision_three->revision;

    // A real source update changes both the resource digest and generation.
    // The old unit remains historical staging data, but the new manifest no
    // longer admits its revision-bound candidate.
    const auto imported_v2 = importer.import(
        resource("snapshot projection alpha resource revision two"));
    expect(imported_v2.revision.generation == 2 &&
               imported_v2.revision.body_digest && imported.revision.body_digest &&
               imported_v2.revision.body_digest->bytes !=
                   imported.revision.body_digest->bytes,
           "resource update did not create a new digest-bound revision");
    expect(imported_v2.raw_units.size() == 1,
           "resource update did not publish one replacement raw unit");
    const auto old_after_resource_update = retriever.admit_candidate(candidate);
    expect(old_after_resource_update.freshness == RevisionBoundFreshness::Stale &&
               old_after_resource_update.text.empty(),
           "old resource revision remained Current after source update");
    const auto resource_v2_unit = units.find(imported_v2.raw_units.front());
    expect(resource_v2_unit && resource_v2_unit->sources.size() == 1 &&
               resource_v2_unit->sources.front().resource_revision &&
               resource_v2_unit->sources.front().resource_revision->generation == 2 &&
               resource_v2_unit->sources.front().resource_revision->body_digest.bytes ==
                   imported_v2.revision.body_digest->bytes,
           "replacement unit lost the Resource A@2 binding");
    const ProjectionAwareLexicalCandidate resource_v2_candidate{
        resource_v2_unit->id, resource_v2_unit->revision,
        ProjectionKind::Original, 0.80F};
    const auto resource_v2_current = retriever.admit_candidate(resource_v2_candidate);
    expect(resource_v2_current.freshness == RevisionBoundFreshness::Current &&
               resource_v2_current.root_generation == 2 &&
               resource_v2_current.root_digest &&
               resource_v2_current.root_digest->bytes ==
                   imported_v2.revision.body_digest->bytes,
           "resource A@2 was not admitted with its exact root revision");
    ResourceImportResult imported_v3;
    facade.set_candidate_hook_for_testing([&] {
        imported_v3 = importer.import(
            resource("snapshot projection alpha resource revision three"));
    });
    const auto invalidated_trace = facade.retrieve_with_trace(query);
    const auto& invalidated_window = invalidated_trace.response;
    facade.set_candidate_hook_for_testing({});
    expect(imported_v3.revision.generation == 3 &&
               imported_v3.revision.body_digest &&
               imported_v3.revision.body_digest->bytes !=
                   imported_v2.revision.body_digest->bytes,
           "candidate-generation source update did not publish Resource A@3");
    expect(invalidated_window.completeness == RevisionBoundCompleteness::Complete &&
               invalidated_window.candidate_count > 0 &&
               invalidated_window.admitted_count == 0 &&
               invalidated_window.stale_count > 0 &&
               invalidated_window.unavailable_count == 0 &&
               !invalidated_window.diagnostic.empty() &&
               !invalidated_window.results.empty() &&
               invalidated_window.results.front().text.empty(),
           "source update between ranking and admission was not reported boundedly");
    expect(invalidated_trace.trace.final_admission_snapshot_consistent &&
               !invalidated_trace.trace.ranking_snapshot_consistent &&
               invalidated_trace.trace.stale_count == invalidated_window.stale_count,
           "KB-0 trace lost the bounded candidate-hook race evidence");
    const auto resource_v3_unit = units.find(imported_v3.raw_units.front());
    expect(resource_v3_unit && resource_v3_unit->sources.size() == 1 &&
               resource_v3_unit->sources.front().resource_revision &&
               resource_v3_unit->sources.front().resource_revision->generation == 3,
           "replacement unit lost the Resource A@3 binding");
    const auto resource_v3_current = retriever.admit_candidate(
        ProjectionAwareLexicalCandidate{
            resource_v3_unit->id, resource_v3_unit->revision,
            ProjectionKind::Original, 0.85F});
    expect(resource_v3_current.freshness == RevisionBoundFreshness::Current &&
               resource_v3_current.root_generation == 3,
           "Resource A@3 was not admitted after bounded invalidation");
    unit_id = resource_v3_unit->id;
    }
    }

    context.reset();

    // Reopen the same custom-prefix database and exercise fail-closed
    // admission cases against the persisted Resource A@2 publication.
    context = MdbxStorageContext::open(path.string());
    {
    MdbxKnowledgeUnitStoreOptions reopened_unit_options;
    reopened_unit_options.context = context;
    reopened_unit_options.table_prefix = table_prefix;
    MdbxKnowledgeUnitStore reopened_units(std::move(reopened_unit_options));
    MdbxProjectionStoreOptions reopened_projection_options;
    reopened_projection_options.context = context;
    reopened_projection_options.table_prefix = table_prefix;
    MdbxProjectionStore reopened_projections(std::move(reopened_projection_options));
    MdbxResourceManifestStorageOptions reopened_manifest_options;
    reopened_manifest_options.context = context;
    reopened_manifest_options.table_prefix = table_prefix;
    MdbxResourceManifestStorage reopened_manifests(std::move(reopened_manifest_options));
    ProjectionAwareLexicalRetrieverOptions reopened_options;
    reopened_options.expected_manifest_schema_id =
        "agent_memory.m0_resource_importer.raw_chunks_original@" + table_prefix;
    MdbxSnapshotRevisionBoundRetriever reopened_retriever(
        context, scope, tokenizer, reopened_options, table_prefix);
    ProjectionAwareLexicalCandidate reopened_candidate{
        unit_id, 1, ProjectionKind::Original, 0.80F};
    const auto reopened_current = reopened_retriever.admit_candidate(reopened_candidate);
    expect(reopened_current.freshness == RevisionBoundFreshness::Current,
           "reopened revision three was not admitted");

    MdbxSnapshotRevisionBoundRetriever wrong_scope_retriever(
        context, ScopeId{"tenant-b"}, tokenizer, reopened_options, table_prefix);
    const auto wrong_scope = wrong_scope_retriever.admit_candidate(reopened_candidate);
    expect(wrong_scope.freshness == RevisionBoundFreshness::Stale &&
               wrong_scope.text.empty(),
           "wrong-scope candidate was admitted");

    const auto missing = reopened_retriever.admit_candidate(
        ProjectionAwareLexicalCandidate{
            KnowledgeUnitId{999999}, 3, ProjectionKind::Original, 0.1F});
    expect(missing.freshness == RevisionBoundFreshness::Stale && missing.text.empty(),
           "missing unit was admitted");

    expect(reopened_projections.delete_revision(
               scope, unit_id, ProjectionKind::Original,
               reopened_candidate.unit_revision),
           "fixture projection was not removable");
    auto malformed = make_original_projection(
        *reopened_units.find(unit_id), reopened_candidate.unit_revision);
    malformed.version.derivation_fingerprint = "wrong.recipe.v1";
    reopened_projections.put(std::move(malformed));
    const auto wrong_projection = reopened_retriever.admit_candidate(reopened_candidate);
    expect(wrong_projection.freshness == RevisionBoundFreshness::Stale &&
               wrong_projection.text.empty(),
           "wrong projection fingerprint was admitted");
    expect(reopened_projections.delete_revision(
               scope, unit_id, ProjectionKind::Original,
               reopened_candidate.unit_revision),
           "malformed projection was not removable");

    const auto current_unit = reopened_units.find(unit_id);
    expect(current_unit.has_value(), "reopened unit disappeared before root test");
    reopened_projections.put(make_original_projection(
        *current_unit, reopened_candidate.unit_revision));
    expect(reopened_manifests.erase_manifest(ResourceId{"snapshot-resource"}),
           "fixture root manifest was not removable");
    const auto missing_root = reopened_retriever.admit_candidate(reopened_candidate);
    expect(missing_root.freshness == RevisionBoundFreshness::Stale &&
               missing_root.text.empty(),
           "missing root was admitted");
    }
    context.reset();
    database.cleanup_or_fail();
    std::cout << "mdbx snapshot revision-bound retriever tests passed\n";
    return 0;
}

#else

int main() { return 0; }

#endif
