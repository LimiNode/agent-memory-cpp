#include <agent_memory/infrastructure/mdbx/MdbxRecoveryArtifactHolds.hpp>
#include <agent_memory/domain/Sha256.hpp>

#include <mdbx_containers/common.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
void expect(bool value, const char* message) {
    if(!value) throw std::runtime_error(message);
}

struct TempTree final {
    TempTree() {
        const auto parent = std::filesystem::absolute(std::filesystem::temp_directory_path());
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = parent / ("agent-memory-recovery-holds-" + std::to_string(stamp));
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

std::shared_ptr<agent_memory::MdbxStorageContext> host_context(const std::filesystem::path& root) {
    mdbxc::Config config;
    config.pathname = (root / "shared.mdbx").string();
    config.no_subdir = true;
    config.relative_to_exe = false;
    config.max_dbs = 32;
    config.page_size = 4096;
    auto connection = mdbxc::Connection::create(config);
    const auto key_limit = mdbx_env_get_maxkeysize_ex(connection->env_handle(), MDBX_DB_DEFAULTS);
    std::cout << "4096-byte pages: native key limit " << key_limit << " bytes\n";
    expect(key_limit >= 775, "pinned host does not support the largest hold key");
    return agent_memory::MdbxStorageContext::attach(std::move(connection));
}

agent_memory::RecoveryArtifactHoldOptions hold_options() {
    agent_memory::RecoveryArtifactHoldOptions options;
    options.logical_catalog = {"test", "local", "raw", "catalog", {}, {std::uint64_t{1}}};
    options.catalog_incarnation.back() = 1;
    options.verify_release = [](const auto& publication, const auto& ref, auto evidence) {
        return evidence == ref.scope + ":" + ref.obligation + ":" + publication.artifact_id.value();
    };
    return options;
}

agent_memory::ArtifactCatalogIngestRequest original_request() {
    using namespace agent_memory;
    ArtifactCatalogIngestRequest request;
    request.source_revision_id = SourceRevisionId("source@1");
    request.binding_id = ArtifactBindingId("binding@1");
    request.role = "recovery";
    request.retention = ArtifactRetentionClass::SourceOriginal;
    request.body = std::string("binary\0payload\xff", 15);
    return request;
}

// Test-only artifact.v1 row mutation: replace the final little-endian size,
// not the artifact digest or the immutable binding and receipt identities.
void set_catalog_size(const agent_memory::MdbxArtifactCatalogOptions& options,
                      const agent_memory::ArtifactId& artifact, std::uint64_t size) {
    mdbxc::KeyValueTable<std::string, std::string> artifacts(
        options.context->connection(), options.table_prefix + "_artifact_artifacts");
    auto txn = options.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    auto row = artifacts.find(artifact.value(), txn);
    expect(row && row->size() >= 8 && row->find("agent_memory.artifact.v1") != std::string::npos,
           "test mutation requires a catalog artifact.v1 row");
    for(unsigned i = 0; i != 8; ++i)
        (*row)[row->size() - 8 + i] = static_cast<char>((size >> (8 * i)) & 0xffU);
    artifacts.insert_or_assign(artifact.value(), *row, txn);
    txn.commit();
}

std::filesystem::path cas_path(const agent_memory::FileRawBlobStore& cas,
                               const agent_memory::ArtifactId& artifact) {
    const auto hex = artifact.value().substr(7);
    return cas.root() / "sha256" / hex.substr(0, 2) / (hex + ".raw");
}

enum class BodyFixture { Intact, Missing, WrongDigest };

bool exact_size_case(const char* label, std::string body, std::uint64_t declared,
                     std::uint64_t budget, BodyFixture fixture, agent_memory::RecoveryHoldStatus expected) {
    using namespace agent_memory;
    TempTree tree;
    auto request = original_request();
    request.body = std::move(body);
    const auto actual = request.body.size();
    MdbxArtifactCatalogOptions options;
    options.table_prefix = "holds_size";
    options.raw_cas_root = tree.root / "cas";
    const RecoveryArtifactHoldRef ref{request.binding_id, "workflow-a", "required-body"};
    const BlobDigest digest{BlobDigestAlgorithm::Sha256, sha256(request.body)};
    const auto artifact_id = artifact_id_for_digest(digest);
    auto observed = RecoveryHoldStatus::Unavailable;
    std::uint64_t reservation_revision = 0;
    {
        options.context = host_context(tree.root);
        MdbxArtifactCatalog catalog(options);
        MdbxRecoveryArtifactHolds holds(catalog, hold_options(), RecoveryHoldOpenMode::CreateOnly);
        // Make a normally sealed reservation with the incorrect declaration
        // before publication. No corruption or checksum bypass in holds DBI.
        const auto reserved = holds.reserve(ref, request.source_revision_id, digest, declared);
        expect(reserved.status == RecoveryHoldStatus::Ok && reserved.hold && reserved.publication &&
               reserved.publication->size_bytes == declared, "declared-size reservation setup failed");
        reservation_revision = reserved.hold->reservation_revision;
        const auto stored = catalog.ingest(request);
        expect(stored.status == ArtifactCatalogStatus::Ok && stored.record && stored.record->receipt_finalized,
               "catalog publication setup failed");
        if(actual != declared) set_catalog_size(options, artifact_id, declared);
        const auto metadata = catalog.read_binding_metadata(ref.binding_id);
        expect(metadata.status == ArtifactCatalogStatus::Ok && metadata.record && metadata.record->receipt_finalized &&
               metadata.record->artifact.size_bytes == declared && metadata.record->artifact.id == artifact_id,
               "catalog and hold sizes/identities did not agree as intended");
        const auto physical = catalog.raw_cas().probe(artifact_id);
        expect(physical.status == RawBlobStatus::Ok && physical.metadata && physical.metadata->size_bytes == actual,
               "physical CAS SHA-256 or independent size proof did not match test data");

        const auto path = cas_path(catalog.raw_cas(), artifact_id);
        if(fixture == BodyFixture::Missing) {
            expect(std::filesystem::remove(path), "could not remove synthetic CAS object");
        } else if(fixture == BodyFixture::WrongDigest) {
            std::ofstream corrupt(path, std::ios::binary | std::ios::trunc);
            corrupt << std::string(actual, 'x');
            corrupt.close();
            expect(static_cast<bool>(corrupt), "could not alter synthetic CAS bytes");
        }

        const auto result = holds.finalize(ref, budget);
        observed = result.status;
        expect(observed == RecoveryHoldStatus::Ok || (!result.publication && !result.hold),
               "failed verification exposed publication evidence");
    }
    options.context.reset();
    options.context = host_context(tree.root);
    MdbxArtifactCatalog catalog(options);
    MdbxRecoveryArtifactHolds reopened(catalog, hold_options(), RecoveryHoldOpenMode::ExistingOnly);
    const auto retained = reopened.read(ref);
    expect(retained.status == RecoveryHoldStatus::Ok && retained.publication && retained.hold &&
           retained.hold->reservation_revision == reservation_revision && retained.publication->size_bytes == declared,
           "fresh context did not retain the exact reservation");
    const auto finalized = expected == RecoveryHoldStatus::Ok;
    const bool match = observed == expected &&
        retained.publication->state == (finalized ? RecoveryPublicationState::Finalized : RecoveryPublicationState::Pending) &&
        retained.hold->state == (finalized ? RecoveryHoldState::Active : RecoveryHoldState::Pending) &&
        (retained.publication->revision != 0) == finalized;
    std::cout << label << ": status=" << static_cast<int>(observed) << " expected=" << static_cast<int>(expected)
              << " reopened publication=" << static_cast<int>(retained.publication->state)
              << " hold=" << static_cast<int>(retained.hold->state) << (match ? " PASS\n" : " FAIL\n");
    return match;
}

int exact_size_matrix() {
    using namespace agent_memory;
    const auto binary = original_request().body;
    const auto n = binary.size();
    // Keep each assertion independent so the old backend's full diagnostic
    // matrix is observable, even when earlier controls confirm a defect.
    const bool short_claim = exact_size_case("under-declared", binary, n - 1, n + 4, BodyFixture::Intact, RecoveryHoldStatus::Corrupt);
    const bool long_claim = exact_size_case("over-declared", binary, n + 1, n + 4, BodyFixture::Intact, RecoveryHoldStatus::Corrupt);
    const bool zero_claim = exact_size_case("zero-declared nonempty", binary, 0, n + 4, BodyFixture::Intact, RecoveryHoldStatus::Corrupt);
    const bool empty = exact_size_case("exact empty at zero budget", {}, 0, 0, BodyFixture::Intact, RecoveryHoldStatus::Ok);
    const bool exact = exact_size_case("exact-fit", binary, n, n, BodyFixture::Intact, RecoveryHoldStatus::Ok);
    const bool budget = exact_size_case("minus-one budget", binary, n, n - 1, BodyFixture::Intact, RecoveryHoldStatus::VerificationBudgetExceeded);
    const bool missing = exact_size_case("missing", binary, n, n, BodyFixture::Missing, RecoveryHoldStatus::NotFound);
    const bool corrupt = exact_size_case("wrong digest", binary, n, n, BodyFixture::WrongDigest, RecoveryHoldStatus::Corrupt);
    const bool empty_missing = exact_size_case("missing empty at zero budget", {}, 0, 0, BodyFixture::Missing, RecoveryHoldStatus::NotFound);
    return short_claim && long_claim && zero_claim && empty && exact && budget && missing && corrupt && empty_missing ? 0 : 1;
}

int process_lane(std::string_view stage, const std::filesystem::path& root, bool replay) {
    using namespace agent_memory;
    auto context = host_context(root);
    MdbxArtifactCatalogOptions catalog_options;
    catalog_options.context = context;
    catalog_options.table_prefix = "holds_process";
    catalog_options.raw_cas_root = root / "cas";
    if(!replay) {
        catalog_options.fault_injector = [&](ArtifactCatalogFaultPoint point) {
            if((stage == "cas" && point == ArtifactCatalogFaultPoint::AfterCasPublication) ||
               (stage == "catalog" && point == ArtifactCatalogFaultPoint::BeforeReceiptFinalization))
                std::_Exit(91);
        };
    }
    MdbxArtifactCatalog catalog(std::move(catalog_options));
    MdbxRecoveryArtifactHolds holds(catalog, hold_options(),
        replay ? RecoveryHoldOpenMode::ExistingOnly : RecoveryHoldOpenMode::CreateOnly);
    const auto request = original_request();
    const RecoveryArtifactHoldRef ref{request.binding_id, "workflow-a", "intent-1"};
    const BlobDigest digest{BlobDigestAlgorithm::Sha256, sha256(request.body)};
    const auto reserve = [&] { return holds.reserve(ref, request.source_revision_id, digest, request.body.size()); };
    const auto finalize = [&] { return holds.finalize(ref, request.body.size()); };
    const std::string receipt = "workflow-a:intent-1:" + artifact_id_for_digest(digest).value();
    if(!replay) {
        expect(reserve().status == RecoveryHoldStatus::Ok, "child could not reserve");
        if(stage == "reservation") std::_Exit(91);
        expect(catalog.ingest(request).status == ArtifactCatalogStatus::Ok, "child could not ingest");
        expect(finalize().status == RecoveryHoldStatus::Ok, "child could not finalize");
        if(stage == "finalize") std::_Exit(91);
        if(stage == "release") {
            expect(holds.release(ref, receipt).status == RecoveryHoldStatus::Ok, "child could not release");
            std::_Exit(91);
        }
        throw std::runtime_error("unexpected process phase");
    }

    const auto recovered = holds.read(ref);
    expect(recovered.status == RecoveryHoldStatus::Ok && recovered.hold, "fresh process lost the original hold");
    if(stage == "release") {
        expect(recovered.hold->state == RecoveryHoldState::Released && recovered.hold->release_receipt == receipt,
               "fresh process lost the committed release");
        expect(holds.release(ref, receipt).hold->release_revision == recovered.hold->release_revision,
               "release reconciliation was not read-only");
        return 0;
    }
    if(stage == "finalize") {
        expect(recovered.hold->state == RecoveryHoldState::Active && recovered.publication &&
               recovered.publication->state == RecoveryPublicationState::Finalized,
               "fresh process lost finalized publication evidence");
    } else {
        expect(recovered.hold->state == RecoveryHoldState::Pending, "fresh process saw an unverified active hold");
        if(stage == "reservation") {
            expect(finalize().status == RecoveryHoldStatus::NotFound, "the process invented CAS bytes");
            expect(catalog.ingest(request).status == ArtifactCatalogStatus::Ok, "fresh ingest failed");
        }
    }
    expect(reserve().hold->reservation_revision == recovered.hold->reservation_revision,
           "reservation replay assigned a different obligation revision");
    const auto final = finalize();
    expect(final.status == RecoveryHoldStatus::Ok && final.hold->state == RecoveryHoldState::Active,
           "fresh process failed exact recovery finalization");
    return 0;
}
} // namespace

int main(int argc, char** argv) try {
    using namespace agent_memory;
    if(argc == 2 && std::string_view(argv[1]) == "exact-size") return exact_size_matrix();
    if(argc == 4) return process_lane(argv[2], argv[3], std::string_view(argv[1]) == "replay");
    TempTree tree;
    auto context = host_context(tree.root);

    MdbxArtifactCatalogOptions catalog_options;
    catalog_options.context = context;
    catalog_options.table_prefix = "holds_catalog";
    catalog_options.raw_cas_root = tree.root / "cas";
    MdbxArtifactCatalog catalog(catalog_options);
    const auto request = original_request();
    BlobDigest digest;
    digest.value = sha256(request.body);

    auto options = hold_options();
    bool rejected = false;
    try { MdbxRecoveryArtifactHolds missing(catalog, options, RecoveryHoldOpenMode::ExistingOnly); }
    catch(const std::exception&) { rejected = true; }
    expect(rejected, "ExistingOnly initialized a missing recovery profile");
    MdbxRecoveryArtifactHolds holds(catalog, options, RecoveryHoldOpenMode::CreateOnly);
    const RecoveryArtifactHoldRef ref{request.binding_id, "workflow-a", "intent-1"};
    const auto reserve = [&](const auto& id) {
        return holds.reserve(id, request.source_revision_id, digest, request.body.size());
    };
    const auto reserved = reserve(ref);
    expect(reserved.status == RecoveryHoldStatus::Ok && reserved.hold &&
           reserved.hold->state == RecoveryHoldState::Pending, "reservation failed");
    expect(holds.read(ref).hold->state == RecoveryHoldState::Pending, "pending hold was not durable");
    expect(holds.finalize(ref, request.body.size()).status == RecoveryHoldStatus::NotFound,
           "finalize accepted absent CAS bytes");
    expect(holds.reserve(ref, SourceRevisionId("alien"), digest, request.body.size()).status == RecoveryHoldStatus::Conflict,
           "changed publication reservation was accepted");
    const auto ingested = catalog.ingest(request);
    expect(ingested.status == ArtifactCatalogStatus::Ok && ingested.record, "catalog ingest failed");
    expect(holds.finalize(ref, request.body.size() - 1).status == RecoveryHoldStatus::VerificationBudgetExceeded,
           "finalize ignored the verification budget");
    const auto finalized = holds.finalize(ref, request.body.size());
    expect(finalized.status == RecoveryHoldStatus::Ok && finalized.publication && finalized.hold &&
           finalized.publication->state == RecoveryPublicationState::Finalized &&
           finalized.hold->state == RecoveryHoldState::Active, "finalization failed");

    const auto replay = reserve(ref);
    expect(replay.status == RecoveryHoldStatus::Ok && replay.hold->state == RecoveryHoldState::Active,
           "idempotent hold replay failed");
    const RecoveryArtifactHoldRef second{request.binding_id, "workflow-b", "intent-2"};
    expect(reserve(second).status == RecoveryHoldStatus::Ok, "independent hold failed");
    expect(holds.finalize(second, request.body.size()).status == RecoveryHoldStatus::Ok,
           "independent hold finalization failed");
    const auto release_evidence = "workflow-a:intent-1:" + ingested.record->artifact.id.value();
    expect(holds.release(second, release_evidence).status == RecoveryHoldStatus::Conflict,
           "release accepted evidence for a different obligation");
    expect(holds.release(ref, release_evidence).status == RecoveryHoldStatus::Ok,
           "release failed");
    expect(reserve(ref).status == RecoveryHoldStatus::Conflict, "released obligation was reused");
    expect(holds.read(second).hold->state == RecoveryHoldState::Active,
           "releasing one hold released another");
    const auto incomplete = holds.report_unheld(1, 20000);
    expect(incomplete.status == RecoveryHoldStatus::VerificationBudgetExceeded && incomplete.unheld_publications.empty(),
           "incomplete report exposed liveness claims");
    const auto report = holds.report_unheld(8, 20000);
    expect(report.status == RecoveryHoldStatus::Ok && report.unheld_publications.empty(),
           "report-only liveness incorrectly reported a held publication");

    MdbxRecoveryArtifactHolds reopened(catalog, options, RecoveryHoldOpenMode::ExistingOnly);
    expect(reopened.read(ref).hold->state == RecoveryHoldState::Released &&
           reopened.read(second).hold->state == RecoveryHoldState::Active, "reopen lost hold states");
    rejected = false;
    try { MdbxRecoveryArtifactHolds duplicate(catalog, options, RecoveryHoldOpenMode::CreateOnly); }
    catch(const std::exception&) { rejected = true; }
    expect(rejected, "CreateOnly accepted an existing recovery profile");
    options.catalog_incarnation.back() = 2;
    rejected = false;
    try { MdbxRecoveryArtifactHolds wrong(catalog, options, RecoveryHoldOpenMode::ExistingOnly); }
    catch(const std::exception&) { rejected = true; }
    expect(rejected, "ExistingOnly accepted a foreign catalog incarnation");
    expect(holds.release(second, "workflow-b:intent-2:" + ingested.record->artifact.id.value()).status ==
               RecoveryHoldStatus::Ok, "final release failed");
    const auto unheld = holds.report_unheld(8, 20000);
    expect(unheld.status == RecoveryHoldStatus::Ok && unheld.unheld_publications.size() == 1 &&
           catalog.read_binding(request.binding_id).status == ArtifactCatalogStatus::Ok,
           "report-only view removed or lost the catalog object");

    // Independent physical accounting: one descriptor and one state, a
    // publication and both hold receipts. No partial liveness on refusal.
    mdbxc::KeyValueTable<std::string, std::string> raw(
        context->connection(), "holds_catalog_recovery_hold_exp1");
    std::vector<std::pair<std::string, std::string>> physical;
    raw.load(physical);
    std::uint64_t total = 0;
    for(const auto& row : physical) total += row.first.size() + row.second.size();
    expect(physical.size() == 5 && total != 0, "unexpected hold inventory");
    const auto exact = holds.report_unheld(physical.size(), total);
    expect(exact.status == RecoveryHoldStatus::Ok && exact.unheld_publications.size() == 1 &&
               exact.unheld_publications.front().binding_id == ref.binding_id, "exact inventory refused");
    for(const auto& refused : {holds.report_unheld(physical.size() - 1, total),
                               holds.report_unheld(physical.size(), total - 1)}) {
        expect(refused.status == RecoveryHoldStatus::VerificationBudgetExceeded &&
                   refused.unheld_publications.empty(), "partial hold inventory escaped");
    }

    const auto body_path = cas_path(catalog.raw_cas(), ingested.record->artifact.id);
    const RecoveryArtifactHoldRef third{request.binding_id, "workflow-c", "intent-3"};
    expect(reserve(third).status == RecoveryHoldStatus::Ok, "third reservation failed");
    std::ofstream corrupt(body_path, std::ios::binary | std::ios::trunc);
    corrupt << std::string(request.body.size(), 'x');
    corrupt.close();
    expect(holds.finalize(third, request.body.size()).status == RecoveryHoldStatus::Corrupt &&
           holds.read(third).hold->state == RecoveryHoldState::Pending,
           "a corrupt body activated or cleared its pending hold");

    catalog_options.table_prefix = "holds_small";
    MdbxArtifactCatalog small_catalog(catalog_options);
    auto small_options = hold_options();
    small_options.max_holds = 1;
    small_options.max_object_bytes = request.body.size();
    MdbxRecoveryArtifactHolds limited(small_catalog, small_options, RecoveryHoldOpenMode::CreateOnly);
    expect(limited.reserve(ref, request.source_revision_id, digest, request.body.size() + 1).status ==
               RecoveryHoldStatus::Capacity, "decoded object quota was ignored");
    expect(limited.reserve(ref, request.source_revision_id, digest, request.body.size()).status ==
               RecoveryHoldStatus::Ok, "boundary-sized object reservation failed");
    expect(limited.reserve(second, request.source_revision_id, digest, request.body.size()).status ==
               RecoveryHoldStatus::Capacity && limited.read(second).status == RecoveryHoldStatus::NotFound,
           "row quota failure left a partial obligation");
    const RecoveryArtifactHoldRef maximal{ArtifactBindingId(std::string(256, 'b')),
                                         std::string(256, 's'), std::string(256, 'o')};
    expect(reserve(maximal).status == RecoveryHoldStatus::Ok && holds.read(maximal).hold,
           "maximal 775-byte hold key did not round-trip");
    auto inventory = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    MDBX_dbi main_dbi = 0;
    MDBX_stat stats{};
    expect(mdbx_dbi_open(inventory.handle(), nullptr, MDBX_DB_DEFAULTS, &main_dbi) == MDBX_SUCCESS &&
           mdbx_dbi_stat(inventory.handle(), main_dbi, &stats, sizeof(stats)) == MDBX_SUCCESS &&
           stats.ms_entries == 14, "unexpected cohabiting catalog/overlay DBI inventory");
    return 0;
} catch(const std::exception& error) {
    std::cerr << "recovery artifact holds test: " << error.what() << '\n';
    return 1;
}
