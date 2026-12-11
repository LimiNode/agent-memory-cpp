// Build separately with the reviewed MDBX-enabled library. Supply a new directory.
#include <agent_memory/infrastructure/mdbx/MdbxArtifactCatalog.hpp>

#include <mdbx_containers/common.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace agent_memory;
// The optional linker wrapper counts C++ stream update bytes for the two reads.
// GCC on Linux, amd64, libstdc++, no LTO. Omit -DCOUNT_BYTES and --wrap elsewhere.
#ifdef COUNT_BYTES
static std::size_t hashed;
extern "C" void __real__ZN12agent_memory17Sha256Accumulator6updateESt17basic_string_viewIcSt11char_traitsIcEE(
    Sha256Accumulator*, std::string_view);
extern "C" void __wrap__ZN12agent_memory17Sha256Accumulator6updateESt17basic_string_viewIcSt11char_traitsIcEE(
    Sha256Accumulator* acc, std::string_view bytes) {
    hashed += bytes.size();
    __real__ZN12agent_memory17Sha256Accumulator6updateESt17basic_string_viewIcSt11char_traitsIcEE(acc, bytes);
}
#endif

namespace {
MdbxArtifactCatalogOptions attached(const MdbxArtifactCatalogOptions& base) {
    auto opts = base;
    mdbxc::Config cfg;
    cfg.pathname = opts.path;
    cfg.max_dbs = kDefaultMdbxMaxDbs;
    cfg.page_size = 4096;
    opts.context = MdbxStorageContext::attach(mdbxc::Connection::create(cfg));
    return opts;
}

void require(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(what);
}

const char* name(ArtifactCatalogStatus s) {
    switch (s) {
    case ArtifactCatalogStatus::NotFound: return "NotFound";
    case ArtifactCatalogStatus::Conflict: return "Conflict";
    case ArtifactCatalogStatus::Ok: return "Ok";
    default: throw std::runtime_error("unexpected catalog status");
    }
}

ArtifactCatalogIngestRequest make_request(std::size_t length) {
    ArtifactCatalogIngestRequest r;
    r.source_revision_id = SourceRevisionId("R" + std::to_string(length));
    r.binding_id = ArtifactBindingId(std::string(length, 'B'));
    r.role = "source_original";
    r.bound_at_ms = 100;
    r.body.assign("a\0b", 3);
    return r;
}

bool enumerate(const MdbxArtifactCatalog& c, const ArtifactCatalogIngestRequest& q,
               std::size_t expected, const char* phase) {
    auto point = c.read_binding(q.binding_id);
    require(point.status == ArtifactCatalogStatus::Ok && point.record &&
            point.record->receipt_finalized && point.record->binding.id == q.binding_id,
            "point read or finalized receipt failed");
    auto rows = c.read_source_revision_bindings(q.source_revision_id);
    auto single = c.read_source_revision(q.source_revision_id);
    std::size_t matches = 0;
    for (const auto& row : rows.records) if (row.binding.id == q.binding_id) ++matches;
    std::cout << phase << " length=" << q.binding_id.value().size()
              << " point=Ok expected=" << expected << " got=" << rows.records.size()
              << " enumeration=" << name(rows.status) << " single=" << name(single.status)
              << " matches=" << matches << '\n';
    return rows.status == ArtifactCatalogStatus::Ok && rows.records.size() == expected &&
           matches == 1 && (expected == 1
               ? single.status == ArtifactCatalogStatus::Ok && single.record &&
                 single.record->binding.id == q.binding_id
               : single.status == ArtifactCatalogStatus::Conflict && !single.record);
}
}

int main(int argc, char** argv) {
    require(argc == 2, "supply a new directory");
    const auto root = std::filesystem::absolute(argv[1]);
    require(std::filesystem::create_directory(root), "directory must be new");
    MdbxArtifactCatalogOptions opts;
    opts.path = (root / "data.mdbx").string();
    opts.raw_cas_root = root / "cas";
    bool pass = true;
    {
        MdbxArtifactCatalog c(attached(opts));
        for (const auto len : {254, 255, 256}) {
            const auto q = make_request(len);
            require(c.ingest(q).status == ArtifactCatalogStatus::Ok, "first ingest failed");
            pass &= enumerate(c, q, 1, "one");
            auto q2 = q;
            q2.binding_id = ArtifactBindingId("S" + std::to_string(len));
            q2.role = "extracted_text";
            q2.body = "text";
            require(c.ingest(q2).status == ArtifactCatalogStatus::Ok, "second ingest failed");
            pass &= enumerate(c, q, 2, "two");
        }
    }
    {
        MdbxArtifactCatalog c(attached(opts));
        for (const auto len : {254, 255, 256}) pass &= enumerate(c, make_request(len), 2, "reopen");
        auto q = make_request(8);
        q.body.assign(1048576, 'z');
        q.body[0] = '\0';
        require(c.ingest(q).status == ArtifactCatalogStatus::Ok, "large ingest failed");
#ifdef COUNT_BYTES
        hashed = 0;
#endif
        auto full = c.read_body(q.binding_id);
        require(full.status == ArtifactCatalogStatus::Ok && full.bytes == q.body, "body mismatch");
#ifdef COUNT_BYTES
        std::cout << "read_body streamed=" << hashed << '\n';
        hashed = 0;
#endif
        auto range = c.read_body_range(q.binding_id, 0, q.body.size(), q.body.size());
        require(range.status == ArtifactCatalogStatus::Ok && range.bytes == q.body, "range mismatch");
#ifdef COUNT_BYTES
        std::cout << "read_body_range streamed=" << hashed << '\n';
#endif
    }
    return pass ? 0 : 1;
}
