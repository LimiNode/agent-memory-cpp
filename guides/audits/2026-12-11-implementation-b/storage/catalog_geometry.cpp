// Measures catalog admission of a normal pair of 64-character source identifiers.
#include <agent_memory/infrastructure/mdbx/MdbxArtifactCatalog.hpp>
#include <mdbx_containers/common.hpp>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace agent_memory;

int main(int argc, char** argv) {
    if (argc != 2) throw std::invalid_argument("supply a new directory");
    const auto root = std::filesystem::absolute(argv[1]);
    if (!std::filesystem::create_directory(root)) throw std::runtime_error("expected new directory");
    for (const bool attach : {false, true}) {
        MdbxArtifactCatalogOptions opts;
        const auto id = attach ? "attached" : "owned";
        opts.path = (root / id).string();
        opts.raw_cas_root = root / (std::string(id) + "-cas");
        auto open = [&] {
            if (!attach) return MdbxStorageContext::open(opts.path);
            mdbxc::Config cfg;
            cfg.pathname = opts.path;
            cfg.max_dbs = kDefaultMdbxMaxDbs;
            cfg.page_size = 4096;
            return MdbxStorageContext::attach(mdbxc::Connection::create(cfg));
        };
        opts.context = open();
        auto* env = opts.context->connection()->env_handle();
        MDBX_envinfo info{};
        if (mdbx_env_info_ex(env, nullptr, &info, sizeof(info)) != MDBX_SUCCESS)
            throw std::runtime_error("env info unavailable");
        std::cout << id << " page=" << info.mi_dxb_pagesize << " native_max_key="
                  << mdbx_env_get_maxkeysize_ex(env, MDBX_DB_DEFAULTS) << '\n';
        ArtifactCatalogIngestRequest q;
        q.source_revision_id = SourceRevisionId(std::string(64, 'a'));
        q.binding_id = ArtifactBindingId(std::string(64, 'b'));
        q.role = "source_original";
        q.body = "Example article";
        {
            MdbxArtifactCatalog c(opts);
            auto small = q;
            small.binding_id = ArtifactBindingId("B");
            small.source_revision_id = SourceRevisionId("R");
            small.body = "short-ID control";
            if (c.ingest(small).status != ArtifactCatalogStatus::Ok)
                throw std::runtime_error("short IDs failed");
            std::cout << "short=Ok\n";
            try {
                auto result = c.ingest(q);
                std::cout << "composite=144 ingest=" << static_cast<int>(result.status) << '\n';
            } catch (const mdbxc::MdbxException& e) {
                std::cout << "composite=144 ingest threw " << e.what() << '\n';
            }
        }
        opts.context.reset();
        opts.context = open();
        try {
            MdbxArtifactCatalog reopened(opts);
            std::cout << "reopened=Ok\n";
        } catch (const mdbxc::MdbxException& e) {
            std::cout << "reopen threw " << e.what() << '\n';
        }
    }
}
