#include <agent_memory/infrastructure/mdbx/MdbxArtifactCatalog.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <mdbx_containers/KeyValueTable.hpp>
#include <mdbx_containers/common.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

void expect(bool condition, const char* message) {
    if(!condition) throw std::runtime_error(message);
}

struct TempTree final {
    explicit TempTree(const char* suffix) {
        const auto parent = std::filesystem::absolute(std::filesystem::temp_directory_path());
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto prefix = std::string{"agent-memory-artifact-catalog-"} + suffix + "-";
        for(std::uint64_t attempt = 0; attempt != 1000U; ++attempt) {
            root = parent / (prefix + std::to_string(stamp) + "-" + std::to_string(attempt));
            std::error_code error;
            if(std::filesystem::create_directory(root, error)) break;
            if(error && error != std::make_error_code(std::errc::file_exists))
                throw std::runtime_error("failed to reserve test workspace");
            root.clear();
        }
        if(root.empty()) throw std::runtime_error("could not reserve unique test workspace");
        owner_marker = root / ".owner";
        std::ofstream marker(owner_marker, std::ios::binary);
        if(!marker) throw std::runtime_error("failed to mark test workspace ownership");
    }
    ~TempTree() {
        const auto parent = std::filesystem::absolute(std::filesystem::temp_directory_path());
        std::error_code error;
        const auto status = std::filesystem::symlink_status(owner_marker, error);
        if(error || !std::filesystem::is_regular_file(status) ||
           root.parent_path() != parent || root.filename().string().rfind(
               "agent-memory-artifact-catalog-", 0) != 0)
            return;
        std::filesystem::remove_all(root, error);
    }
    std::filesystem::path root;
    std::filesystem::path owner_marker;
};

agent_memory::MdbxArtifactCatalogOptions options(const TempTree& tree) {
    agent_memory::MdbxArtifactCatalogOptions result;
    result.path = (tree.root / "catalog.mdbx").string();
    result.table_prefix = "raw_catalog_test";
    result.raw_cas_root = tree.root / "cas";
    return result;
}

agent_memory::ArtifactCatalogIngestRequest request(std::string body = "# A\n\nUTF-8 body\n") {
    agent_memory::ArtifactCatalogIngestRequest result;
    result.source_revision_id = agent_memory::SourceRevisionId("A@1");
    result.binding_id = agent_memory::ArtifactBindingId("binding-A-1");
    result.role = "source_original";
    result.retention = agent_memory::ArtifactRetentionClass::SourceOriginal;
    result.media_type = "text/markdown";
    result.bound_at_ms = 100;
    result.body = std::move(body);
    return result;
}

struct PublicationInterrupted final {};

void expect_interrupted(agent_memory::MdbxArtifactCatalog& catalog,
                        const agent_memory::ArtifactCatalogIngestRequest& input) {
    try {
        static_cast<void>(catalog.ingest(input));
    } catch(const PublicationInterrupted&) {
        return;
    }
    throw std::runtime_error("expected publication interruption did not occur");
}

using CatalogTable = mdbxc::KeyValueTable<std::string, std::string>;
using CatalogRows = std::vector<std::pair<std::string, std::string>>;
using PublicationRows = std::array<CatalogRows, 5>;

PublicationRows publication_rows(const agent_memory::MdbxStorageContext& context,
                                 const std::string& table_prefix = "raw_catalog_test") {
    const auto connection = context.connection();
    CatalogTable artifacts(connection, table_prefix + "_artifact_artifacts");
    CatalogTable bindings(connection, table_prefix + "_artifact_bindings");
    CatalogTable revisions(connection, table_prefix + "_artifact_revisions");
    CatalogTable intents(connection, table_prefix + "_artifact_intents");
    CatalogTable receipts(connection, table_prefix + "_artifact_receipts");
    auto read = connection->transaction(mdbxc::TransactionMode::READ_ONLY);
    PublicationRows rows;
    artifacts.load(rows[0], read);
    bindings.load(rows[1], read);
    revisions.load(rows[2], read);
    intents.load(rows[3], read);
    receipts.load(rows[4], read);
    read.rollback();
    return rows;
}

agent_memory::ArtifactId artifact_id_for(std::string_view body) {
    agent_memory::BlobDigest digest;
    digest.value = agent_memory::sha256(body);
    return agent_memory::artifact_id_for_digest(digest);
}

} // namespace

int main() {
    using namespace agent_memory;
    TempTree tree("lifecycle");
    const auto first_request = request();
    {
        MdbxArtifactCatalog catalog(options(tree));
        const auto published = catalog.ingest(first_request);
        expect(published.status == ArtifactCatalogStatus::Ok && published.record,
               "initial Raw artifact ingest failed");
        const auto body = catalog.read_body(first_request.binding_id);
        expect(body.status == ArtifactCatalogStatus::Ok && body.bytes == first_request.body,
               "initial Raw artifact body did not round-trip");
        expect(catalog.gc_candidates().empty(),
               "referenced Raw artifact was incorrectly reported as a GC candidate");
        const auto by_revision = catalog.read_source_revision(first_request.source_revision_id);
        expect(by_revision.status == ArtifactCatalogStatus::Ok && by_revision.record,
               "source revision binding was not readable");
        const auto retry = catalog.ingest(first_request);
        expect(retry.status == ArtifactCatalogStatus::Ok,
               "idempotent ingest retry was rejected");

        auto second_request = request("# A\n\nrevision two\n");
        second_request.binding_id = ArtifactBindingId("binding-A-2");
        second_request.role = "extracted_text";
        const auto second = catalog.ingest(second_request);
        expect(second.status == ArtifactCatalogStatus::Ok && second.record,
               "second binding for one source revision failed");
        const auto bindings = catalog.read_source_revision_bindings(SourceRevisionId("A@1"));
        expect(bindings.status == ArtifactCatalogStatus::Ok && bindings.records.size() == 2U,
               "source revision did not enumerate both artifact bindings");
        expect(catalog.read_source_revision(SourceRevisionId("A@1")).status ==
                   ArtifactCatalogStatus::Conflict,
               "ambiguous source revision lookup silently selected a binding");
        auto third_request = request("# A\n\nrevision two\n");
        third_request.source_revision_id = SourceRevisionId("A@2");
        third_request.binding_id = ArtifactBindingId("binding-A-3");
        const auto third = catalog.ingest(third_request);
        expect(third.status == ArtifactCatalogStatus::Ok && third.record,
               "second source revision ingest failed");
        auto conflicting = first_request;
        conflicting.body = "different bytes";
        const auto conflict = catalog.ingest(conflicting);
        expect(conflict.status == ArtifactCatalogStatus::Conflict,
               "binding overwrite conflict was not rejected");
    }

    TempTree pending_tree("pending");
    {
        auto fault_options = options(pending_tree);
        fault_options.fault_injector = [](ArtifactCatalogFaultPoint point) {
            if(point == ArtifactCatalogFaultPoint::AfterIntent)
                throw std::runtime_error("injected pending intent fault");
        };
        try {
            MdbxArtifactCatalog faulty(std::move(fault_options));
            static_cast<void>(faulty.ingest(first_request));
        } catch(const std::runtime_error&) {
        }
    }
    {
        MdbxArtifactCatalog catalog(options(pending_tree));
        auto conflicting = first_request;
        conflicting.body = "different pending bytes";
        expect(catalog.ingest(conflicting).status == ArtifactCatalogStatus::Conflict,
               "pending intent was overwritten by a conflicting request");
        expect(catalog.ingest(first_request).status == ArtifactCatalogStatus::Ok,
               "original pending intent could not be resumed");
    }

    TempTree publication_tree("publication-states");
    {
        auto catalog_options = options(publication_tree);
        const auto context = MdbxStorageContext::open(catalog_options.path);
        catalog_options.context = context;
        std::optional<ArtifactCatalogFaultPoint> interrupt{ArtifactCatalogFaultPoint::AfterCatalogCommit};
        catalog_options.fault_injector = [&](ArtifactCatalogFaultPoint point) {
            if(interrupt == point) throw PublicationInterrupted{};
        };
        MdbxArtifactCatalog catalog(catalog_options);
        auto contender_options = options(publication_tree);
        contender_options.context = context;
        MdbxArtifactCatalog contender_catalog(std::move(contender_options));
        expect_interrupted(catalog, first_request);
        const auto published = catalog.read_binding_metadata(first_request.binding_id);
        expect(published.status == ArtifactCatalogStatus::Ok && published.record &&
                   !published.record->receipt_finalized,
               "publication fixture did not create an unfinalized binding");

        auto contender = first_request;
        contender.body = "contender bytes must not publish";
        const auto original_rows = publication_rows(*context);
        expect(contender_catalog.ingest(contender).status == ArtifactCatalogStatus::Conflict,
               "valid published binding with exact pending intent did not report Conflict");
        expect(publication_rows(*context) == original_rows &&
                   catalog.raw_cas().probe(artifact_id_for(contender.body)).status == RawBlobStatus::NotFound,
               "conflicting contender changed catalog rows or published CAS bytes");

        CatalogTable intents(context->connection(), "raw_catalog_test_artifact_intents");
        const auto saved_intent = intents.find(first_request.binding_id.value());
        expect(saved_intent.has_value() && saved_intent->back() == '\1',
               "publication fixture did not record phase 1");

        const auto refuse_inconsistent = [&](const char* diagnostic) {
            const auto before = publication_rows(*context);
            const auto result = catalog.ingest(first_request);
            expect(result.status == ArtifactCatalogStatus::Corrupt &&
                       result.diagnostic.find(diagnostic) != std::string::npos,
                   "ingest did not diagnose an inconsistent stored publication");
            bool refused = false;
            try {
                catalog.recover();
            } catch(const std::runtime_error& error) {
                refused = std::string(error.what()).find(diagnostic) != std::string::npos;
            }
            expect(refused, "recovery did not diagnose an inconsistent stored publication");
            expect(publication_rows(*context) == before,
                   "refusing an inconsistent stored publication changed catalog rows");
        };

        auto conflicting_intent = *saved_intent;
        const auto role_offset = conflicting_intent.find(first_request.role);
        expect(role_offset != std::string::npos, "publication fixture lost its stored role");
        conflicting_intent[role_offset] = 'x';
        intents.insert_or_assign(first_request.binding_id.value(), conflicting_intent);
        refuse_inconsistent("no matching published intent");

        auto wrong_phase = *saved_intent;
        wrong_phase.back() = '\0';
        intents.insert_or_assign(first_request.binding_id.value(), wrong_phase);
        refuse_inconsistent("no matching published intent");

        wrong_phase.back() = '\2';
        intents.insert_or_assign(first_request.binding_id.value(), wrong_phase);
        refuse_inconsistent("invalid artifact ingest intent");

        intents.insert_or_assign(first_request.binding_id.value(), *saved_intent);
        interrupt.reset();
        const auto replay = catalog.ingest(first_request);
        expect(replay.status == ArtifactCatalogStatus::Ok && replay.record && replay.record->receipt_finalized &&
                   !intents.find(first_request.binding_id.value()),
               "exact published replay did not finalize and consume its reservation");

        intents.insert_or_assign(first_request.binding_id.value(), *saved_intent);
        refuse_inconsistent("still has a pending intent");
    }

    TempTree stale_recovery_tree("stale-recovery");
    {
        auto stale_options = options(stale_recovery_tree);
        auto shared_context = MdbxStorageContext::open(stale_options.path);
        stale_options.context = shared_context;
        stale_options.fault_injector = [&](ArtifactCatalogFaultPoint point) {
            if(point == ArtifactCatalogFaultPoint::AfterCasPublication)
                throw PublicationInterrupted{};
            if(point == ArtifactCatalogFaultPoint::BeforeRecoveryCatalogTransition) {
                // Deterministically consume the snapshot's reservation as a
                // competing recovery worker could.  The recovery transition
                // must not recreate a binding after ownership disappeared.
                mdbxc::KeyValueTable<std::string, std::string> intents(
                    shared_context->connection(), "raw_catalog_test_artifact_intents");
                auto transaction = shared_context->connection()->transaction(
                    mdbxc::TransactionMode::WRITABLE);
                expect(intents.erase(first_request.binding_id.value(), transaction),
                       "stale recovery fixture did not consume its reservation");
                transaction.commit();
            }
        };
        MdbxArtifactCatalog catalog(std::move(stale_options));
        expect_interrupted(catalog, first_request);
        catalog.recover();
        expect(catalog.read_binding(first_request.binding_id).status ==
                   ArtifactCatalogStatus::NotFound,
               "stale recovery snapshot recreated a binding without its intent");
    }

    TempTree lost_reservation_tree("lost-reservation");
    {
        auto lost_options = options(lost_reservation_tree);
        const auto context = MdbxStorageContext::open(lost_options.path);
        lost_options.context = context;
        lost_options.fault_injector = [&](ArtifactCatalogFaultPoint point) {
            if(point != ArtifactCatalogFaultPoint::BeforeCatalogCommit) return;
            CatalogTable intents(context->connection(), "raw_catalog_test_artifact_intents");
            expect(intents.erase(first_request.binding_id.value()),
                   "lost reservation fixture did not remove the pending intent");
        };
        MdbxArtifactCatalog catalog(std::move(lost_options));
        expect(catalog.ingest(first_request).status == ArtifactCatalogStatus::Conflict &&
                   publication_rows(*context) == PublicationRows{},
               "ingest published catalog rows after its reservation was lost");
    }

    TempTree stale_finalize_tree("stale-finalize");
    {
        auto stale_options = options(stale_finalize_tree);
        const auto context = MdbxStorageContext::open(stale_options.path);
        stale_options.context = context;
        std::optional<PublicationRows> before_finalization;
        stale_options.fault_injector = [&](ArtifactCatalogFaultPoint point) {
            if(point != ArtifactCatalogFaultPoint::BeforeReceiptFinalization) return;
            CatalogTable intents(context->connection(), "raw_catalog_test_artifact_intents");
            auto pending = intents.find(first_request.binding_id.value());
            expect(pending && pending->back() == '\1', "finalization fixture did not publish phase 1");
            pending->back() = '\0';
            intents.insert_or_assign(first_request.binding_id.value(), *pending);
            before_finalization = publication_rows(*context);
        };
        MdbxArtifactCatalog catalog(std::move(stale_options));
        expect(catalog.ingest(first_request).status == ArtifactCatalogStatus::Corrupt &&
                   before_finalization && (*before_finalization)[4].empty() &&
                   publication_rows(*context) == *before_finalization,
               "stale finalization altered contradictory publication metadata");
    }

    TempTree competing_recovery_tree("competing-recovery");
    {
        auto shared_options = options(competing_recovery_tree);
        auto shared_context = MdbxStorageContext::open(shared_options.path);
        shared_options.context = shared_context;
        MdbxArtifactCatalog competitor(std::move(shared_options));

        auto recovery_options = options(competing_recovery_tree);
        recovery_options.context = shared_context;
        std::optional<PublicationRows> winner_rows;
        recovery_options.fault_injector = [&](ArtifactCatalogFaultPoint point) {
            if(point == ArtifactCatalogFaultPoint::AfterCasPublication)
                throw PublicationInterrupted{};
            if(point == ArtifactCatalogFaultPoint::BeforeRecoveryCatalogTransition) {
                competitor.recover();
                winner_rows = publication_rows(*shared_context);
            }
        };
        MdbxArtifactCatalog recovery(std::move(recovery_options));
        expect_interrupted(recovery, first_request);
        recovery.recover();
        const auto recovered = recovery.read_binding(first_request.binding_id);
        expect(recovered.status == ArtifactCatalogStatus::Ok && recovered.record &&
                   recovered.record->receipt_finalized,
               "competing recovery worker did not finalize the exact reservation");
        expect(competitor.read_body(first_request.binding_id).status ==
                   ArtifactCatalogStatus::Ok,
               "competing recovery worker lost the published CAS binding");
        expect(winner_rows && (*winner_rows)[3].empty() && (*winner_rows)[4].size() == 1U &&
                   publication_rows(*shared_context) == *winner_rows,
               "second recovery worker changed the exact finalized publication");
    }

    TempTree competing_tree("competing");
    {
        auto first_options = options(competing_tree);
        auto shared_context = MdbxStorageContext::open(first_options.path);
        first_options.context = shared_context;
        first_options.fault_injector = [](ArtifactCatalogFaultPoint point) {
            if(point == ArtifactCatalogFaultPoint::AfterIntent) throw PublicationInterrupted{};
        };
        MdbxArtifactCatalog first(std::move(first_options));
        expect_interrupted(first, first_request);
        auto second_request = first_request;
        second_request.body = "competing bytes";
        auto second_options = options(competing_tree);
        second_options.context = shared_context;
        MdbxArtifactCatalog second(std::move(second_options));
        const auto reserved = publication_rows(*shared_context);
        expect(second.ingest(second_request).status == ArtifactCatalogStatus::Conflict,
               "competing instance replaced a pending reservation");
        expect(publication_rows(*shared_context) == reserved &&
                   second.raw_cas().probe(artifact_id_for(second_request.body)).status == RawBlobStatus::NotFound,
               "competing instance changed the reserved metadata or published CAS bytes");

        auto other_namespace = options(competing_tree);
        other_namespace.context = shared_context;
        other_namespace.table_prefix = "other_namespace";
        MdbxArtifactCatalog independent(std::move(other_namespace));
        expect(independent.ingest(second_request).status == ArtifactCatalogStatus::Ok &&
                   publication_rows(*shared_context) == reserved,
               "independent namespace could not publish the same binding ID");
        const auto independent_rows = publication_rows(*shared_context, "other_namespace");

        expect(second.ingest(first_request).status == ArtifactCatalogStatus::Ok,
               "original reservation was not resumable after a conflict");
        expect(publication_rows(*shared_context, "other_namespace") == independent_rows,
               "original namespace replay changed independent metadata");
    }
    {
        MdbxArtifactCatalog reopened(options(tree));
        const auto body = reopened.read_body(first_request.binding_id);
        expect(body.status == ArtifactCatalogStatus::Ok && body.bytes == first_request.body,
               "reopen lost Raw catalog body");
    }

    for(const auto point : {ArtifactCatalogFaultPoint::BeforeIntent,
                            ArtifactCatalogFaultPoint::AfterIntent,
                            ArtifactCatalogFaultPoint::BeforeCasPublication,
                            ArtifactCatalogFaultPoint::AfterCasPublication,
                            ArtifactCatalogFaultPoint::BeforeCatalogCommit,
                            ArtifactCatalogFaultPoint::AfterCatalogCommit,
                            ArtifactCatalogFaultPoint::BeforeReceiptFinalization}) {
        TempTree recovery_tree("recovery");
        const bool reserved = point != ArtifactCatalogFaultPoint::BeforeIntent;
        const bool cas_published = point == ArtifactCatalogFaultPoint::AfterCasPublication ||
                                   point == ArtifactCatalogFaultPoint::BeforeCatalogCommit ||
                                   point == ArtifactCatalogFaultPoint::AfterCatalogCommit ||
                                   point == ArtifactCatalogFaultPoint::BeforeReceiptFinalization;
        const bool catalog_published = point == ArtifactCatalogFaultPoint::AfterCatalogCommit ||
                                       point == ArtifactCatalogFaultPoint::BeforeReceiptFinalization;
        {
            auto fault_options = options(recovery_tree);
            const auto context = MdbxStorageContext::open(fault_options.path);
            fault_options.context = context;
            std::optional<ArtifactCatalogFaultPoint> reached;
            fault_options.fault_injector = [&](ArtifactCatalogFaultPoint actual) {
                if(actual != point) return;
                reached = actual;
                throw PublicationInterrupted{};
            };
            MdbxArtifactCatalog faulty(std::move(fault_options));
            expect_interrupted(faulty, first_request);
            expect(reached == point, "selected artifact fault point was not reached");

            const auto rows = publication_rows(*context);
            expect(rows[0].size() == static_cast<std::size_t>(catalog_published) &&
                       rows[1].size() == static_cast<std::size_t>(catalog_published) &&
                       rows[2].size() == static_cast<std::size_t>(catalog_published) &&
                       rows[3].size() == static_cast<std::size_t>(reserved) &&
                       rows[4].empty(),
                   "interrupted stage committed unexpected Catalog rows before replay");
            if(reserved)
                expect(rows[3][0].first == first_request.binding_id.value() &&
                           !rows[3][0].second.empty() &&
                           rows[3][0].second.back() == (catalog_published ? '\1' : '\0'),
                       "interrupted stage committed the wrong reservation phase");
            const auto body = faulty.raw_cas().probe(artifact_id_for(first_request.body));
            expect(body.status == (cas_published ? RawBlobStatus::Ok : RawBlobStatus::NotFound),
                   "interrupted stage committed unexpected CAS state before replay");
        }
        MdbxArtifactCatalog recovered(options(recovery_tree));
        if(!cas_published) {
            const auto retried = recovered.ingest(first_request);
            expect(retried.status == ArtifactCatalogStatus::Ok,
                   "pending intent could not be retried after pre-CAS failure");
        }
        const auto binding = recovered.read_binding_metadata(first_request.binding_id);
        expect(binding.status == ArtifactCatalogStatus::Ok && binding.record &&
                   binding.record->receipt_finalized,
               "replay did not produce the finalized receipt");
        const auto body = recovered.read_body(first_request.binding_id);
        expect(body.status == ArtifactCatalogStatus::Ok && body.bytes == first_request.body,
               (std::string{"interrupted Raw publication did not recover at point "} +
                std::to_string(static_cast<int>(point))).c_str());
    }

    TempTree corruption_tree("corrupt");
    std::filesystem::path corrupt_path;
    {
        MdbxArtifactCatalog catalog(options(corruption_tree));
        const auto published = catalog.ingest(first_request);
        expect(published.status == ArtifactCatalogStatus::Ok && published.record,
               "corruption fixture setup failed");
        corrupt_path = catalog.raw_cas().root() / "sha256" /
            published.record->artifact.id.value().substr(7, 2) /
            (published.record->artifact.id.value().substr(7) + ".raw");
        std::ofstream output(corrupt_path, std::ios::binary | std::ios::trunc);
        output << "tampered";
    }
    {
        MdbxArtifactCatalog reopened(options(corruption_tree));
        const auto body = reopened.read_body(first_request.binding_id);
        expect(body.status == ArtifactCatalogStatus::Corrupt,
               "corrupt Raw body was accepted by catalog read");
        std::error_code error;
        std::filesystem::remove(corrupt_path, error);
        expect(!error, "failed to remove CAS body for missing-body control");
        expect(reopened.read_body(first_request.binding_id).status == ArtifactCatalogStatus::NotFound,
               "missing Raw body did not return NotFound");
    }

    TempTree bounded_tree("bounded");
    auto bounded_options = options(bounded_tree);
    bounded_options.max_full_body_bytes = 4;
    {
        MdbxArtifactCatalog catalog(std::move(bounded_options));
        expect(catalog.ingest(first_request).status == ArtifactCatalogStatus::Ok,
               "bounded fixture setup failed");
        expect(catalog.read_body(first_request.binding_id).status ==
                   ArtifactCatalogStatus::InvalidArgument,
               "oversized full-body materialization was not rejected");
        const auto range = catalog.read_body_range(first_request.binding_id, 0, 4);
        expect(range.status == ArtifactCatalogStatus::Ok && range.bytes == first_request.body.substr(0, 4),
               "bounded range read failed");
        expect(catalog.read_body_range(first_request.binding_id, 1000, 1).status ==
                   ArtifactCatalogStatus::InvalidArgument,
               "out-of-range body read was accepted");
    }

    TempTree geometry_tree("geometry");
    auto geometry_options = options(geometry_tree);
    mdbxc::Config geometry;
    geometry.pathname = geometry_options.path;
    geometry.no_subdir = true;
    geometry.max_dbs = 32;
    geometry.page_size = 256;
    geometry_options.context = MdbxStorageContext::attach(mdbxc::Connection::create(geometry));
    auto geometry_request = request("geometry-limited");
    geometry_request.source_revision_id = SourceRevisionId(std::string(64, 'r'));
    geometry_request.binding_id = ArtifactBindingId(std::string(64, 'b'));
    const auto native_key_limit = mdbx_env_get_maxkeysize_ex(
        geometry_options.context->connection()->env_handle(), MDBX_DB_DEFAULTS);
    expect(native_key_limit >= 80 && native_key_limit < 144,
           "small-page fixture did not produce the expected native key geometry");
    auto exact_limit = request("at native limit");
    exact_limit.source_revision_id = SourceRevisionId("r");
    exact_limit.binding_id = ArtifactBindingId(
        std::string(static_cast<std::size_t>(native_key_limit) - 17U, 'b'));
    {
        MdbxArtifactCatalog catalog(geometry_options);
        expect(catalog.ingest(exact_limit).status == ArtifactCatalogStatus::Ok,
               "catalog rejected a composite key at the exact native limit");
        auto over_limit = exact_limit;
        over_limit.binding_id = ArtifactBindingId(exact_limit.binding_id.value() + "b");
        over_limit.body = "a byte beyond the limit";
        const auto before_geometry_refusals = publication_rows(*geometry_options.context);
        for(const auto& refused : {geometry_request, over_limit}) {
            const auto result = catalog.ingest(refused);
            expect(result.status == ArtifactCatalogStatus::InvalidArgument &&
                       result.diagnostic.find(std::to_string(native_key_limit)) != std::string::npos,
                   "catalog did not report the native key limit for an oversized key");
            expect(catalog.raw_cas().probe(artifact_id_for(refused.body)).status == RawBlobStatus::NotFound,
                   "geometry refusal published CAS bytes");
        }
        expect(publication_rows(*geometry_options.context) == before_geometry_refusals,
               "geometry refusal changed catalog metadata or left a pending intent");
    }
    {
        MdbxArtifactCatalog reopened(geometry_options);
        expect(reopened.read_binding(geometry_request.binding_id).status == ArtifactCatalogStatus::NotFound &&
                   reopened.read_body(exact_limit.binding_id).bytes == exact_limit.body,
               "geometry refusal affected a previously published record after reopen");
        expect(reopened.ingest(first_request).status == ArtifactCatalogStatus::Ok,
               "valid ingest failed after geometry refusal and reopen");
    }

    TempTree boundary_tree("boundary");
    auto boundary_options = options(boundary_tree);
    mdbxc::Config boundary_config;
    boundary_config.pathname = boundary_options.path;
    boundary_config.no_subdir = true;
    boundary_config.max_dbs = 32;
    boundary_config.page_size = 4096;
    boundary_options.context = MdbxStorageContext::attach(mdbxc::Connection::create(boundary_config));
    auto opaque_revision = SourceRevisionId(std::string{"\0\xff", 2U});
    {
        MdbxArtifactCatalog catalog(boundary_options);
        expect(catalog.ingest(geometry_request).status == ArtifactCatalogStatus::Ok,
               "the 64/64-byte identity pair failed on 4 KiB pages");
        for(const auto length : {254U, 255U, 256U}) {
            auto boundary = request("boundary-" + std::to_string(length));
            boundary.source_revision_id = SourceRevisionId("boundary@" + std::to_string(length));
            boundary.binding_id = ArtifactBindingId(std::string(length, static_cast<char>('a' + (length % 3))));
            expect(catalog.ingest(boundary).status == ArtifactCatalogStatus::Ok,
                   "boundary binding ingest failed");
            expect(catalog.read_binding(boundary.binding_id).status == ArtifactCatalogStatus::Ok,
                   "boundary point read failed");
            const auto listed = catalog.read_source_revision_bindings(boundary.source_revision_id);
            expect(listed.status == ArtifactCatalogStatus::Ok && listed.records.size() == 1U,
                   "source revision enumeration lost a boundary binding");
            expect(catalog.read_source_revision(boundary.source_revision_id).status ==
                       ArtifactCatalogStatus::Ok,
                   "single boundary binding was not uniquely readable");
        }
        auto short_binding = first_request;
        short_binding.source_revision_id = SourceRevisionId("boundary@255");
        short_binding.role = "second_role";
        expect(catalog.ingest(short_binding).status == ArtifactCatalogStatus::Ok &&
                   catalog.read_source_revision(short_binding.source_revision_id).status == ArtifactCatalogStatus::Conflict,
               "mixed-length bindings did not make the convenience lookup ambiguous");

        // The trailing 0xff must carry into its predecessor in the exclusive
        // successor. The adjacent revision is exactly that successor prefix.
        auto opaque = first_request;
        opaque.source_revision_id = opaque_revision;
        opaque.binding_id = ArtifactBindingId(std::string(255U, '\xff'));
        expect(catalog.ingest(opaque).status == ArtifactCatalogStatus::Ok,
               "opaque binary boundary binding failed");
        auto adjacent = opaque;
        adjacent.source_revision_id = SourceRevisionId(std::string{"\1\0", 2U});
        adjacent.binding_id = ArtifactBindingId(std::string{"\xff\0", 2U});
        expect(catalog.ingest(adjacent).status == ArtifactCatalogStatus::Ok,
               "adjacent opaque source revision failed");
    }
    {
        MdbxArtifactCatalog reopened(boundary_options);
        const auto opaque = reopened.read_source_revision_bindings(opaque_revision);
        expect(opaque.status == ArtifactCatalogStatus::Ok && opaque.records.size() == 1U &&
                   opaque.records.front().binding.id == ArtifactBindingId(std::string(255U, '\xff')),
               "exclusive prefix range crossed the adjacent opaque source revision after reopen");
        const auto ambiguous = reopened.read_source_revision_bindings(SourceRevisionId("boundary@255"));
        expect(ambiguous.status == ArtifactCatalogStatus::Ok && ambiguous.records.size() == 2U,
               "reopen lost the 255-byte binding or included an adjacent revision");

        const SourceRevisionId revision("boundary@255");
        std::string malformed_key(8U, '\0');
        malformed_key.front() = static_cast<char>(revision.value().size());
        malformed_key += revision.value();
        CatalogTable revisions(boundary_options.context->connection(),
                               "raw_catalog_test_artifact_revisions");
        revisions.insert_or_assign(malformed_key, "binding-A-1");
        bool rejected = false;
        try {
            static_cast<void>(reopened.read_source_revision_bindings(revision));
        } catch(const std::runtime_error& error) {
            rejected = std::string_view(error.what()) ==
                "artifact revision index key has no binding suffix";
        }
        expect(rejected, "malformed exact-prefix row hid valid revision bindings");
    }

    // Model a legacy phase-0 intent whose independent key fits at the
    // small page size but whose eventual composite key cannot be published.
    {
        auto legacy = geometry_request;
        legacy.binding_id = ArtifactBindingId(std::string(64U, 'L'));
        auto fault_options = boundary_options;
        fault_options.fault_injector = [](ArtifactCatalogFaultPoint point) {
            if(point == ArtifactCatalogFaultPoint::AfterIntent) throw PublicationInterrupted{};
        };
        MdbxArtifactCatalog normal_geometry(std::move(fault_options));
        expect_interrupted(normal_geometry, legacy);
        CatalogTable large_intents(boundary_options.context->connection(), "raw_catalog_test_artifact_intents");
        const auto legacy_intent = large_intents.find(legacy.binding_id.value());
        expect(legacy_intent.has_value(), "legacy geometry fixture did not prepare a durable intent");

        CatalogTable small_intents(geometry_options.context->connection(), "raw_catalog_test_artifact_intents");
        small_intents.insert_or_assign(legacy.binding_id.value(), *legacy_intent);
        const auto before = publication_rows(*geometry_options.context);
        bool refused = false;
        try {
            MdbxArtifactCatalog reopened(geometry_options);
        } catch(const std::runtime_error& error) {
            const std::string message(error.what());
            refused = message.find("key requires 144 bytes") != std::string::npos &&
                      message.find("intent preserved for owner inspection") != std::string::npos;
        }
        expect(refused && publication_rows(*geometry_options.context) == before,
               "legacy impossible intent was not diagnosed and preserved on reopen");
    }

    TempTree foreign_tree("foreign");
    const auto foreign_file = foreign_tree.root / "keep.txt";
    {
        std::ofstream output(foreign_file, std::ios::binary);
        output << "must survive";
    }
    {
        TempTree owner_tree("owner");
        static_cast<void>(owner_tree);
    }
    expect(std::filesystem::is_regular_file(foreign_file),
           "test workspace cleanup removed a foreign workspace");

    std::cout << "MDBX artifact catalog: PASS\n";
    return 0;
}
