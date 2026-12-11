// Test-only schedule over two real catalog instances and a shared pinned context.
#include <agent_memory/infrastructure/mdbx/MdbxArtifactCatalog.hpp>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace agent_memory;
struct Stopped {};
int main(int argc, char** argv) {
    if (argc != 2) throw std::invalid_argument("supply a new directory");
    const auto root = std::filesystem::absolute(argv[1]);
    if (!std::filesystem::create_directory(root)) throw std::runtime_error("expected new directory");
    MdbxArtifactCatalogOptions common;
    common.path = (root / "data").string();
    common.raw_cas_root = root / "cas";
    common.context = MdbxStorageContext::open(common.path);
    ArtifactCatalogIngestRequest x;
    x.source_revision_id = SourceRevisionId("R1");
    x.binding_id = ArtifactBindingId("B1");
    x.role = "source_original";
    x.body = "first";
    auto y = x;
    y.body = "second";
    auto a = common;
    a.fault_injector = [](ArtifactCatalogFaultPoint p) {
        if (p == ArtifactCatalogFaultPoint::AfterIntent) throw Stopped{};
    };
    MdbxArtifactCatalog first(a);
    bool committed = false;
    auto b = common;
    b.fault_injector = [&](ArtifactCatalogFaultPoint p) {
        if (p != ArtifactCatalogFaultPoint::BeforeIntent) return;
        try {
            (void)first.ingest(x);
        } catch (const Stopped&) {
            committed = true;
        }
    };
    MdbxArtifactCatalog second(b);
    auto stale = second.ingest(y);
    if (!committed) throw std::runtime_error("schedule was not exercised");
    auto original = first.ingest(x);
    const auto body = second.read_body(x.binding_id);
    if (body.status != ArtifactCatalogStatus::Ok) throw std::runtime_error("no verified body");
    std::cout << "first_intent_committed=" << committed
              << " stale_contender_accepted=" << (stale.status == ArtifactCatalogStatus::Ok)
              << " original_replay_conflict=" << (original.status == ArtifactCatalogStatus::Conflict)
              << " stored=" << body.bytes << '\n';
    return stale.status == ArtifactCatalogStatus::Conflict &&
           original.status == ArtifactCatalogStatus::Ok && body.bytes == x.body ? 0 : 1;
}
