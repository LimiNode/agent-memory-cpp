#include <agent_memory/infrastructure/mdbx/MdbxArtifactCatalog.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

namespace {
namespace am = agent_memory;

void expect(bool condition, const char* message) {
    if(!condition) throw std::runtime_error(message);
}

am::MdbxArtifactCatalogOptions options(const std::filesystem::path& root) {
    am::MdbxArtifactCatalogOptions value;
    value.path = (root / "catalog.mdbx").string();
    value.table_prefix = "compete_catalog";
    value.raw_cas_root = root / "cas";
    return value;
}

am::ArtifactCatalogIngestRequest request(bool original) {
    am::ArtifactCatalogIngestRequest value;
    value.source_revision_id = am::SourceRevisionId{"exact-resource@1"};
    value.binding_id = am::ArtifactBindingId{"one-qualified-binding"};
    value.role = "retained-evidence";
    value.retention = am::ArtifactRetentionClass::SourceOriginal;
    value.body = original ? std::string("a\0\xff", 3) : std::string("b\0\xff", 3);
    return value;
}

void touch(const std::filesystem::path& path) {
    std::ofstream marker(path, std::ios::binary);
    expect(static_cast<bool>(marker), "cannot publish deterministic test marker");
}

void wait_for(const std::filesystem::path& path) {
    using namespace std::chrono_literals;
    const auto deadline = std::chrono::steady_clock::now() + 8s;
    while(!std::filesystem::is_regular_file(path)) {
        if(std::chrono::steady_clock::now() >= deadline) throw std::runtime_error("test marker timeout");
        std::this_thread::sleep_for(5ms);
    }
}
} // namespace

int main(int argc, char** argv) try {
    expect(argc == 4, "usage: catalog_receipt_test <mode> <scenario> <root>");
    const std::string_view mode = argv[1], scenario = argv[2];
    expect(scenario == "same" || scenario == "different" || scenario == "different-pending", "unknown fixture scenario");
    const std::filesystem::path root = argv[3];
    expect(std::filesystem::is_directory(root), "missing test fixture root");
    auto config = options(root);
    if(mode == "pending") {
        // Test-only view before constructor recovery, which removes this row.
        auto context = am::MdbxStorageContext::open(config.path);
        mdbxc::KeyValueTable<std::string, std::string> intents(
            context->connection(), "compete_catalog_artifact_intents");
        auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto row = intents.find(request(true).binding_id.value(), txn);
        if(!row) std::cout << "absent";
        else std::cout << am::artifact_id_for_digest({am::BlobDigestAlgorithm::Sha256, am::sha256(*row)}).value();
        return 0;
    }
    auto shared = am::MdbxStorageContext::open(config.path);
    config.context = shared;
    if(mode == "winner") {
        config.fault_injector = [&](am::ArtifactCatalogFaultPoint point) {
            if(point == am::ArtifactCatalogFaultPoint::BeforeIntent) {
                touch(root / "winner-before-intent");
                wait_for(root / "loser-before-intent");
            } else if(scenario == "different-pending" && point == am::ArtifactCatalogFaultPoint::AfterIntent) {
                std::_Exit(91);
            } else if(point == am::ArtifactCatalogFaultPoint::BeforeReceiptFinalization) {
                // A binding and the original intent are committed, but its
                // catalog receipt has not been finalized or acknowledged.
                std::_Exit(91);
            }
        };
    } else if(mode == "loser") {
        config.fault_injector = [&](am::ArtifactCatalogFaultPoint point) {
            if(point == am::ArtifactCatalogFaultPoint::BeforeIntent) {
                touch(root / "loser-before-intent");
                wait_for(root / "winner-terminated");
            }
        };
    }
    am::MdbxArtifactCatalog catalog(std::move(config));
    if(mode == "winner" || mode == "loser") {
        const auto input = request(mode == "winner" || scenario == "same");
        try {
            const auto admitted = catalog.ingest(input);
            if(mode == "winner") throw std::logic_error("winner did not terminate at requested point");
            if(scenario == "same" || scenario == "different-pending") {
                expect(admitted.status == am::ArtifactCatalogStatus::Ok && admitted.record &&
                       admitted.record->receipt_finalized, "contender did not complete the expected exact publication");
            } else {
                expect(admitted.status == am::ArtifactCatalogStatus::Conflict,
                       "different known binding did not return Conflict");
            }
        } catch(const std::runtime_error& error) {
            if(mode == "loser" && scenario == "different" &&
               std::string_view(error.what()) == "artifact binding identity conflict") {
                // Characterization, not acceptance. The race currently
                // overwrites a pending intent before surfacing this exception.
                std::cout << "different stale contender raised artifact binding identity conflict\n";
                return 92;
            }
            throw;
        }
        return 0;
    }
    expect(mode == "verify", "unknown fixture mode");
    const bool first = scenario != "different-pending";
    const auto original = request(first);
    const auto recovered = catalog.read_binding_metadata(original.binding_id);
    expect(recovered.status == am::ArtifactCatalogStatus::Ok && recovered.record &&
           recovered.record->receipt_finalized && recovered.record->binding.source_revision_id == original.source_revision_id,
           "fresh recovery did not restore the expected finalized catalog evidence");
    const auto body = catalog.read_body(original.binding_id);
    expect(body.status == am::ArtifactCatalogStatus::Ok && body.bytes == original.body,
           "retained catalog body bytes differ from the observed winning proposal");
    const auto idempotent = catalog.ingest(original);
    expect(idempotent.status == am::ArtifactCatalogStatus::Ok && idempotent.record &&
           idempotent.record->artifact.id == recovered.record->artifact.id,
           "original exact proposal did not replay the same artifact");
    expect(catalog.ingest(request(!first)).status == am::ArtifactCatalogStatus::Conflict,
           "fresh differing request did not return Conflict");
    auto other_options = options(root);
    other_options.context = shared;
    other_options.table_prefix = "other_catalog_owner";
    other_options.raw_cas_root = root / "other-cas";
    am::MdbxArtifactCatalog other_owner(std::move(other_options));
    expect(other_owner.read_binding_metadata(original.binding_id).status == am::ArtifactCatalogStatus::NotFound,
           "first owner binding leaked into the second prefix");
    expect(other_owner.ingest(request(!first)).status == am::ArtifactCatalogStatus::Ok &&
           catalog.read_body(original.binding_id).bytes == original.body,
           "independent owner publication changed the original binding");
    return 0;
} catch(const std::exception& error) {
    std::cerr << "catalog competing receipt fixture: " << error.what() << '\n';
    return 1;
}
