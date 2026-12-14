#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxArtifactCatalog.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {
namespace am = agent_memory;
namespace fs = std::filesystem;

void require(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

void mark(const fs::path& path) {
    std::ofstream marker(path, std::ios::binary);
    require(static_cast<bool>(marker), "could not create phase marker");
}

void await_marker(const fs::path& path) {
    using namespace std::chrono_literals;
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while(!fs::is_regular_file(path)) {
        if(std::chrono::steady_clock::now() >= deadline)
            throw std::runtime_error("missing phase marker: " + path.filename().string());
        std::this_thread::sleep_for(5ms);
    }
}

am::ArtifactCatalogIngestRequest proposal(bool first) {
    am::ArtifactCatalogIngestRequest value;
    value.source_revision_id = am::SourceRevisionId{"exact-resource@1"};
    value.binding_id = am::ArtifactBindingId{"one-qualified-binding"};
    value.role = "retained-evidence";
    value.retention = am::ArtifactRetentionClass::SourceOriginal;
    value.body = first ? std::string("a\0\xff", 3) : std::string("b\0\xff", 3);
    return value;
}

void print_hex(std::string_view bytes) {
    constexpr char digits[] = "0123456789abcdef";
    for(unsigned char byte : bytes)
        std::cout << digits[byte >> 4U] << digits[byte & 15U];
}

void print_inventory(const std::shared_ptr<am::MdbxStorageContext>& context) {
    using Table = mdbxc::KeyValueTable<std::string, std::string>;
    const std::string_view names[]{"artifacts", "bindings", "revisions", "intents", "receipts"};
    std::vector<std::unique_ptr<Table>> tables;
    for(const auto name : names)
        tables.push_back(std::make_unique<Table>(
            context->connection(), "compete_catalog_artifact_" + std::string(name), MDBX_DB_DEFAULTS));
    auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    for(std::size_t i = 0; i < tables.size(); ++i) {
        std::vector<std::pair<std::string, std::string>> rows;
        tables[i]->load(rows, txn);
        for(const auto& row : rows) {
            std::cout << names[i] << ' ';
            print_hex(row.first);
            std::cout << ' ';
            print_hex(row.second);
            std::cout << '\n';
        }
    }
    txn.rollback();
}

void require_writer_owned(const am::MdbxStorageContext& context) {
    // This process cannot acquire the native writer while the other process
    // is paused at BeforeIntent. A process paused after a read-only check
    // (the pre-fix implementation) does not satisfy this witness.
    MDBX_txn* txn = nullptr;
    const auto status = mdbx_txn_begin(context.connection()->env_handle(), nullptr, MDBX_TXN_TRY, &txn);
    if(status == MDBX_SUCCESS) mdbx_txn_abort(txn);
    require(status == MDBX_BUSY, "BeforeIntent did not hold the native writer");
}

void require_original(am::MdbxArtifactCatalog& catalog, bool original) {
    const auto request = proposal(original);
    const auto binding = catalog.read_binding_metadata(request.binding_id);
    require(binding.status == am::ArtifactCatalogStatus::Ok && binding.record &&
                binding.record->receipt_finalized &&
                binding.record->binding.source_revision_id == request.source_revision_id,
            "finalized binding does not match the original proposal");
    const auto body = catalog.read_body(request.binding_id);
    require(body.status == am::ArtifactCatalogStatus::Ok && body.bytes == request.body,
            "finalized binding returned the wrong bytes");
}
} // namespace

int main(int argc, char** argv) try {
    require(argc == 5, "usage: catalog-process-test <mode> <scenario> <owner> <root>");
    const std::string_view mode = argv[1], scenario = argv[2];
    const bool original = std::string_view{argv[3]} == "a";
    const fs::path root = argv[4];
    require(fs::is_directory(root), "missing test root");
    am::MdbxArtifactCatalogOptions options;
    options.path = (root / "catalog.mdbx").string();
    options.raw_cas_root = root / "cas";
    options.table_prefix = "compete_catalog";
    options.context = am::MdbxStorageContext::open(options.path);
    const auto context = options.context;
    if(mode == "inventory") {
        print_inventory(context);
        return 0;
    }
    if(mode == "winner") {
        options.fault_injector = [&](am::ArtifactCatalogFaultPoint point) {
            using Point = am::ArtifactCatalogFaultPoint;
            if(point == Point::BeforeIntent) {
                mark(root / "writer-locked");
                await_marker(root / "commit-winner");
            } else if((scenario == "reserved" && point == Point::AfterIntent) ||
                      (scenario == "published" && point == Point::BeforeReceiptFinalization) ||
                      (scenario == "recovery" && point == Point::AfterCasPublication)) {
                std::_Exit(91);
            }
        };
    } else if(mode == "recovery") {
        const std::string worker(argv[3]);
        options.fault_injector = [&, worker](am::ArtifactCatalogFaultPoint point) {
            if(point != am::ArtifactCatalogFaultPoint::BeforeRecoveryCatalogTransition) return;
            mark(root / ("recovery-ready-" + worker));
            await_marker(root / ("recover-" + worker));
        };
    }
    am::MdbxArtifactCatalog catalog(std::move(options));
    if(mode == "contender") {
        mark(root / "contender-ready");
        await_marker(root / "writer-locked");
        require_writer_owned(*context);
        mark(root / "contention-observed");
        await_marker(root / "run-contender");
        auto different = proposal(!original);
        const auto result = catalog.ingest(different);
        if(result.status != am::ArtifactCatalogStatus::Conflict)
            throw std::runtime_error("different proposal returned status " +
                std::to_string(static_cast<unsigned>(result.status)) + ": " + result.diagnostic);
        const auto id = am::artifact_id_for_digest({am::BlobDigestAlgorithm::Sha256, am::sha256(different.body)});
        require(catalog.raw_cas().probe(id).status == am::RawBlobStatus::NotFound,
                "refused contender published its CAS body");
    } else if(mode == "winner") {
        static_cast<void>(catalog.ingest(proposal(original)));
        throw std::runtime_error("winner did not stop at the specified phase");
    } else if(mode == "replay") {
        require(catalog.ingest(proposal(original)).status == am::ArtifactCatalogStatus::Ok,
                "original proposal did not replay");
        require_original(catalog, original);
    } else if(mode != "recovery") {
        throw std::runtime_error("unknown process test mode");
    }
    return 0;
} catch(const std::exception& error) {
    std::cerr << "Catalog process fixture: " << error.what() << '\n';
    return 1;
}
