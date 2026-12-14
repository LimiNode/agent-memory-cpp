#include <agent_memory/infrastructure/mdbx/MdbxArtifactCatalog.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxExactIndexGenerationStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxKb0RetrievalFacade.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxPersistentLexicalIndex.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxProjectionStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxRawMarkdownProductIngestion.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceArtifactBindingStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceManifestStorage.hpp>
#include <agent_memory/lexical/StandardTokenizer.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using namespace agent_memory;

const ScopeId scope{"installed-bm25"};
constexpr const char* prefix = "installed_bm25";
constexpr const char* exact_name = "product_dot";
constexpr const char* generation = "product-dot-1";
const std::string markdown = "# Needle\n\nThe exact retained bytes survive reopen.\n";

ExactIndexSpaceDescriptor exact_space() {
    ExactIndexSpaceDescriptor result;
    result.model_id = "fixture-fp32";
    result.recipe_id = "fixture-dot";
    result.dimensions = 2;
    result.scope_id = scope;
    return result;
}

class FixtureDirectory final {
public:
    FixtureDirectory() {
        const auto root = std::filesystem::temp_directory_path();
        std::random_device random;
        for(std::size_t attempt = 0; attempt < 32; ++attempt) {
            const auto candidate = root / ("agent-memory-installed-bm25-" +
                std::to_string(random()) + "-" + std::to_string(attempt));
            std::error_code error;
            if(std::filesystem::create_directory(candidate, error)) {
                path = candidate;
                return;
            }
        }
        throw std::runtime_error("could not create the disposable BM25 fixture");
    }

    FixtureDirectory(const FixtureDirectory&) = delete;
    FixtureDirectory& operator=(const FixtureDirectory&) = delete;
    ~FixtureDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }

    std::filesystem::path path;
};

template<class Options>
Options options(const std::shared_ptr<MdbxStorageContext>& context) {
    Options result;
    result.context = context;
    result.table_prefix = prefix;
    return result;
}

MdbxPersistentLexicalIndexOptions lexical_options(
    const std::shared_ptr<MdbxStorageContext>& context
) {
    auto result = options<MdbxPersistentLexicalIndexOptions>(context);
    std::array<std::uint8_t, 16> epoch{};
    epoch[0] = 1;
    result.descriptor = {{scope, ProjectionKind::Original, LexicalStatisticsEpoch{epoch}},
                         "original", 1, "standard-v1", "lowercase-v1", {1}};
    return result;
}

MdbxKb0ProductTarget publish(const std::filesystem::path& database,
                            const std::filesystem::path& cas,
                            StandardTokenizer& tokenizer, bool publish_dot) {
    auto context = MdbxStorageContext::open(database.string());
    auto ingest_options = options<RawMarkdownProductIngestionOptions>(context);
    ingest_options.raw_cas_root = cas;
    MdbxRawMarkdownProductIngestion importer{std::move(ingest_options)};
    const auto imported = importer.import(ObservedResource{
        scope, ResourceId{"resource:installed-bm25"}, "https://example.test/needle.md",
        markdown, SourceTextOrigin::OriginalText, std::nullopt, 1
    });
    if(imported.status != RawMarkdownProductImportStatus::Published ||
       !imported.resource || imported.resource->raw_units.size() != 1) {
        throw std::runtime_error("installed BM25 fixture did not publish its Markdown Chunk");
    }

    const auto id = imported.resource->raw_units.front();
    MdbxKnowledgeUnitStore units{options<MdbxKnowledgeUnitStoreOptions>(context)};
    MdbxProjectionStore projections{options<MdbxProjectionStoreOptions>(context)};
    const auto unit = units.find(id);
    const auto originals = projections.list(scope, id, ProjectionKind::Original);
    if(!unit || unit->sources.size() != 1 || !unit->sources.front().resource_revision ||
       originals.size() != 1 || originals.front().body != markdown) {
        throw std::runtime_error("installed BM25 fixture lost canonical Original evidence");
    }

    const auto& source = unit->sources.front();
    const auto& revision = *source.resource_revision;
    const auto& original = originals.front();
    std::vector<std::string> terms;
    for(const auto& token : tokenizer.tokenize(original.body).tokens) terms.push_back(token.text);
    MdbxPersistentLexicalIndex lexical{lexical_options(context)};
    lexical.upsert({scope, id, ProjectionKind::Original, revision.resource_id,
                    revision.generation, unit->revision, original.version, std::move(terms)});
    if(publish_dot) {
        MdbxExactIndexGenerationStore exact{context, exact_name, prefix};
        const auto space = exact_space();
        exact.begin(generation, space, 1);
        exact.append(generation, {{id, unit->revision, {1.0F, 2.0F}}});
        exact.complete(generation);
        exact.activate(generation, space);
    }
    return {id, original.version, revision, source.excerpt};
}

} // namespace

int main(int argc, char** argv) try {
    const bool measure = argc == 2 && std::string_view{argv[1]} == "--measure";
    if(argc != 1 && !measure) throw std::invalid_argument("usage: [--measure]");
    const FixtureDirectory fixture;
    const auto database = fixture.path / "memory.mdbx";
    const auto cas = fixture.path / "cas";
    StandardTokenizer tokenizer;
    const auto target = publish(database, cas, tokenizer, !measure);

    // The writer's context and adapters have closed; no lexical row is
    // republished during the read.
    auto context = MdbxStorageContext::open(database.string());
    const auto index_options = lexical_options(context);
    MdbxPersistentLexicalIndex lexical{index_options};
    MdbxKnowledgeUnitStore units{options<MdbxKnowledgeUnitStoreOptions>(context)};
    MdbxProjectionStore projections{options<MdbxProjectionStoreOptions>(context)};
    MdbxResourceManifestStorage manifests{options<MdbxResourceManifestStorageOptions>(context)};
    MdbxResourceArtifactBindingStore joins{options<MdbxResourceArtifactBindingStoreOptions>(context)};
    auto catalog_options = options<MdbxArtifactCatalogOptions>(context);
    catalog_options.raw_cas_root = cas;
    MdbxArtifactCatalog catalog{std::move(catalog_options)};
    const MdbxKb0ProductSources sources{lexical, units, projections, manifests, joins, catalog};
    ProjectionAwareLexicalRetrieverOptions admission;
    admission.expected_manifest_schema_id =
        "agent_memory.m0_resource_importer.raw_chunks_original@" + std::string(prefix);
    MdbxKb0RetrievalFacade facade{context, scope, tokenizer, admission, prefix};

    const RetrievalQuery query{"needle", std::nullopt, 1, {}};
    const auto refused = facade.retrieve_product_bm25(query, sources, nullptr);
    if(refused.status != MdbxKb0ProductStatus::AuthorityUnavailable || !refused.hits.empty()) {
        throw std::runtime_error("installed BM25 exposed a hit without a host grant");
    }

    // This immutable grant is minted by the fixture host, not by the query.
    const auto grant = [&index_options, &target] {
        MdbxKb0TrustedLocalGrant approved;
        approved.authenticated_subject = "fixture-reader";
        approved.audience = "installed-consumer";
        approved.table_prefix = prefix;
        approved.population = index_options.descriptor.ref;
        approved.approved_query = "needle";
        approved.approved_limit = 1;
        approved.valid_until = std::chrono::steady_clock::now() + std::chrono::minutes(1);
        approved.permits_ranking_population = true;
        approved.permits_environment_influence = true;
        approved.targets.push_back(target);
        return approved;
    }();
    auto environment_denied = grant;
    environment_denied.permits_environment_influence = false;
    const auto refused_environment = facade.retrieve_product_bm25(query, sources, &environment_denied);
    if(refused_environment.status != MdbxKb0ProductStatus::AuthorityUnavailable ||
       !refused_environment.hits.empty()) {
        throw std::runtime_error("installed BM25 accepted ranking permission without environment permission");
    }
    const auto require_exact = [&target](const MdbxKb0ProductResponse& response) {
        if(response.status != MdbxKb0ProductStatus::Complete || response.hits.size() != 1 ||
           response.hits.front().unit != target.unit || response.hits.front().source_bytes != markdown) {
            throw std::runtime_error("installed Product route did not return the exact reopened Markdown bytes");
        }
    };
    require_exact(facade.retrieve_product_bm25(query, sources, &grant));
    if(measure) {
        using Clock = std::chrono::steady_clock;
        constexpr unsigned warmup = 4;
        constexpr unsigned samples = 50;
        std::cout << "sample_index,full_facade_microseconds\n" << std::fixed << std::setprecision(3);
        for(unsigned i = 0; i < warmup + samples; ++i) {
            const auto operation_grant = grant;
            const auto start = Clock::now();
            const auto response = facade.retrieve_product_bm25(query, sources, &operation_grant);
            const auto elapsed = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
            require_exact(response);
            if(i >= warmup) std::cout << i - warmup << ',' << elapsed << '\n';
        }
        return 0;
    }

    const MdbxExactIndexGenerationStore exact{context, exact_name, prefix};
    const MdbxKb0ExactDotSources dot_sources{exact, units, projections, manifests, joins, catalog};
    const MdbxKb0HybridSources hybrid_sources{lexical, exact, units, projections, manifests, joins, catalog};
    auto dot = MdbxKb0TrustedLocalExactDotGrant{};
    dot.authenticated_subject = grant.authenticated_subject;
    dot.audience = grant.audience;
    dot.table_prefix = prefix;
    dot.index_name = exact_name;
    dot.generation_id = generation;
    dot.population = exact_space();
    dot.approved_embedding = {1.0F, 0.0F};
    dot.approved_limit = grant.approved_limit;
    dot.valid_until = grant.valid_until;
    dot.permits_ranking_population = true;
    dot.permits_environment_influence = true;
    dot.targets = grant.targets;

    RetrievalQuery dot_query{"", Embedding{dot.approved_embedding}, 1, {}};
    require_exact(facade.retrieve_product_exact_dot(dot_query, dot_sources, &dot));
    auto hybrid_query = dot_query;
    hybrid_query.text = query.text;
    auto hybrid = MdbxKb0TrustedLocalHybridGrant{grant, dot, MdbxKb0HybridFusion::ReciprocalRank60};
    require_exact(facade.retrieve_product_hybrid(hybrid_query, hybrid_sources, &hybrid));

    const auto require_denied = [](const MdbxKb0ProductResponse& response) {
        if(response.status != MdbxKb0ProductStatus::AuthorityUnavailable || !response.hits.empty()) {
            throw std::runtime_error("installed Product route accepted a query or composition without its grant");
        }
    };
    dot_query.embedding->values[0] = 2.0F;
    require_denied(facade.retrieve_product_exact_dot(dot_query, dot_sources, &dot));
    hybrid.approved_fusion = MdbxKb0HybridFusion::Unspecified;
    require_denied(facade.retrieve_product_hybrid(hybrid_query, hybrid_sources, &hybrid));

    std::cout << "installed KB0 Product BM25, Exact Dot and Hybrid: reopen, exact bytes and authority refusals PASS\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr << "installed KB0 Product Search: " << error.what() << '\n';
    return 1;
}
