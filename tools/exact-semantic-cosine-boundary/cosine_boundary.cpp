#include <agent_memory/index/ExactVectorIndex.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxExactIndexGenerationStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxProjectionStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceManifestStorage.hpp>

#include "exact_generation_fixture.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

static_assert(__cplusplus == 201703L, "This runner must exercise C++17.");

namespace {
namespace fs = std::filesystem;
using namespace agent_memory;
using exact_fixture::expect;

const ScopeId scope{"alpha"};
constexpr auto generation = "cosine-fixture-dot-envelope-v1";

struct Sample {
    const char* resource;
    const char* chunk;
    std::array<float, 2> embedding;
};

// Chunk identifiers are explicit fixture keys, not computed from KU IDs or
// positions. These keys have no standing outside this experiment.
constexpr std::array<Sample, 6> samples{{
    {"resource:a", "zulu", {1, 0}},
    {"resource:b", "alpha", {2, 0}},
    {"resource:diagonal", "delta", {8, 6}},
    {"resource:orthogonal", "orthogonal", {0, -5}},
    {"resource:zero", "zero", {0, 0}},
    {"resource:negative", "negative", {-4, 0}},
}};

struct Binding {
    KnowledgeUnitId unit;
    std::uint64_t revision;
    ResourceRevisionRef source;
    SearchProjection projection;
};

void passed(const char* name) {
    std::cout << "PASS\t" << name << '\n';
}

template<typename Work>
void reject(IndexGenerationFailure expected, const char* name, Work&& work) {
    try {
        work();
    } catch (const IndexGenerationError& error) {
        expect(error.code() == expected, "wrong typed generation rejection");
        passed(name);
        return;
    }
    throw std::runtime_error(std::string("unexpected acceptance: ") + name);
}

std::vector<Binding> collect_bindings(const std::shared_ptr<MdbxStorageContext>& context,
                                      MdbxProjectionStore& projections) {
    MdbxKnowledgeUnitStoreOptions options;
    options.context = context;
    MdbxKnowledgeUnitStore store{options};
    // Enumerate this quiescent fixture, then bind the selected typed records
    // in one read transaction. This is not a product membership frontier.
    const auto ids = store.scan_by_scope(scope);
    auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    expect(ids.size() == samples.size(), "unexpected scoped fixture population");
    std::vector<Binding> result;
    result.reserve(samples.size());
    for (const auto& sample : samples) {
        std::optional<Binding> match;
        for (const auto id : ids) {
            const auto unit = store.find_in_transaction(id, txn);
            expect(unit && unit->sources.size() == 1, "invalid canonical source count");
            const auto& source = unit->sources.front();
            if (source.resource_id != ResourceId{sample.resource}) continue;
            expect(!match && unit->id == id && unit->scope_id == scope && unit->revision != 0
                && unit->lifecycle_state == KnowledgeUnitLifecycleState::Active
                && source.resource_revision && source.resource_revision->generation != 0
                && source.resource_revision->resource_id == source.resource_id,
                "invalid authority fixture identity");
            const auto observed = projections.list_in_transaction(scope, id, txn, ProjectionKind::Original);
            expect(observed.size() == 1 && observed.front().version.unit_revision_at_build == unit->revision
                && observed.front().body == unit->primary_text, "invalid Original projection binding");
            match = Binding{id, unit->revision, *source.resource_revision, observed.front()};
        }
        expect(match.has_value(), "fixture resource has no unique canonical unit");
        result.push_back(*match);
    }
    return result;
}

struct Golden {
    const char* chunk;
    float score;
};

template<std::size_t N>
void check(ExactVectorIndex& index, std::vector<float> query,
           const std::array<Golden, N>& expected, const char* label) {
    const auto found = index.search({Embedding{std::move(query)}, N, {}});
    expect(found.size() == N, "wrong score oracle cardinality");
    for (std::size_t i = 0; i < N; ++i) {
        expect(found[i].chunk_id == ChunkId{expected[i].chunk}
            && std::isfinite(found[i].score)
            && std::abs(found[i].score - expected[i].score) <= 1e-6F,
            "score or deterministic order differs from analytic golden");
        std::cout << "score\t" << label << '\t' << found[i].chunk_id.value()
                  << '\t' << found[i].score << '\n';
    }
    passed(label);
}

const auto fixture_allow = [](const KnowledgeUnitEnvelope&) { return true; };

void check_excluded(MdbxExactIndexGenerationStore& store,
                    const ExactIndexGenerationSnapshot& pinned, KnowledgeUnitId stale) {
    const auto current = store.query(pinned, scope, {1, 0}, samples.size(), fixture_allow);
    expect(current.size() == samples.size() - 1
        && std::none_of(current.begin(), current.end(),
                        [stale](const auto& hit) { return hit.unit.id == stale; })
        && pinned.retained_inputs().size() == samples.size(),
        "changed binding appeared as current or rewrote the generation");
}

void run(const fs::path& root) {
    expect(fs::create_directory(root), "refusing to reuse an existing fixture directory");
    const auto cas = root / "cas";
    const auto context = MdbxStorageContext::open((root / "fixture.mdbx").string());
    exact_fixture::create(context, cas);
    for (std::size_t i = 2; i < samples.size(); ++i) {
        const auto* resource = samples[i].resource;
        exact_fixture::import(context, cas, scope, resource,
                              "# Cosine control\n\n" + std::string(resource) + " fixture text.\n");
    }
    MdbxProjectionStoreOptions projection_options;
    projection_options.context = context;
    MdbxProjectionStore projections{projection_options};
    const auto bindings = collect_bindings(context, projections);

    ExactIndexSpaceDescriptor space;
    space.model_id = "synthetic-explicit-fp32-cosine-boundary";
    space.recipe_id = "analytic-two-coordinate-fixture-v1";
    space.dimensions = 2;
    space.scope_id = scope;
    MdbxExactIndexGenerationStore store{context, "cosine-boundary-dot"};

    auto unsupported = space;
    unsupported.metric = "cosine";
    reject(IndexGenerationFailure::Incompatible, "durable-cosine-descriptor-rejected",
           [&] { store.begin("unsupported-cosine", unsupported, 1); });
    unsupported = space;
    unsupported.normalization = "l2";
    reject(IndexGenerationFailure::Incompatible, "durable-normalization-descriptor-rejected",
           [&] { store.begin("unsupported-normalization", unsupported, 1); });

    std::vector<ExactIndexVectorInput> inputs;
    for (std::size_t i = samples.size(); i-- > 0;) {
        const auto& coordinates = samples[i].embedding;
        inputs.push_back({bindings[i].unit, bindings[i].revision,
                          {coordinates[0], coordinates[1]}});
    }
    store.begin(generation, space, inputs.size());
    store.append(generation, inputs);
    store.complete(generation);
    store.activate(generation, space);
    const auto pinned = store.pin(space);
    expect(pinned.generation_id() == generation && pinned.size() == samples.size()
        && !pinned.source_frontier().empty(), "wrong selected durable generation");
    passed("compatible-dot-generation-selected");
    auto mismatch = space;
    mismatch.model_id += "-other";
    reject(IndexGenerationFailure::Incompatible, "pinned-model-mismatch-rejected",
           [&] { (void)store.pin(mismatch); });
    mismatch = space;
    mismatch.dimensions += 1;
    reject(IndexGenerationFailure::Incompatible, "pinned-dimension-mismatch-rejected",
           [&] { (void)store.pin(mismatch); });
    reject(IndexGenerationFailure::Incompatible, "query-dimension-mismatch-rejected",
           [&] { (void)store.query(pinned, scope, {1}, samples.size(), fixture_allow); });

    const auto retained = pinned.retained_inputs();
    const auto admitted = store.query(pinned, scope, {1, 0}, samples.size(), fixture_allow);
    expect(admitted.size() == samples.size() && retained.size() == samples.size(),
           "quiescent fixture generation did not admit its full bound population");
    ExactVectorIndex cosine{{2, SimilarityMetric::Cosine, false}};
    ExactVectorIndex dot{{2, SimilarityMetric::DotProduct, false}};
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto& binding = bindings[i];
        const auto row = std::find_if(retained.begin(), retained.end(),
            [&binding](const auto& entry) { return entry.unit_id == binding.unit; });
        const auto current = std::find_if(admitted.begin(), admitted.end(),
            [&binding](const auto& hit) { return hit.unit.id == binding.unit; });
        const auto& values = samples[i].embedding;
        expect(row != retained.end() && row->unit_revision == binding.revision
            && row->values == std::vector<float>{values[0], values[1]}
            && current != admitted.end() && current->unit.revision == binding.revision
            && current->unit.sources.size() == 1, "retained vector has no current fixture binding");
        const auto& source = current->unit.sources.front().resource_revision;
        expect(source && source->resource_id == binding.source.resource_id
            && source->generation == binding.source.generation
            && source->body_digest.algorithm == binding.source.body_digest.algorithm
            && source->body_digest.bytes == binding.source.body_digest.bytes,
            "current dot admission did not match the recorded source revision");
        const auto& version = binding.projection.version;
        std::cout << "binding\t" << pinned.generation_id() << '\t' << samples[i].chunk << '\t'
                  << binding.unit.value() << '\t' << binding.revision << '\t'
                  << source->resource_id.value() << '\t' << source->generation << '\t'
                  << exact_fixture::hex({reinterpret_cast<const char*>(source->body_digest.bytes.data()),
                                         source->body_digest.bytes.size()}) << '\t'
                  << version.unit_revision_at_build << '\t' << version.projection_revision << '\t'
                  << version.derivation_generation << '\t' << version.derivation_fingerprint << '\n';
        cosine.upsert({ChunkId{samples[i].chunk}, Embedding{row->values}, {}});
        dot.upsert({ChunkId{samples[i].chunk}, Embedding{row->values}, {}});
    }
    passed("explicit-retained-vector-canonical-binding");

    // q=(1,0): cosine for (8,6) is 8/10; the dot is 8. Positive collinear
    // vectors tie on cosine but not on dot; orthogonal and zero both score 0.
    check(cosine, {1, 0}, std::array<Golden, 6>{{
        {"alpha", 1}, {"zulu", 1}, {"delta", .8F}, {"orthogonal", 0}, {"zero", 0}, {"negative", -1},
    }}, "cosine-analytic-order-and-scores");
    check(cosine, {1, 0}, std::array<Golden, 1>{{{"alpha", 1}}}, "cosine-k1-tie");
    check(cosine, {0, 0}, std::array<Golden, 6>{{
        {"alpha", 0}, {"delta", 0}, {"negative", 0}, {"orthogonal", 0}, {"zero", 0}, {"zulu", 0},
    }}, "cosine-zero-query");
    check(dot, {1, 0}, std::array<Golden, 6>{{
        {"delta", 8}, {"alpha", 2}, {"zulu", 1}, {"orthogonal", 0}, {"zero", 0}, {"negative", -4},
    }}, "dot-analytic-contrasting-order");
    expect(admitted.front().unit.id == bindings[2].unit && admitted.front().score == 8,
           "durable dot winner drifted from its independent arithmetic");
    passed("durable-dot-winner-not-cosine");

    const auto& original = bindings.front();
    expect(projections.delete_revision(scope, original.unit, ProjectionKind::Original,
               original.projection.version.projection_revision), "Original fixture deletion failed");
    check_excluded(store, pinned, original.unit);
    passed("projection-only-change-excluded");
    projections.put(original.projection);
    expect(store.query(pinned, scope, {1, 0}, samples.size(), fixture_allow).size() == samples.size(),
           "current fixture not restored after projection control");

    const auto& replaced = bindings[1];
    exact_fixture::import(context, cas, scope, samples[1].resource,
                          "# Replaced\n\nA materially different revision of the source.\n", 2);
    MdbxResourceManifestStorageOptions manifest_options;
    manifest_options.context = context;
    MdbxResourceManifestStorage manifests{manifest_options};
    const auto latest = manifests.find_manifest(replaced.source.resource_id);
    expect(latest && latest->revision.generation > replaced.source.generation
        && latest->revision.body_digest
        && latest->revision.body_digest->bytes != replaced.source.body_digest.bytes,
           "fixture did not publish a newer source generation");
    check_excluded(store, pinned, replaced.unit);
    expect(store.pin(space).generation_id() == generation,
           "canonical source replacement implicitly activated a new vector generation");
    passed("new-source-generation-excluded-from-old-pinned-generation");
}
} // namespace

int main(int argc, char** argv) try {
    expect(argc == 2, "usage: exact-semantic-cosine-boundary NEW_FIXTURE_DIR");
    std::cout << "source\t" << COSINE_BOUNDARY_SOURCE_COMMIT << "\tcplusplus\t" << __cplusplus << '\n';
    run(fs::u8path(argv[1]));
    return 0;
} catch (const std::exception& error) {
    std::cerr << "exact semantic cosine boundary: " << error.what() << '\n';
    return 1;
}
