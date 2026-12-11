#include <agent_memory/infrastructure/mdbx/MdbxAuthoritativeArticleHydration.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxExactIndexGenerationStore.hpp>

#include "exact_generation_fixture.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

static_assert(__cplusplus == 201703L, "This runner must exercise C++17.");

namespace {
namespace fs = std::filesystem;
using namespace agent_memory;
using exact_fixture::expect;

const ScopeId scope{"dot-verified"};
constexpr auto index_name = "dot-verified-fixture";
constexpr auto selected = "selected-a";
constexpr auto alternative = "selected-b";
constexpr auto source_a = "resource:a";
constexpr auto source_b = "resource:b";
constexpr auto source_new = "resource:new";
constexpr std::string_view body_a = "# Alpha\n\nAlpha retained bytes.\n";
constexpr std::string_view body_b = "# Beta\n\nBeta retained bytes.\n";
constexpr std::string_view body_new = "# New\n\nNew retained bytes.\n";

ExactIndexSpaceDescriptor space() {
    ExactIndexSpaceDescriptor descriptor;
    descriptor.model_id = "synthetic-explicit-fp32-dot-verified";
    descriptor.recipe_id = "two-coordinate-fixture-v1";
    descriptor.dimensions = 2;
    descriptor.scope_id = scope;
    return descriptor;
}

std::shared_ptr<MdbxStorageContext> open_fixture(const fs::path& root, bool create) {
    if (create) {
        expect(fs::create_directory(root), "refusing to overwrite an existing fixture directory");
    } else {
        expect(fs::is_regular_file(root / "fixture.mdbx"), "reopen requires a retained fixture");
    }
    return MdbxStorageContext::open((root / "fixture.mdbx").string());
}

MdbxKnowledgeUnitStoreOptions unit_options(const std::shared_ptr<MdbxStorageContext>& context) {
    MdbxKnowledgeUnitStoreOptions options;
    options.context = context;
    return options;
}

MdbxAuthoritativeArticleHydrationOptions hydration_options(
    const std::shared_ptr<MdbxStorageContext>& context, const fs::path& cas) {
    MdbxAuthoritativeArticleHydrationOptions options;
    options.context = context;
    options.raw_cas_root = cas;
    options.max_range_bytes = 256;
    options.max_verified_cas_bytes = 1024;
    return options;
}

struct Fixture {
    fs::path cas;
    std::shared_ptr<MdbxStorageContext> context;
    MdbxKnowledgeUnitStore units;
    MdbxExactIndexGenerationStore store;
    MdbxAuthoritativeArticleHydrator hydrator;

    Fixture(const fs::path& root, bool create)
        : cas(root / "cas"), context(open_fixture(root, create)), units(unit_options(context)),
          store(context, index_name), hydrator(hydration_options(context, cas)) {}
};

// The runner retains one owned, continuously open context. Never compare IDs
// across environments, across process phases, or on reset/inactive handles.
std::uint64_t read_id(const Fixture& fixture) {
    auto txn = fixture.context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    const auto id = mdbx_txn_id(txn.handle());
    expect(id != 0, "inactive MDBX read transaction");
    return id;
}

KnowledgeUnitEnvelope find_resource(Fixture& fixture, const char* resource) {
    for (const auto id : fixture.units.scan_by_scope(scope)) {
        const auto unit = fixture.units.find(id);
        if (unit && unit->lifecycle_state == KnowledgeUnitLifecycleState::Active &&
            unit->sources.size() == 1 && unit->sources.front().resource_id == ResourceId{resource}) {
            return *unit;
        }
    }
    throw std::runtime_error(std::string("fixture resource missing: ") + resource);
}

void build_generation(Fixture& fixture, const char* generation,
                      float score_a, float score_b, bool include_new = false) {
    const auto a = find_resource(fixture, source_a);
    const auto b = find_resource(fixture, source_b);
    std::vector<ExactIndexVectorInput> rows{
        {a.id, a.revision, {score_a, 0}}, {b.id, b.revision, {score_b, 0}},
    };
    if (include_new) {
        const auto added = find_resource(fixture, source_new);
        rows.push_back({added.id, added.revision, {8, 0}});
    }
    fixture.store.begin(generation, space(), rows.size());
    fixture.store.append(generation, rows);
    fixture.store.complete(generation);
}

void seed(Fixture& fixture) {
    exact_fixture::import(fixture.context, fixture.cas, scope, source_a, std::string(body_a));
    exact_fixture::import(fixture.context, fixture.cas, scope, source_b, std::string(body_b));
    build_generation(fixture, selected, 4, 1);
    build_generation(fixture, alternative, 1, 4);
    fixture.store.activate(selected, space());
}

// All active canonical units in this tiny known scope are expected to have
// embeddings. This set comparison is a fixture-only producer oracle, not a
// general collection/version witness or host authorization mechanism.
bool covered(Fixture& fixture, const std::vector<ExactIndexHit>& hits) {
    auto ids = fixture.units.scan_by_scope(scope);
    expect(ids.size() <= 3, "unexpected fixture scope size");
    ids.erase(std::remove_if(ids.begin(), ids.end(), [&](KnowledgeUnitId id) {
        const auto unit = fixture.units.find(id);
        return !unit || unit->lifecycle_state != KnowledgeUnitLifecycleState::Active;
    }), ids.end());
    std::sort(ids.begin(), ids.end());
    std::vector<KnowledgeUnitId> admitted;
    for (const auto& hit : hits) admitted.push_back(hit.unit.id);
    std::sort(admitted.begin(), admitted.end());
    return !ids.empty() && ids == admitted;
}

enum class Outcome { VerifiedFixture, NonCompleteCoverage, FrontierChanged, HydrationRejected };

struct Observation {
    Outcome outcome = Outcome::NonCompleteCoverage;
    std::uint64_t t0 = 0;
    std::uint64_t t1 = 0;
    std::string generation;
    std::size_t scored = 0;
    bool inner_hydrated = false;
    AuthoritativeArticleHydrationDiagnostic diagnostic = AuthoritativeArticleHydrationDiagnostic::None;
    double released_score = 0.0;
    std::string bytes;
};

Observation query_and_verify(Fixture& fixture, const std::function<void()>& after_ranking = {}) {
    Observation observed;
    observed.t0 = read_id(fixture);
    const auto pinned = fixture.store.pin(space());
    observed.generation = pinned.generation_id();
    expect(pinned.size() <= 3, "unexpected fixture generation size");
    auto hits = fixture.store.query(pinned, scope, {1, 0}, pinned.size(),
                                   [](const KnowledgeUnitEnvelope&) { return true; });
    observed.scored = hits.size();
    if (!covered(fixture, hits)) {
        observed.t1 = read_id(fixture);
        if (observed.t0 != observed.t1) observed.outcome = Outcome::FrontierChanged;
        return observed;
    }
    // K=1 is a selected fixture case, not a refill policy. Failed hydration
    // produces an explicit no-release result rather than successful emptiness.
    const auto& unit = hits.front().unit;
    expect(unit.sources.size() == 1 && unit.sources.front().resource_revision,
           "dot admitted an invalid fixture source");
    const auto& source = unit.sources.front();
    MdbxAuthoritativeArticleHydrationRequest request;
    request.candidate = {unit.id, unit.revision, ProjectionKind::Original, 0.0F};
    request.scope_id = unit.scope_id;
    request.source_range = source.excerpt;
    request.claimed_resource_revision = source.resource_revision;
    request.max_bytes = 256;
    if (after_ranking) after_ranking();
    auto pending = fixture.hydrator.hydrate(request);
    observed.inner_hydrated = pending.status == AuthoritativeArticleHydrationStatus::Hydrated;
    observed.diagnostic = pending.diagnostic_code;
    observed.t1 = read_id(fixture);
    if (observed.t0 != observed.t1) {
        observed.outcome = Outcome::FrontierChanged;
    } else if (!observed.inner_hydrated) {
        observed.outcome = Outcome::HydrationRejected;
    } else {
        const auto& expected = *source.resource_revision;
        expect(pending.knowledge_unit_id == unit.id && pending.unit_revision == unit.revision &&
            pending.scope_id == scope && pending.resource_revision &&
            pending.resource_revision->resource_id == expected.resource_id &&
            pending.resource_revision->generation == expected.generation &&
            pending.resource_revision->body_digest.algorithm == expected.body_digest.algorithm &&
            pending.resource_revision->body_digest.bytes == expected.body_digest.bytes &&
            pending.artifact_digest && pending.artifact_digest->algorithm == BlobDigestAlgorithm::Sha256 &&
            pending.artifact_digest->value == expected.body_digest.bytes &&
            pending.source_revision_id && pending.artifact_binding_id &&
            pending.source_range.offset == source.excerpt.offset &&
            pending.source_range.length == source.excerpt.length && !pending.bytes.empty(),
            "hydrator lost canonical dot provenance");
        observed.outcome = Outcome::VerifiedFixture;
        observed.released_score = hits.front().score;
        observed.bytes = std::move(pending.bytes);
    }
    return observed;
}

void report(std::string_view label, const Observation& result) {
    std::cout << "PASS\t" << label << '\t' << result.generation << '\t'
              << result.t0 << '\t' << result.t1 << '\t' << result.scored << '\t'
              << result.inner_hydrated << '\t' << static_cast<unsigned>(result.diagnostic)
              << '\t' << result.bytes.size() << '\t' << result.released_score << '\n';
}

void check_bytes(Fixture& fixture, const Observation& result, const char* generation,
                 const char* resource, std::string_view body, double score, std::string_view label) {
    const auto unit = find_resource(fixture, resource);
    const auto range = unit.sources.front().excerpt;
    expect(range.offset <= body.size() && range.length <= body.size() - range.offset,
           "fixture range falls outside original Markdown");
    expect(result.generation == generation && result.t0 == result.t1 &&
        result.outcome == Outcome::VerifiedFixture && result.released_score == score &&
        result.bytes == body.substr(static_cast<std::size_t>(range.offset),
                                    static_cast<std::size_t>(range.length)),
        "dot leader did not deliver exact retained Markdown bytes");
    report(label, result);
}

void controls(const fs::path& root) {
    expect(fs::create_directory(root), "refusing to overwrite controls directory");
    {
        Fixture fixture(root / "generation", true);
        seed(fixture);
        fixture.hydrator.set_after_final_revalidation_hook_for_testing([&] {
            fixture.store.activate(alternative, space());
        });
        const auto changed = query_and_verify(fixture);
        fixture.hydrator.set_after_final_revalidation_hook_for_testing({});
        expect(changed.outcome == Outcome::FrontierChanged && changed.generation == selected &&
            changed.inner_hydrated && changed.t0 != changed.t1 && changed.bytes.empty() &&
            fixture.store.pin(space()).generation_id() == alternative,
            "old verified bytes escaped after a generation switch");
        report("active-generation-changed-discard-verified-bytes", changed);
        check_bytes(fixture, query_and_verify(fixture), alternative, source_b, body_b, 4,
                    "stable-replacement-generation-hydrates");

        exact_fixture::import(fixture.context, fixture.cas, scope, source_new, std::string(body_new));
        const auto missing = query_and_verify(fixture);
        expect(missing.outcome == Outcome::NonCompleteCoverage && missing.t0 == missing.t1 &&
            missing.scored == 2 && !missing.inner_hydrated && missing.bytes.empty(),
            "stable but incomplete embedding coverage was promoted to success");
        report("stable-snapshot-incomplete-canonical-coverage", missing);
        build_generation(fixture, "complete-with-new", 1, 4, true);
        fixture.store.activate("complete-with-new", space());
        check_bytes(fixture, query_and_verify(fixture), "complete-with-new", source_new, body_new, 8,
                    "complete-coverage-restores-higher-scoring-new-leader");
    }
    {
        Fixture fixture(root / "source-change", true);
        seed(fixture);
        const auto changed = query_and_verify(fixture, [&] {
            exact_fixture::import(fixture.context, fixture.cas, scope, source_a,
                                  "# Alpha changed\n\nPublished replacement bytes.\n", 2);
        });
        expect(changed.outcome == Outcome::FrontierChanged && changed.t0 != changed.t1 &&
            !changed.inner_hydrated && changed.diagnostic != AuthoritativeArticleHydrationDiagnostic::None &&
            changed.bytes.empty(), "old source bytes escaped after source supersession");
        report("source-changed-between-dot-and-hydration", changed);
    }
    {
        Fixture fixture(root / "cas-corrupt", true);
        seed(fixture);
        const auto digest = exact_fixture::hash(body_a);
        const auto blob = fixture.cas / "sha256" / digest.substr(0, 2) / (digest + ".raw");
        expect(fs::is_regular_file(fs::symlink_status(blob)), "expected fixture CAS object missing");
        std::ofstream corrupt(blob, std::ios::binary | std::ios::app);
        corrupt.put('!');
        corrupt.close();
        expect(static_cast<bool>(corrupt), "could not corrupt fixture CAS");
        const auto observed = query_and_verify(fixture);
        expect(observed.outcome == Outcome::HydrationRejected && observed.t0 == observed.t1 &&
            !observed.inner_hydrated && observed.bytes.empty() &&
            observed.diagnostic == AuthoritativeArticleHydrationDiagnostic::CasCorrupt,
            "same MDBX frontier masked a corrupt external CAS body");
        report("unchanged-mdbx-id-does-not-cover-corrupt-cas", observed);
    }
}
} // namespace

int main(int argc, char** argv) try {
    expect(argc == 3, "usage: exact-semantic-dot-verified create|reopen|controls FIXTURE_DIR");
    const std::string_view mode = argv[1];
    const auto path = fs::u8path(argv[2]);
    std::cout << "source\t" << EXACT_DOT_SOURCE_COMMIT << "\tcplusplus\t" << __cplusplus << '\n';
    if (mode == "controls") {
        controls(path);
    } else {
        expect(mode == "create" || mode == "reopen", "unknown runner mode");
        Fixture fixture(path, mode == "create");
        if (mode == "create") seed(fixture);
        check_bytes(fixture, query_and_verify(fixture), selected, source_a, body_a, 4,
                    mode == "create" ? "create-dot-verified-bytes" : "reopen-dot-verified-bytes");
    }
    return 0;
} catch (const std::exception& error) {
    std::cerr << "exact semantic dot verified fixture: " << error.what() << '\n';
    return 1;
}
