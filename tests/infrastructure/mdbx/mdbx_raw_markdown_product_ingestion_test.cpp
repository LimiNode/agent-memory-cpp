#include <agent_memory/infrastructure/mdbx/MdbxRawMarkdownProductIngestion.hpp>
#include <agent_memory/lexical/StandardTokenizer.hpp>
#include <agent_memory/domain/Sha256.hpp>

#if AGENT_MEMORY_HAS_MDBX

#include <agent_memory/infrastructure/mdbx/MdbxExactIndexGenerationStore.hpp>
#ifdef AGENT_MEMORY_INTERNAL_PRODUCT_COMPACT
#include <agent_memory/infrastructure/mdbx/MdbxKb0CompactReadInternal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceFrontierSnapshot.hpp>
#endif
#include <agent_memory/infrastructure/mdbx/MdbxKb0RetrievalFacade.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitReadInternal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxRawMarkdownSourceReadInternal.hpp>
#include <mdbx_containers/KeyValueTable.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxPersistentLexicalReadInternal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxProjectionReadInternal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceArtifactBindingStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceManifestReadInternal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceManifestStorage.hpp>
#include <mdbx_containers/KeyValueTable.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using namespace agent_memory;

void expect(bool condition, const char* message) {
    if(!condition) throw std::runtime_error(message);
}

std::filesystem::path unique_path(const char* stem) {
    const auto stamp = std::chrono::high_resolution_clock::now()
        .time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        (std::string{stem} + std::to_string(stamp) + ".mdbx");
}

RawMarkdownProductIngestionOptions options(
    const std::filesystem::path& database,
    const std::filesystem::path& cas,
    const std::shared_ptr<MdbxStorageContext>& context
) {
    RawMarkdownProductIngestionOptions result;
    result.context = context;
    result.table_prefix = "raw_catalog_test";
    result.raw_cas_root = cas;
    result.max_range_bytes = 64U * 1024U;
    result.max_verified_cas_bytes = 8U * 1024U * 1024U;
    (void)database;
    return result;
}

void test_aggregate_source_budget(
    MdbxRawMarkdownProductIngestion& ingestion,
    const std::shared_ptr<MdbxStorageContext>& context,
    const std::filesystem::path& cas
) {
    using namespace mdbx_detail;
    using Status = RawMarkdownSourceStatus;
    const ScopeId scope{"source-budget"};
    const std::vector<std::string> bodies{"# First\n\nSource evidence one.\n",
                                          "# Second\n\nSource evidence two is longer.\n"};
    std::vector<KnowledgeUnitId> ids;
    ArtifactId tail_artifact;
    ArtifactBindingId tail_binding;
    for(std::size_t i = 0; i < bodies.size(); ++i) {
        const auto suffix = std::to_string(i + 1);
        const auto published = ingestion.import(ObservedResource{
            scope, ResourceId{"budget:" + suffix}, "https://example.test/" + suffix + ".md",
            bodies[i], SourceTextOrigin::OriginalText, std::nullopt, 1
        });
        expect(published.status == RawMarkdownProductImportStatus::Published &&
                   published.artifact && published.resource && published.resource->raw_units.size() == 1,
               "source budget fixture did not publish its Chunk");
        ids.push_back(published.resource->raw_units.front());
        tail_artifact = published.artifact->artifact.id;
        tail_binding = published.artifact->binding.id;
    }

    const std::string prefix = "raw_catalog_test";
    MdbxKnowledgeUnitStoreOptions unit_options;
    unit_options.context = context;
    unit_options.table_prefix = prefix;
    MdbxKnowledgeUnitStore units(unit_options);
    MdbxResourceArtifactBindingStoreOptions join_options;
    join_options.context = context;
    join_options.table_prefix = prefix;
    MdbxResourceArtifactBindingStore joins(join_options);
    MdbxArtifactCatalogOptions catalog_options;
    catalog_options.context = context;
    catalog_options.table_prefix = prefix;
    catalog_options.raw_cas_root = cas;
    MdbxArtifactCatalog catalog(catalog_options);
    auto other_join_options = join_options;
    other_join_options.table_prefix = "source_budget_foreign_namespace";
    MdbxResourceArtifactBindingStore other_joins(other_join_options);
    auto other_catalog_options = catalog_options;
    other_catalog_options.context = MdbxStorageContext::open((cas / "foreign-budget.mdbx").string());
    MdbxArtifactCatalog other_catalog(other_catalog_options);
    mdbxc::KeyValueTable<std::string, std::string> raw_artifacts{
        context->connection(), prefix + "_artifact_artifacts"};
    mdbxc::KeyValueTable<std::string, std::string> raw_receipts{
        context->connection(), prefix + "_artifact_receipts"};
    const auto full = bodies[0].size() + bodies[1].size();
    const auto single = std::max(bodies[0].size(), bodies[1].size());
    const RawMarkdownSourceBudget generous{16384, 2, full + 1, full};
    auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    // This fixture supplies the preceding canonical admission result. This
    // test qualifies source verification, not the product eligibility gate.
    std::vector<RevisionBoundRetrievalResult> admitted;
    for(const auto id : ids) {
        const auto unit = units.find_in_transaction(id, read).value();
        const auto& revision = *unit.sources.front().resource_revision;
        admitted.push_back({id, scope, ProjectionKind::Original, unit.revision,
            revision.resource_id, revision.generation, revision.body_digest, unit.sources.front(), 0.0F,
            RevisionBoundFreshness::Current, RevisionBoundMaterialization::SummaryOnly, unit.primary_text});
    }
    const auto prepare = [&](RawMarkdownSourceBudget& budget) {
        return RawMarkdownSourceReadAccess::prepare(scope, prefix, admitted, joins, catalog, read, budget);
    };

    auto unauthorized_namespace = generous;
    const auto wrong_namespace = RawMarkdownSourceReadAccess::prepare(
        scope, prefix, admitted, other_joins, catalog, read, unauthorized_namespace);
    expect(wrong_namespace.status == Status::Incompatible && !wrong_namespace.plan &&
               unauthorized_namespace.metadata_bytes == generous.metadata_bytes,
           "same MDBX environment was mistaken for a shared logical namespace");
    const auto wrong_env = RawMarkdownSourceReadAccess::prepare(
        scope, prefix, admitted, joins, other_catalog, read, unauthorized_namespace);
    expect(wrong_env.status == Status::Incompatible && !wrong_env.plan &&
               unauthorized_namespace.metadata_bytes == generous.metadata_bytes,
           "same catalog prefix in a foreign environment consumed the read budget");
    auto invalid_generation = admitted;
    invalid_generation.back().root_generation = 0;
    invalid_generation.back().source->resource_revision->generation = 0;
    auto invalid_budget = generous;
    const auto invalid = RawMarkdownSourceReadAccess::prepare(
        scope, prefix, invalid_generation, joins, catalog, read, invalid_budget);
    expect(invalid.status == Status::InvalidEvidence && !invalid.plan &&
               invalid_budget.metadata_bytes == generous.metadata_bytes &&
               invalid_budget.cas_opens == generous.cas_opens &&
               invalid_budget.verification_bytes == generous.verification_bytes &&
               invalid_budget.returned_bytes == generous.returned_bytes,
           "matching zero generations escaped the source preflight");
    auto root_budget = generous;
    auto wrong_root_plan = prepare(root_budget);
    expect(wrong_root_plan.plan.has_value(), "wrong-root control needs a valid plan");
    auto policy_budget = generous;
    auto wrong_policy_plan = prepare(policy_budget);
    expect(wrong_policy_plan.plan.has_value(), "changed-policy control needs a valid plan");
    auto limited_budget = generous;
    limited_budget.verification_bytes = single;
    const auto aggregate_refusal = prepare(limited_budget);
    expect(aggregate_refusal.status == Status::BudgetExceeded && !aggregate_refusal.plan &&
               limited_budget.cas_opens == 2 && limited_budget.verification_bytes == single &&
               limited_budget.returned_bytes == full,
           "aggregate verification exhaustion minted a partial plan or charged CAS work");
    auto no_metadata = generous;
    no_metadata.metadata_bytes = 0;
    expect(prepare(no_metadata).status == Status::BudgetExceeded && no_metadata.cas_opens == 2,
           "metadata exhaustion did not stop T0 capture");
    auto no_room_for_output = generous;
    --no_room_for_output.returned_bytes;
    expect(prepare(no_room_for_output).status == Status::BudgetExceeded &&
               no_room_for_output.metadata_bytes == generous.metadata_bytes &&
               no_room_for_output.cas_opens == 2, "output cap was not applied before metadata work");
    auto too_few_opens = generous;
    --too_few_opens.cas_opens;
    expect(prepare(too_few_opens).status == Status::BudgetExceeded &&
               too_few_opens.metadata_bytes == generous.metadata_bytes, "CAS open cap was not applied first");

    auto first_budget = generous;
    first_budget.verification_bytes = single;
    auto first = RawMarkdownSourceReadAccess::prepare(
        scope, prefix, {admitted.front()}, joins, catalog, read, first_budget);
    auto second_budget = generous;
    second_budget.verification_bytes = single;
    auto second = RawMarkdownSourceReadAccess::prepare(
        scope, prefix, {admitted.back()}, joins, catalog, read, second_budget);
    expect(first.plan && second.plan, "one source did not fit the individually sufficient caps");
    auto low_metadata = generous;
    low_metadata.metadata_bytes = generous.metadata_bytes - first_budget.metadata_bytes;
    const auto metadata_refusal = prepare(low_metadata);
    expect(metadata_refusal.status == Status::BudgetExceeded && !metadata_refusal.plan &&
               low_metadata.metadata_bytes == 0 && low_metadata.cas_opens == 2,
           "metadata limit was not shared across sources");

    auto exact = generous;
    exact.verification_bytes = full;
    auto ready = prepare(exact);
    expect(ready.status == Status::Ready && ready.plan && exact.cas_opens == 0 &&
               exact.verification_bytes == 0 && exact.returned_bytes == 0 &&
               exact.metadata_bytes < generous.metadata_bytes, "successful plan did not reserve all budgets");
    read.commit();
    const auto wrong_root = RawMarkdownSourceReadAccess::verify(
        FileRawBlobStore{cas / "unselected-root"}, std::move(*wrong_root_plan.plan));
    expect(wrong_root.status == Status::Incompatible && wrong_root.opened_objects == 0 &&
               wrong_root.object_bytes_read == 0 && wrong_root.bytes.empty(),
           "unselected CAS root was consulted");
    const auto wrong_range_policy = RawMarkdownSourceReadAccess::verify(
        FileRawBlobStore{cas, FileRawBlobStoreOptions{bodies[0].size()}},
        std::move(*wrong_policy_plan.plan));
    expect(wrong_range_policy.status == Status::Incompatible &&
               wrong_range_policy.opened_objects == 0 && wrong_range_policy.object_bytes_read == 0 &&
               wrong_range_policy.bytes.empty(), "changed range policy opened a prefix of the batch");
    expect(RawMarkdownSourceReadAccess::verify(catalog.raw_cas(), std::move(*first.plan)).bytes ==
               std::vector<std::string>{bodies[0]} &&
               RawMarkdownSourceReadAccess::verify(catalog.raw_cas(), std::move(*second.plan)).bytes ==
               std::vector<std::string>{bodies[1]}, "single-source verification failed");
    const auto verified = RawMarkdownSourceReadAccess::verify(catalog.raw_cas(), std::move(*ready.plan));
    expect(verified.status == Status::Ready && verified.bytes == bodies &&
               verified.opened_objects == 2 && verified.object_bytes_read == full,
           "exact aggregate reservation did not verify both ranges");
    expect(RawMarkdownSourceReadAccess::verify(catalog.raw_cas(), std::move(*ready.plan)).bytes.empty(),
           "spent plan could reuse the same CAS reservation");

    // Both bodies still exist. An unfinished or contradictory second receipt
    // must stop preparation without handing out a partial CAS plan.
    const auto receipt = raw_receipts.find(tail_binding.value()).value();
    const auto check_receipt_refusal = [&](Status status) {
        auto budget = generous;
        read.begin();
        const auto refused = prepare(budget);
        read.commit();
        expect(refused.status == status && !refused.plan &&
                   budget.cas_opens == generous.cas_opens &&
                   budget.verification_bytes == generous.verification_bytes &&
                   budget.returned_bytes == generous.returned_bytes,
               "unfinished or inconsistent receipt authorized a CAS plan");
    };
    expect(raw_receipts.erase(tail_binding.value()), "failed to remove the second source receipt");
    check_receipt_refusal(Status::Unavailable);
    auto receipt_time_drift = receipt;
    receipt_time_drift.back() ^= 1; // Last byte of the little-endian binding timestamp.
    raw_receipts.insert_or_assign(tail_binding.value(), receipt_time_drift);
    check_receipt_refusal(Status::Corrupt);
    raw_receipts.insert_or_assign(tail_binding.value(), receipt);

    // Change only the catalog's little-endian whole-object length. Digest,
    // requested range and physical CAS bytes are still correct.
    const auto correct_size = raw_artifacts.find(tail_artifact.value()).value();
    auto inflated = correct_size;
    for(unsigned shift = 0; shift < 64U; shift += 8U)
        inflated[inflated.size() - 8U + shift / 8U] =
            static_cast<char>(((static_cast<std::uint64_t>(bodies.back().size()) + 1U) >> shift) & 0xffU);
    raw_artifacts.insert_or_assign(tail_artifact.value(), inflated);
    auto size_budget = generous;
    read.begin();
    auto mismatch = prepare(size_budget);
    read.commit();
    expect(mismatch.status == Status::Ready && mismatch.plan,
           "fixture no longer isolated a physical size disagreement");
    const auto rejected = RawMarkdownSourceReadAccess::verify(catalog.raw_cas(), std::move(*mismatch.plan));
    expect(rejected.status == Status::Corrupt && rejected.bytes.empty() &&
               rejected.opened_objects == 1 && rejected.object_bytes_read == bodies[0].size(),
           "mismatched physical size exposed the already verified first range");
    raw_artifacts.insert_or_assign(tail_artifact.value(), correct_size);
}

template<class Options>
Options preflight_store_options(const std::shared_ptr<MdbxStorageContext>& context) {
    Options result;
    result.context = context;
    result.table_prefix = "raw_catalog_test";
    return result;
}

void check_operation_read(
    const std::shared_ptr<MdbxStorageContext>& context,
    const std::filesystem::path& cas,
    const ScopeId& scope,
    const KnowledgeUnitId id,
    const std::string& expected_bytes
) {
    using namespace mdbx_detail;
    MdbxKnowledgeUnitStore units(preflight_store_options<MdbxKnowledgeUnitStoreOptions>(context));
    MdbxProjectionStore projections(preflight_store_options<MdbxProjectionStoreOptions>(context));
    MdbxResourceManifestStorage manifests(
        preflight_store_options<MdbxResourceManifestStorageOptions>(context));
    MdbxResourceArtifactBindingStore joins(
        preflight_store_options<MdbxResourceArtifactBindingStoreOptions>(context));
    auto catalog_options = preflight_store_options<MdbxArtifactCatalogOptions>(context);
    catalog_options.raw_cas_root = cas;
    MdbxArtifactCatalog catalog(catalog_options);
    auto index_options = preflight_store_options<MdbxPersistentLexicalIndexOptions>(context);
    std::array<std::uint8_t, 16> epoch{};
    epoch[0] = 81;
    index_options.descriptor = {{scope, ProjectionKind::Original, LexicalStatisticsEpoch{epoch}},
                                "original", 1, "standard-v1", "lowercase-v1", {1}};
    MdbxPersistentLexicalIndex lexical(index_options);
    const auto unit = units.find(id).value();
    const auto original = projections.list(scope, id, ProjectionKind::Original).at(0);
    const auto revision = unit.sources.at(0).resource_revision.value();
    StandardTokenizer tokenizer;
    std::vector<std::string> indexed_terms;
    for(const auto& token : tokenizer.tokenize(original.body).tokens) indexed_terms.push_back(token.text);
    const FlatLexicalUnitInput publication{scope, id, ProjectionKind::Original, revision.resource_id,
        revision.generation, unit.revision, original.version, std::move(indexed_terms)};
    const std::map<KnowledgeUnitId, FlatLexicalUnitInput> expected_publication{{id, publication}};
    lexical.upsert(publication);
    ProjectionAwareLexicalRetrieverOptions admission;
    admission.expected_manifest_schema_id =
        "agent_memory.m0_resource_importer.raw_chunks_original@raw_catalog_test";
    PersistentLexicalCandidateOptions rank;
    rank.scoring = PersistentLexicalScoring::Bm25;

    auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    const auto t0 = mdbx_txn_id(read.handle());
    const auto census = units.census_in_transaction(scope, KnowledgeUnitKind::Chunk, read, {2, 16384});
    expect(census.status == MdbxCanonicalCensusStatus::Complete && census.units.size() == 1 &&
               census.units[0].id == id,
           "same-T0 census did not cover the test's imported Chunk");
    const auto point = ProjectionReadAccess::find_original(projections, scope, id, unit.revision,
                                                          read, 16384);
    expect(point && point->body == expected_bytes, "same-T0 point read did not return Original");
    const auto matching = PersistentLexicalReadAccess::capture_matching_publication(
        lexical, read, expected_publication, 16384);
    const auto wanted = tokenizer.tokenize("authoritative").tokens;
    const auto matching_selected = PersistentLexicalReadAccess::capture_matching_selected_publication(
        lexical, read, expected_publication, wanted, 16384);
    expect(matching && matching->index.find_unit_stats(id),
           "reference capture did not accept the independently rebuilt publication");
    expect(matching_selected && matching_selected->find_unit_stats(id) &&
               matching_selected->collection_stats().total_token_count ==
                   matching->index.collection_stats().total_token_count &&
               matching_selected->work.postings_constructed == 1 &&
               matching_selected->work.decoded_rows == 1,
           "strict B1 did not preserve collection statistics and only requested postings");
    bool budget_refused = false;
    try {
        static_cast<void>(PersistentLexicalReadAccess::capture_matching_publication(
            lexical, read, expected_publication, 0));
    } catch(const ProjectionAwareLexicalRetrievalBudgetExceeded&) {
        budget_refused = true;
    }
    expect(budget_refused, "zero lexical payload budget must refuse before replay");
    bool construction_refused = false;
    try {
        static_cast<void>(PersistentLexicalReadAccess::capture_matching_selected_publication(
            lexical, read, expected_publication, wanted, 16384, 0));
    } catch(const ProjectionAwareLexicalRetrievalBudgetExceeded&) {
        construction_refused = true;
    }
    expect(construction_refused, "zero construction budget accepted matching postings");
    const auto manifest = ResourceManifestReadAccess::find_bounded(
        manifests, revision.resource_id, read, 16384, 16);
    expect(manifest && manifest->revision.generation == revision.generation &&
               manifest->revision.body_digest &&
               manifest->revision.body_digest->bytes == revision.body_digest.bytes,
           "same-T0 manifest did not bind the exact resource revision");
    const auto window = score_authorized_selected_reference_window(
        lexical, read, expected_publication, 16384,
        RetrievalQuery{"authoritative", std::nullopt, 1, {}}, tokenizer, rank, {id}, {64, 4});
    expect(window.completeness == PersistentLexicalCandidateCompleteness::Complete &&
               window.candidates.size() == 1,
           "same-T0 persistent candidate window was not complete");
    const auto& hit = window.candidates.front();
    const auto admitted = admit_persistent_lexical_candidate_in_transaction(
        hit, scope, *context, "raw_catalog_test", units, projections, manifests, read, admission,
        {16384, 16384, 16384, 16});
    expect(admitted.freshness == RevisionBoundFreshness::Current && admitted.knowledge_unit_id == id &&
               admitted.source && admitted.source->resource_revision,
           "same-T0 canonical admission lost the persistent source");
    RawMarkdownSourceBudget source_budget{16384, 1, expected_bytes.size(), expected_bytes.size()};
    auto source_plan = RawMarkdownSourceReadAccess::prepare(
        scope, "raw_catalog_test", {admitted}, joins, catalog, read, source_budget);
    expect(source_plan.status == RawMarkdownSourceStatus::Ready && source_plan.plan,
           "same-T0 bounded join/catalog did not prepare exact source evidence");
    read.commit();

    const auto verified = RawMarkdownSourceReadAccess::verify(catalog.raw_cas(), std::move(*source_plan.plan));
    // Test the conservative T1 witness before observing the verified output.
    auto final_read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    expect(t0 != 0 && t0 == mdbx_txn_id(final_read.handle()) &&
               verified.status == RawMarkdownSourceStatus::Ready &&
               verified.opened_objects == 1 && verified.object_bytes_read == expected_bytes.size() &&
               verified.bytes == std::vector<std::string>{expected_bytes},
           "stable composition did not retain the exact typed source evidence");
    final_read.commit();

    expect(lexical.erase(id), "publication gap control did not remove the persisted lexical row");
    auto wrong_tokens = publication;
    wrong_tokens.normalized_tokens.front() = wrong_tokens.normalized_tokens.back();
    expect(wrong_tokens.normalized_tokens != publication.normalized_tokens,
           "control must change term frequencies without changing membership or length");
    lexical.upsert(wrong_tokens);
    auto wrong_token_read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    const auto wrong_token_window = PersistentLexicalReadAccess::capture(lexical, wrong_token_read);
    expect(wrong_token_window.index.find_unit_stats(id) &&
               !PersistentLexicalReadAccess::capture_matching_publication(
                   lexical, wrong_token_read, expected_publication, 16384) &&
               !PersistentLexicalReadAccess::capture_matching_selected_publication(
                   lexical, wrong_token_read, expected_publication, wanted, 16384),
           "correct membership and length cannot qualify a wrong term frequency");
    wrong_token_read.commit();
    expect(lexical.erase(id), "version control did not clear the lexical row");
    auto wrong_version = publication;
    ++wrong_version.projection_version.projection_revision;
    lexical.upsert(wrong_version);
    auto wrong_version_read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    expect(!PersistentLexicalReadAccess::capture_matching_publication(
               lexical, wrong_version_read, expected_publication, 16384) &&
           !PersistentLexicalReadAccess::capture_matching_selected_publication(
               lexical, wrong_version_read, expected_publication, wanted, 16384),
           "same unit ID and tokens cannot qualify a different Original version");
    wrong_version_read.commit();
    expect(lexical.erase(id), "publication gap control did not clear the version mutant");
    auto gap_read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    const auto gap_t0 = mdbx_txn_id(gap_read.handle());
    const auto still_canonical = units.census_in_transaction(scope, KnowledgeUnitKind::Chunk, gap_read, {2, 16384});
    const auto missing_lexical = score_selected_persistent_lexical_window(
        lexical, gap_read, RetrievalQuery{"authoritative", std::nullopt, 1, {}}, tokenizer, rank);
    gap_read.commit();
    auto gap_final = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    expect(gap_t0 == mdbx_txn_id(gap_final.handle()) &&
               still_canonical.status == MdbxCanonicalCensusStatus::Complete &&
               still_canonical.units.size() == 1 && still_canonical.units.front().id == id &&
               missing_lexical.completeness == PersistentLexicalCandidateCompleteness::Complete &&
               missing_lexical.candidates.empty(),
           "control must distinguish a complete lexical window from a complete canonical query");
    gap_final.commit();

    // Omit the same Chunk from both derived stores, without altering its envelope.
    mdbxc::KeyValueTable<std::string, std::string> by_kind{
        context->connection(), "raw_catalog_test_knowledge_units_by_kind"};
    const auto memberships = by_kind.retrieve_all<std::map>();
    expect(memberships.size() == 1 && memberships.begin()->second == std::to_string(id.value()),
           "missing-membership control needs one imported Chunk");
    const auto& membership = *memberships.begin();
    expect(by_kind.erase(membership.first), "control did not remove the by-kind row");

    auto both_gap = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    const auto both_t0 = mdbx_txn_id(both_gap.handle());
    const auto derived = units.census_in_transaction(scope, KnowledgeUnitKind::Chunk, both_gap);
    const auto lexical_view = PersistentLexicalReadAccess::capture(lexical, both_gap);
    const auto authoritative = units.primary_census_in_transaction(
        scope, KnowledgeUnitKind::Chunk, both_gap, {16, 16384});
    const auto missing_publication = PersistentLexicalReadAccess::capture_matching_publication(
        lexical, both_gap, expected_publication, 16384);
    both_gap.commit();
    auto both_final = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    expect(both_t0 != 0 && both_t0 == mdbx_txn_id(both_final.handle()) &&
               derived.status == MdbxCanonicalCensusStatus::Complete && derived.units.empty() &&
               lexical_view.index.size() == 0 &&
               authoritative.status == MdbxCanonicalCensusStatus::Complete &&
               authoritative.units.size() == 1 && authoritative.units.front().id == id &&
               !lexical_view.index.find_unit_stats(id) && !missing_publication,
           "matching empty derived sets cannot prove coverage of the primary Chunk");
    both_final.commit();
    by_kind.insert_or_assign(membership.first, membership.second);
}

void test_product_bm25(
    MdbxRawMarkdownProductIngestion& ingestion,
    const std::shared_ptr<MdbxStorageContext>& context,
    const std::filesystem::path& cas
) {
    using Status = MdbxKb0ProductStatus;
    const ScopeId scope{"kb0-product-scope"};
    const RetrievalQuery query{"needles", std::nullopt, 1, {}};
    const std::array<std::string, 2> bodies{
        "# Needles\n\nNeedles needles needles needles.\n",
        "# Evidence\n\nNeedles with verified bytes.\n"
    };
    auto index_options = preflight_store_options<MdbxPersistentLexicalIndexOptions>(context);
    std::array<std::uint8_t, 16> epoch{};
    epoch[0] = 82;
    index_options.descriptor = {{scope, ProjectionKind::Original, LexicalStatisticsEpoch{epoch}},
                                "original", 1, "standard-v1", "lowercase-v1", {1}};
    MdbxPersistentLexicalIndex lexical(index_options);
    MdbxKnowledgeUnitStore units(preflight_store_options<MdbxKnowledgeUnitStoreOptions>(context));
    MdbxProjectionStore projections(preflight_store_options<MdbxProjectionStoreOptions>(context));
    MdbxResourceManifestStorage manifests(
        preflight_store_options<MdbxResourceManifestStorageOptions>(context));
    MdbxResourceArtifactBindingStore joins(
        preflight_store_options<MdbxResourceArtifactBindingStoreOptions>(context));
    auto catalog_options = preflight_store_options<MdbxArtifactCatalogOptions>(context);
    catalog_options.raw_cas_root = cas;
    MdbxArtifactCatalog catalog(catalog_options);
    const MdbxKb0ProductSources sources{lexical, units, projections, manifests, joins, catalog};
    mdbxc::KeyValueTable<std::string, std::string> unrelated{
        context->connection(), "raw_catalog_test_product_unrelated"};
    StandardTokenizer tokenizer;
    ProjectionAwareLexicalRetrieverOptions admission;
    admission.expected_manifest_schema_id =
        "agent_memory.m0_resource_importer.raw_chunks_original@raw_catalog_test";
    MdbxKb0RetrievalFacade facade(context, scope, tokenizer, admission, index_options.table_prefix);
    MdbxKb0TrustedLocalGrant grant{
        "authenticated-reader", "local-consumer", index_options.table_prefix,
        index_options.descriptor.ref, query.text, query.limit,
        std::chrono::steady_clock::time_point::max(), true, true, {}
    };

    std::vector<FlatLexicalUnitInput> publication;
    for(std::size_t i = 0; i < bodies.size(); ++i) {
        const auto suffix = std::to_string(i + 1);
        const auto imported = ingestion.import(ObservedResource{
            scope, ResourceId{"kb0-product:" + suffix}, "https://example.test/kb0-" + suffix + ".md",
            bodies[i], SourceTextOrigin::OriginalText, std::nullopt, 1
        });
        expect(imported.status == RawMarkdownProductImportStatus::Published &&
                   imported.resource && imported.resource->raw_units.size() == 1,
               "KB0 fixture did not publish its real Markdown Chunk");
        const auto id = imported.resource->raw_units.front();
        const auto unit = units.find(id).value();
        const auto projection = projections.list(scope, id, ProjectionKind::Original).at(0);
        const auto& source = unit.sources.at(0);
        const auto& revision = source.resource_revision.value();
        std::vector<std::string> terms;
        for(const auto& token : tokenizer.tokenize(projection.body).tokens) terms.push_back(token.text);
        publication.push_back({scope, id, ProjectionKind::Original, revision.resource_id,
            revision.generation, unit.revision, projection.version, std::move(terms)});
        lexical.upsert(publication.back());
        grant.targets.push_back({id, projection.version, revision, source.excerpt});
    }

    const auto run = [&](const MdbxKb0TrustedLocalGrant* evidence,
                         const MdbxKb0ProductLimits& limits = {}) {
        return facade.retrieve_product_bm25(query, sources, evidence, limits);
    };
    const auto expect_hit = [&](const MdbxKb0ProductResponse& response, std::size_t i) {
        expect(response.status == Status::Complete && response.hits.size() == 1 &&
                   response.hits.front().unit == grant.targets.at(i).unit &&
                   response.hits.front().source_bytes == bodies.at(i),
               "KB0 query did not return the expected verified Markdown bytes");
    };
    const auto expect_refusal = [](const MdbxKb0ProductResponse& response,
                                    Status status, const char* message) {
        expect(response.status == status && response.hits.empty(), message);
    };

    // Keep an independent full replay oracle out of the product execution.
    // Its exact same-T0 publication is derived from the two actual imports.
    std::map<KnowledgeUnitId, FlatLexicalUnitInput> expected;
    for(const auto& row : publication) expected.emplace(row.unit_id, row);
    auto b0_read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    const auto b0 = mdbx_detail::PersistentLexicalReadAccess::capture_matching_publication(
        lexical, b0_read, expected, 16384);
    expect(b0.has_value(), "strict B0 oracle did not match the two imported Chunks");
    PersistentLexicalCandidateOptions rank;
    rank.scoring = PersistentLexicalScoring::Bm25;
    const auto reference = mdbx_detail::score_authorized_reference_lexical_window(
        *b0, query, tokenizer, rank, {grant.targets[0].unit, grant.targets[1].unit}, {4096, 32});
    expect(reference.completeness == PersistentLexicalCandidateCompleteness::Complete &&
               reference.candidates.size() == 2 &&
               reference.candidates[0].identity.knowledge_unit_id == grant.targets[0].unit &&
               reference.candidates[1].identity.knowledge_unit_id == grant.targets[1].unit,
           "strict B0 did not rank both inputs as expected");
    b0_read.commit();

    // Measure the stages independently of the facade. Searching for the
    // minimum via the facade itself would pass if a whole stage went uncharged.
    const auto metadata_ceiling = MdbxKb0ProductLimits{}.metadata_bytes;
    constexpr std::size_t per_value = 64U * 1024U;
    std::size_t census_bytes = 0, publication_bytes = 0, admission_bytes = 0, source_bytes = 0;
    {
        using namespace mdbx_detail;
        auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto census = units.primary_census_in_transaction(scope, KnowledgeUnitKind::Chunk,
            read, {MdbxKb0ProductLimits{}.primary_rows, metadata_ceiling});
        expect(census.status == MdbxCanonicalCensusStatus::Complete &&
                   census.units.size() == bodies.size() && census.bytes_examined > 0,
               "primary census did not fit its fresh metadata envelope");
        census_bytes = census.bytes_examined;
        const auto& target = grant.targets.at(1);
        for(const auto& row : grant.targets) {
            std::size_t remaining = metadata_ceiling;
            const auto projection = ProjectionReadAccess::find_original(projections, scope,
                row.unit, row.projection.projection_revision, read, per_value, &remaining);
            expect(projection && metadata_ceiling - remaining > projection->body.size(),
                   "Original point read did not charge its serialized metadata");
            const auto after_projection = remaining;
            const auto manifest = ResourceManifestReadAccess::find_bounded(
                manifests, row.resource.resource_id, read, per_value, 32, &remaining);
            expect(manifest && remaining < after_projection, "manifest read was not charged");
            const auto canonical_points = metadata_ceiling - remaining;
            publication_bytes += canonical_points;
            if(row.unit == target.unit) {
                const auto before_unit = remaining;
                const auto unit = KnowledgeUnitReadAccess::find_bounded(
                    units, row.unit, read, per_value, &remaining);
                expect(unit && before_unit - remaining > unit->primary_text.size(),
                       "candidate unit point read did not charge its serialized metadata");
                admission_bytes = canonical_points + (before_unit - remaining);
            }
        }
        std::size_t admission_remaining = metadata_ceiling;
        const auto admitted = admit_persistent_lexical_candidate_in_transaction(
            reference.candidates.at(1), scope, *context, index_options.table_prefix,
            units, projections, manifests, read, admission,
            {per_value, per_value, per_value, 32, &admission_remaining});
        expect(admitted.freshness == RevisionBoundFreshness::Current && admitted.source,
               "independent candidate admission failed");
        expect(admission_bytes > 0 && metadata_ceiling - admission_remaining == admission_bytes,
               "candidate admission did not charge each canonical point read");
        RawMarkdownSourceBudget source_budget{
            metadata_ceiling, 1, static_cast<std::uint64_t>(bodies[1].size()), bodies[1].size()};
        const auto prepared = RawMarkdownSourceReadAccess::prepare(
            scope, index_options.table_prefix, {admitted}, joins, catalog, read, source_budget);
        expect(prepared.status == RawMarkdownSourceStatus::Ready && prepared.plan &&
                   source_budget.metadata_bytes < metadata_ceiling,
               "individual source metadata preparation did not fit its fresh envelope");
        source_bytes = metadata_ceiling - source_budget.metadata_bytes;
        read.commit();
    }

    // Both rows are in the ranking population; only the second is eligible
    // in the bounded run. An unrestricted top-1 before eligibility loses it.
    expect_hit(run(&grant), 0);
    auto allowed_only = grant;
    allowed_only.targets.erase(allowed_only.targets.begin());
    MdbxKb0ProductLimits one_candidate;
    one_candidate.candidates = 1;
    expect_hit(run(&allowed_only, one_candidate), 1);
    {
        // A second native writer already owns the environment's write lock.
        // The entire authorized request must finish before that lock is released.
        auto writer = context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
        expect(writer.handle() != nullptr, "write-lock control did not begin its transaction");
        unrelated.insert_or_assign("uncommitted-writer", "pending", writer);
        auto concurrent_read = std::async(std::launch::async, [&] {
            return run(&allowed_only, one_candidate);
        });
        const auto ended = concurrent_read.wait_for(std::chrono::seconds{5});
        writer.rollback();
        const auto result = concurrent_read.get();
        expect(ended == std::future_status::ready, "product read waited for the MDBX writer");
        expect_hit(result, 1);
        expect(!unrelated.find("uncommitted-writer"), "write-lock control unexpectedly committed");
    }
    expect_refusal(run(&grant, one_candidate), Status::BudgetExceeded,
                   "candidate overflow was reported as complete");
    expect_refusal(run(nullptr), Status::AuthorityUnavailable,
                   "missing host grant exposed a hit");
    auto no_population = allowed_only;
    no_population.permits_ranking_population = false;
    expect_refusal(run(&no_population), Status::AuthorityUnavailable,
                   "source permission substituted for ranking-population permission");
    auto no_environment = allowed_only;
    no_environment.permits_environment_influence = false;
    expect_refusal(run(&no_environment), Status::AuthorityUnavailable,
                   "ranking permission substituted for whole-environment acceptance");
    auto expired = allowed_only;
    expired.valid_until = {};
    expect_refusal(run(&expired), Status::AuthorityUnavailable,
                   "expired host evidence exposed a hit");
    auto wrong_range = allowed_only;
    ++wrong_range.targets.front().range.offset;
    expect_refusal(run(&wrong_range), Status::AuthorityUnavailable,
                   "a unit match substituted for exact source-range authority");
    auto wrong_request = allowed_only;
    wrong_request.approved_query = "other-request";
    expect_refusal(run(&wrong_request), Status::AuthorityUnavailable,
                   "authority detached from the approved query was accepted");
    auto unsupported = query;
    unsupported.metadata_filters.push_back({"topic", "evidence"});
    expect_refusal(facade.retrieve_product_bm25(unsupported, sources, &allowed_only),
        Status::UnsupportedQuery, "unsupported filters were not rejected before ranking");

    auto no_match = query;
    no_match.text = "notsupplied";
    auto no_match_grant = allowed_only;
    no_match_grant.approved_query = no_match.text;
    expect_refusal(facade.retrieve_product_bm25(no_match, sources, &no_match_grant),
        Status::Complete, "an independently covered genuine miss did not complete");
    auto foreign_index_options = index_options;
    foreign_index_options.table_prefix = "foreign_lexical_product";
    MdbxPersistentLexicalIndex foreign_lexical(foreign_index_options);
    const MdbxKb0ProductSources foreign_index{foreign_lexical, units, projections, manifests, joins, catalog};
    expect_refusal(facade.retrieve_product_bm25(query, foreign_index, &allowed_only),
        Status::Unavailable, "a same-environment foreign lexical namespace was accepted");
    auto foreign_unit_options = preflight_store_options<MdbxKnowledgeUnitStoreOptions>(context);
    foreign_unit_options.table_prefix = foreign_index_options.table_prefix;
    MdbxKnowledgeUnitStore foreign_units(foreign_unit_options);
    const MdbxKb0ProductSources foreign_canonical{lexical, foreign_units, projections, manifests, joins, catalog};
    expect_refusal(facade.retrieve_product_bm25(query, foreign_canonical, &allowed_only),
        Status::Unavailable, "a same-environment foreign canonical namespace was accepted");
    expect_refusal(facade.retrieve_product_bm25(query, foreign_canonical, &no_environment),
        Status::AuthorityUnavailable, "source validation preceded environment consent");

    auto short_verification = one_candidate;
    short_verification.verification_bytes = bodies[1].size() - 1;
    expect_refusal(run(&allowed_only, short_verification), Status::BudgetExceeded,
                   "whole-object verification cap exposed a hit");
    auto short_census = one_candidate;
    short_census.primary_rows = 1;
    expect_refusal(run(&allowed_only, short_census), Status::BudgetExceeded,
                   "incomplete canonical census exposed a hit");
    auto short_lexical_read = one_candidate;
    short_lexical_read.lexical_bytes = 1;
    expect_refusal(run(&allowed_only, short_lexical_read), Status::BudgetExceeded,
                   "lexical payload cap exposed a hit");

    const auto at_metadata_cap = [&](std::size_t cap) {
        auto limits = one_candidate;
        limits.metadata_bytes = cap;
        return limits;
    };
    const auto through_publication = census_bytes + publication_bytes;
    const auto through_admission = through_publication + admission_bytes;
    const auto complete_metadata = through_admission + source_bytes;
    expect(complete_metadata <= metadata_ceiling, "cumulative metadata fixture exceeds route ceiling");
    const auto miss = [&](std::size_t cap) {
        return facade.retrieve_product_bm25(no_match, sources, &no_match_grant, at_metadata_cap(cap));
    };
    expect_refusal(miss(census_bytes - 1U), Status::BudgetExceeded,
                   "census exceeded aggregate metadata before a no-match");
    expect_refusal(miss(through_publication - 1U), Status::BudgetExceeded,
                   "Original or manifest reads escaped the metadata cap on a no-match");
    expect_refusal(miss(through_publication), Status::Complete,
                   "exact metadata through publication should cover a genuine no-match");
    expect_refusal(run(&allowed_only, at_metadata_cap(through_admission - 1U)), Status::BudgetExceeded,
                   "candidate admission escaped the shared metadata cap");
    expect_refusal(run(&allowed_only, at_metadata_cap(complete_metadata - 1U)), Status::BudgetExceeded,
                   "a late source lookup escaped the shared metadata cap");
    expect_hit(run(&allowed_only, at_metadata_cap(complete_metadata)), 1);
    auto exact_metadata_short_cas = at_metadata_cap(complete_metadata);
    exact_metadata_short_cas.verification_bytes = bodies[1].size() - 1U;
    expect_refusal(run(&allowed_only, exact_metadata_short_cas), Status::BudgetExceeded,
                   "CAS verification cap was masked by the metadata envelope");
    auto short_query = one_candidate;
    short_query.query_bytes = query.text.size() - 1;
    expect_refusal(run(&allowed_only, short_query), Status::BudgetExceeded,
                   "oversized raw query was not refused");
    auto short_posting_construction = one_candidate;
    short_posting_construction.constructed_postings = 1;
    expect_refusal(run(&allowed_only, short_posting_construction), Status::BudgetExceeded,
                   "constructed postings surpassed their bound");
    auto repeated = query;
    repeated.text = "needles needles";
    auto repeated_grant = allowed_only;
    repeated_grant.approved_query = repeated.text;
    auto short_visits = one_candidate;
    short_visits.constructed_postings = 2;
    short_visits.visited_postings = 3;
    expect_refusal(facade.retrieve_product_bm25(repeated, sources, &repeated_grant, short_visits),
        Status::BudgetExceeded, "repeated terms did not debit actual posting visits");

    // Even an unselected denied row is part of the approved BM25 population.
    expect(lexical.erase(grant.targets.front().unit), "KB0 fixture did not create its publication gap");
    expect_refusal(run(&allowed_only, one_candidate), Status::InconsistentSnapshot,
                   "missing lexical publication was reported as complete");
    lexical.upsert(publication.front());

    bool committed = false;
    facade.set_candidate_hook_for_testing([&unrelated, &committed] {
        unrelated.insert_or_assign("unrelated-write", "committed");
        committed = true;
    });
    expect_refusal(run(&allowed_only, one_candidate), Status::InconsistentSnapshot,
                   "T1 released verified bytes across an unrelated MDBX commit");
    facade.set_candidate_hook_for_testing({});
    expect(committed && unrelated.find("unrelated-write").value_or("") == "committed",
           "KB0 T1 test writer did not commit");
    expect_hit(run(&allowed_only, one_candidate), 1);

    // The local environment approval is meaningful even if no write occurs
    // during the operation: a different scope consumes primary physical rows.
    auto census_read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    const auto physical = units.primary_census_in_transaction(scope, KnowledgeUnitKind::Chunk,
        census_read, {one_candidate.primary_rows, one_candidate.primary_bytes});
    expect(physical.status == MdbxCanonicalCensusStatus::Complete && physical.units.size() == 2,
           "whole-environment census control could not measure its initial bound");
    census_read.commit();
    auto exact_census = one_candidate;
    exact_census.primary_rows = physical.primary_rows_examined;
    expect_hit(run(&allowed_only, exact_census), 1);
    expect_refusal(run(&no_environment, exact_census), Status::AuthorityUnavailable,
                   "pre-import census outcome leaked without environment consent");
    const auto out_of_scope = ingestion.import(ObservedResource{
        ScopeId{"other-product-scope"}, ResourceId{"kb0-product:other"},
        "https://example.test/other-product-scope.md", "# Other\n\nAnother scope.\n",
        SourceTextOrigin::OriginalText, std::nullopt, 1});
    expect(out_of_scope.status == RawMarkdownProductImportStatus::Published,
           "whole-environment census control did not import its unrelated Chunk");
    expect_refusal(run(&allowed_only, exact_census), Status::BudgetExceeded,
                   "other-scope primary rows did not consume the physical budget");
    expect_refusal(run(&no_environment, exact_census), Status::AuthorityUnavailable,
                   "post-import census outcome leaked without environment consent");
    expect_hit(run(&allowed_only, one_candidate), 1);
}

void test_product_exact_dot(
    MdbxRawMarkdownProductIngestion& ingestion,
    const std::shared_ptr<MdbxStorageContext>& context,
    const std::filesystem::path& cas
) {
    using Status = MdbxKb0ProductStatus;
    const ScopeId scope{"kb0-exact-dot-scope"};
    const std::string prefix = "raw_catalog_test";
    const std::string index_name = "kb0-exact-dot";
    const std::string generation = "dot-v1";
    const RetrievalQuery query{"", Embedding{{2.0F, 1.0F}}, 1, {}};
    const std::array<std::string, 4> bodies{
        "# Exact leader\n\nHigher dot score.\n",
        "# Tie A\n\nFirst distinct source.\n",
        "# Tie B\n\nSecond distinct source.\n",
        "# Omitted\n\nThe active generation does not cover this Chunk.\n"
    };
    // Both coordinates contribute. Exact dot scores are 6, -1 and -1.
    const std::array<std::vector<float>, 3> vectors{{{2, 2}, {-2, 3}, {1, -3}}};
    ExactIndexSpaceDescriptor space;
    space.model_id = "fixture-dot-model";
    space.recipe_id = "fixture-dot-recipe";
    space.dimensions = 2;
    space.scope_id = scope;

    MdbxExactIndexGenerationStore exact(context, index_name, prefix);
    MdbxKnowledgeUnitStore units(preflight_store_options<MdbxKnowledgeUnitStoreOptions>(context));
    MdbxProjectionStore projections(preflight_store_options<MdbxProjectionStoreOptions>(context));
    MdbxResourceManifestStorage manifests(
        preflight_store_options<MdbxResourceManifestStorageOptions>(context));
    MdbxResourceArtifactBindingStore joins(
        preflight_store_options<MdbxResourceArtifactBindingStoreOptions>(context));
    auto catalog_options = preflight_store_options<MdbxArtifactCatalogOptions>(context);
    catalog_options.raw_cas_root = cas;
    MdbxArtifactCatalog catalog(catalog_options);
    const MdbxKb0ExactDotSources sources{exact, units, projections, manifests, joins, catalog};
    mdbxc::KeyValueTable<std::string, std::string> unrelated{
        context->connection(), prefix + "_product_unrelated"};
    StandardTokenizer tokenizer;
    ProjectionAwareLexicalRetrieverOptions admission;
    admission.expected_manifest_schema_id =
        "agent_memory.m0_resource_importer.raw_chunks_original@" + prefix;
    MdbxKb0RetrievalFacade facade(context, scope, tokenizer, admission, prefix);
    MdbxKb0TrustedLocalExactDotGrant grant{
        "authenticated-reader", "local-consumer", prefix, index_name, generation, space,
        query.embedding->values, query.limit, std::chrono::steady_clock::time_point::max(),
        true, true, {}
    };

    const auto import = [&](std::size_t i) {
        const auto suffix = std::to_string(i + 1U);
        auto result = ingestion.import(ObservedResource{
            scope, ResourceId{"kb0-exact-dot:" + suffix}, "https://example.test/exact-dot-" + suffix + ".md",
            bodies.at(i), SourceTextOrigin::OriginalText, std::nullopt, 1
        });
        expect(result.status == RawMarkdownProductImportStatus::Published && result.artifact &&
                   result.resource && result.resource->raw_units.size() == 1,
               "Exact Dot fixture did not publish its real Markdown Chunk");
        return result;
    };
    std::array<std::filesystem::path, vectors.size()> cas_paths;
    std::vector<ExactIndexVectorInput> inputs;
    for(std::size_t i = 0; i < vectors.size(); ++i) {
        const auto imported = import(i);
        const auto id = imported.resource->raw_units.front();
        const auto unit = units.find(id).value();
        const auto projection = projections.list(scope, id, ProjectionKind::Original).at(0);
        const auto& source = unit.sources.at(0);
        grant.targets.push_back({id, projection.version, source.resource_revision.value(), source.excerpt});
        inputs.push_back({id, unit.revision, vectors[i]});
        const auto digest = imported.artifact->artifact.id.value().substr(7);
        cas_paths[i] = cas / "sha256" / digest.substr(0, 2) / (digest + ".raw");
    }
    const std::size_t tie_first = grant.targets[1].unit < grant.targets[2].unit ? 1 : 2;
    const std::size_t tie_last = tie_first == 1 ? 2 : 1;
    // The greater norm makes the later negative score better under cosine.
    // Always put that vector on the ID Dot must order second within the tie.
    if(tie_last != 1) std::swap(inputs[1].values, inputs[2].values);
    // Store the lower-ranked tie first to rule out generation append order.
    const auto select = [&](const std::string& id) {
        exact.begin(id, space, inputs.size());
        exact.append(id, {inputs[tie_last], inputs[0], inputs[tie_first]});
        exact.complete(id);
        exact.activate(id, space);
    };
    select(generation);

    const auto run = [&](const MdbxKb0TrustedLocalExactDotGrant* evidence,
                         const MdbxKb0ExactDotLimits& limits = {}) {
        return facade.retrieve_product_exact_dot(query, sources, evidence, limits);
    };
    const auto expect_hits = [&](const MdbxKb0ProductResponse& response,
                                 const std::vector<std::size_t>& ordered) {
        expect(response.status == Status::Complete && response.hits.size() == ordered.size(),
               "Exact Dot did not return the expected completed top-K");
        for(std::size_t i = 0; i < ordered.size(); ++i) {
            expect(response.hits[i].unit == grant.targets[ordered[i]].unit &&
                       response.hits[i].source_bytes == bodies[ordered[i]],
                   "Exact Dot did not return ordered canonical units and verified bytes");
        }
    };
    const auto expect_refusal = [](const MdbxKb0ProductResponse& response, Status status,
                                    const char* message) {
        expect(response.status == status && response.hits.empty(), message);
    };
    expect_hits(run(&grant), {0});
    auto all_query = query;
    all_query.limit = vectors.size();
    auto all_grant = grant;
    all_grant.approved_limit = all_query.limit;
    expect_hits(facade.retrieve_product_exact_dot(all_query, sources, &all_grant), {0, tie_first, tie_last});

    auto denied_leader = grant;
    denied_leader.targets.erase(denied_leader.targets.begin());
    expect_hits(run(&denied_leader), {tie_first});
    auto single = grant;
    single.targets = {grant.targets[tie_last]};
    MdbxKb0ExactDotLimits exactly_one;
    exactly_one.common.candidates = 1;
    exactly_one.score_coordinates = space.dimensions;
    expect_hits(run(&single, exactly_one), {tie_last});
    auto unrelated_lexical_caps = exactly_one;
    unrelated_lexical_caps.common.lexical_bytes = std::numeric_limits<std::size_t>::max();
    unrelated_lexical_caps.common.constructed_postings = 0;
    unrelated_lexical_caps.common.visited_postings = 0;
    expect_hits(run(&single, unrelated_lexical_caps), {tie_last});

    auto denied_all = grant;
    denied_all.targets.clear();
    expect_hits(run(&denied_all), {});
    expect_refusal(run(nullptr), Status::AuthorityUnavailable,
                   "Exact Dot exposed a result without host evidence");
    auto wrong = single;
    wrong.approved_embedding.front() = -2.0F;
    expect_refusal(run(&wrong), Status::AuthorityUnavailable,
                   "authority granted for a different embedding was accepted");
    auto zero_query = query;
    zero_query.embedding->values.back() = 0.0F;
    wrong.approved_embedding = zero_query.embedding->values;
    expect_hits(facade.retrieve_product_exact_dot(zero_query, sources, &wrong), {tie_last});
    zero_query.embedding->values.back() = -0.0F;
    expect_refusal(facade.retrieve_product_exact_dot(zero_query, sources, &wrong),
                   Status::AuthorityUnavailable, "float equality substituted for approval of exact FP32 bytes");
    wrong = single;
    ++wrong.approved_limit;
    expect_refusal(run(&wrong), Status::AuthorityUnavailable,
                   "authority granted for a different K was accepted");
    wrong = single;
    wrong.valid_until = {};
    expect_refusal(run(&wrong), Status::AuthorityUnavailable,
                   "expired Exact Dot evidence exposed a result");
    wrong = single;
    wrong.permits_ranking_population = false;
    expect_refusal(run(&wrong), Status::AuthorityUnavailable,
                   "permission for one exact source substituted for ranking-population consent");
    wrong = single;
    wrong.permits_environment_influence = false;
    expect_refusal(run(&wrong), Status::AuthorityUnavailable,
                   "ranking-population consent substituted for whole-environment acceptance");
    wrong = single;
    wrong.population.scope_id = ScopeId{"another-scope"};
    expect_refusal(run(&wrong), Status::AuthorityUnavailable,
                   "an Exact Dot grant crossed the approved scope");
    wrong = single;
    ++wrong.targets.front().range.offset;
    expect_refusal(run(&wrong), Status::AuthorityUnavailable,
                   "permission for an exact unit substituted for exact source-range authority");
    auto unauthorized_query = query;
    unauthorized_query.text = "lexical fallback is not implicit";
    expect_refusal(facade.retrieve_product_exact_dot(unauthorized_query, sources, &single),
        Status::UnsupportedQuery, "Exact Dot accepted a hybrid request");
    unauthorized_query = query;
    unauthorized_query.metadata_filters.push_back({"topic", "evidence"});
    expect_refusal(facade.retrieve_product_exact_dot(unauthorized_query, sources, &single),
        Status::UnsupportedQuery, "Exact Dot accepted an unsupported metadata filter");
    unauthorized_query = query;
    unauthorized_query.embedding->values.front() = std::numeric_limits<float>::infinity();
    wrong = single;
    wrong.approved_embedding = unauthorized_query.embedding->values;
    expect_refusal(facade.retrieve_product_exact_dot(unauthorized_query, sources, &wrong),
        Status::UnsupportedQuery, "Exact Dot scored a non-finite query even with host approval");

    MdbxExactIndexGenerationStore foreign(context, "different-dot-index", prefix);
    const MdbxKb0ExactDotSources foreign_sources{foreign, units, projections, manifests, joins, catalog};
    expect_refusal(facade.retrieve_product_exact_dot(query, foreign_sources, &single), Status::Unavailable,
                   "an unrelated index in the same environment was used as the approved population");

    auto limited = exactly_one;
    limited.generation_payload_bytes = 1;
    expect_refusal(run(&single, limited), Status::BudgetExceeded,
                   "Exact Dot bypassed its generation read envelope");
    limited = exactly_one;
    limited.binding_input_bytes = 1;
    expect_refusal(run(&single, limited), Status::BudgetExceeded,
                   "Exact Dot bypassed its canonical binding envelope");
    limited = exactly_one;
    --limited.score_coordinates;
    expect_refusal(run(&single, limited), Status::BudgetExceeded,
                   "Exact Dot bypassed its coordinate envelope");
    limited = exactly_one;
    limited.score_coordinates *= denied_leader.targets.size();
    expect_refusal(run(&denied_leader, limited), Status::BudgetExceeded,
                   "Exact Dot truncated its candidate window to report Complete");
    limited = exactly_one;
    limited.common.primary_rows = 1;
    expect_refusal(run(&single, limited), Status::BudgetExceeded,
                   "Exact Dot bypassed its primary census envelope");
    limited = exactly_one;
    limited.common.metadata_bytes = 1;
    expect_refusal(run(&single, limited), Status::BudgetExceeded,
                   "Exact Dot bypassed its aggregate metadata envelope");
    limited = exactly_one;
    limited.common.verification_bytes = bodies[tie_last].size() - 1U;
    expect_refusal(run(&single, limited), Status::BudgetExceeded,
                   "Exact Dot bypassed its CAS verification envelope");

    // The failed object is outside K=1. It must still be verified, and its
    // absence must suppress the already verified leading result.
    auto held = cas_paths[tie_last];
    held += ".held";
    std::filesystem::rename(cas_paths[tie_last], held);
    const auto no_cas = run(&grant);
    std::filesystem::rename(held, cas_paths[tie_last]);
    expect_refusal(no_cas, Status::SourceUnavailable,
                   "Exact Dot released a prefix despite a missing lower-ranked source");
    expect_hits(run(&grant), {0});

    bool committed = false;
    facade.set_candidate_hook_for_testing([&] {
        unrelated.insert_or_assign("exact-dot-unrelated-write", "committed");
        committed = true;
    });
    expect_refusal(run(&single), Status::InconsistentSnapshot,
                   "Exact Dot released verified bytes across an MDBX commit after T0");
    facade.set_candidate_hook_for_testing({});
    expect(committed && unrelated.find("exact-dot-unrelated-write").value_or("") == "committed",
           "Exact Dot T1 test writer did not commit");
    expect_hits(run(&single), {tie_last});

    // A compatible selection change invalidates a grant even when the new
    // generation binds the exact same population and vectors.
    select("dot-v2");
    expect_refusal(run(&single), Status::AuthorityUnavailable,
                   "an old generation grant survived activation of another generation");
    single.generation_id = "dot-v2";
    expect_hits(run(&single), {tie_last});
    wrong = single;
    wrong.population.recipe_id = "different-dot-recipe";
    expect_refusal(run(&wrong), Status::InconsistentSnapshot,
                   "a mismatched embedding space was accepted");

    // Pin still succeeds: every retained row was valid and the selection did
    // not change. Only independent canonical enumeration reveals the gap.
    (void)import(bodies.size() - 1U);
    const auto retained = exact.pin(space);
    expect(retained.generation_id() == single.generation_id && retained.size() == vectors.size(),
           "omission control did not retain the old selected generation");
    expect_refusal(run(&single), Status::InconsistentSnapshot,
                   "Exact Dot reported Complete despite an omitted active Chunk");
}

void test_product_hybrid(
    MdbxRawMarkdownProductIngestion& ingestion,
    const std::shared_ptr<MdbxStorageContext>& context,
    const std::filesystem::path& cas
) {
    using Status = MdbxKb0ProductStatus;
    const ScopeId scope{"kb0-hybrid-scope"};
    const std::string prefix = "raw_catalog_test";
    const std::string index_name = "kb0-hybrid-exact";
    const std::string generation = "hybrid-dot-v1";
    const RetrievalQuery query{"needle", Embedding{{1.0F, 0.0F}}, 1, {}};
    const std::array<std::string, 5> bodies{
        "# Fixture\n\nneedle needle needle needle.\n",
        "# Fixture\n\nneedle needle needle other.\n",
        "# Fixture\n\nneedle other other other.\n",
        "# Fixture\n\nneedle needle other other.\n",
        "# Fixture\n\nother other other other.\n"
    };
    // Equal token lengths isolate BM25 TF. The same canonical Chunks have
    // Dot scores A=2, B=4, C=5, D=3, E=1 for the frozen query.
    const std::array<float, 5> scores{2, 4, 5, 3, 1};
    auto lexical_options = preflight_store_options<MdbxPersistentLexicalIndexOptions>(context);
    std::array<std::uint8_t, 16> epoch{};
    epoch[0] = 83;
    lexical_options.descriptor = {{scope, ProjectionKind::Original, LexicalStatisticsEpoch{epoch}},
        "original", 1, "standard-v1", "lowercase-v1", {1}};
    ExactIndexSpaceDescriptor space;
    space.model_id = "fixture-hybrid-model";
    space.recipe_id = "fixture-hybrid-recipe";
    space.dimensions = 2;
    space.scope_id = scope;

    MdbxPersistentLexicalIndex lexical(lexical_options);
    MdbxExactIndexGenerationStore exact(context, index_name, prefix);
    MdbxKnowledgeUnitStore units(preflight_store_options<MdbxKnowledgeUnitStoreOptions>(context));
    MdbxProjectionStore projections(preflight_store_options<MdbxProjectionStoreOptions>(context));
    MdbxResourceManifestStorage manifests(
        preflight_store_options<MdbxResourceManifestStorageOptions>(context));
    MdbxResourceArtifactBindingStore joins(
        preflight_store_options<MdbxResourceArtifactBindingStoreOptions>(context));
    auto catalog_options = preflight_store_options<MdbxArtifactCatalogOptions>(context);
    catalog_options.raw_cas_root = cas;
    MdbxArtifactCatalog catalog(catalog_options);
    const MdbxKb0HybridSources sources{lexical, exact, units, projections, manifests, joins, catalog};
    const MdbxKb0ProductSources lexical_sources{lexical, units, projections, manifests, joins, catalog};
    const MdbxKb0ExactDotSources exact_sources{exact, units, projections, manifests, joins, catalog};
    StandardTokenizer tokenizer;
    ProjectionAwareLexicalRetrieverOptions admission;
    admission.expected_manifest_schema_id =
        "agent_memory.m0_resource_importer.raw_chunks_original@" + prefix;
    MdbxKb0RetrievalFacade facade(context, scope, tokenizer, admission, prefix);
    const auto deadline = std::chrono::steady_clock::time_point::max();
    MdbxKb0TrustedLocalHybridGrant grant{
        {"authenticated-reader", "local-consumer", prefix, lexical_options.descriptor.ref,
         query.text, query.limit, deadline, true, true, {}},
        {"authenticated-reader", "local-consumer", prefix, index_name, generation, space,
         query.embedding->values, query.limit, deadline, true, true, {}},
        MdbxKb0HybridFusion::ReciprocalRank60
    };
    std::array<FlatLexicalUnitInput, bodies.size()> lexical_rows;
    std::vector<ExactIndexVectorInput> exact_rows(bodies.size());
    grant.lexical.targets.resize(bodies.size());
    // Import C before A so numeric tie-breaking cannot be reduced to the
    // first appearance of the tied pair in the lexical ranking.
    for(const std::size_t i : {2, 0, 1, 3, 4}) {
        const auto suffix = std::to_string(i + 1U);
        const auto imported = ingestion.import(ObservedResource{
            scope, ResourceId{"kb0-hybrid:" + suffix}, "https://example.test/hybrid-" + suffix + ".md",
            bodies[i], SourceTextOrigin::OriginalText, std::nullopt, 1
        });
        expect(imported.status == RawMarkdownProductImportStatus::Published && imported.resource &&
                   imported.resource->raw_units.size() == 1,
               "Hybrid fixture did not publish its real Markdown Chunk");
        const auto id = imported.resource->raw_units.front();
        const auto unit = units.find(id).value();
        const auto projection = projections.list(scope, id, ProjectionKind::Original).at(0);
        const auto& source = unit.sources.at(0);
        const auto& revision = source.resource_revision.value();
        std::vector<std::string> tokens;
        for(const auto& token : tokenizer.tokenize(projection.body).tokens) tokens.push_back(token.text);
        lexical_rows[i] = {scope, id, ProjectionKind::Original, revision.resource_id,
            revision.generation, unit.revision, projection.version, std::move(tokens)};
        lexical.upsert(lexical_rows[i]);
        exact_rows[i] = {id, unit.revision, {scores[i], 0.0F}};
        grant.lexical.targets[i] = {id, projection.version, revision, source.excerpt};
    }
    grant.exact.targets = grant.lexical.targets;
    std::reverse(grant.exact.targets.begin(), grant.exact.targets.end());
    const auto activate = [&](const std::string& id, const std::vector<ExactIndexVectorInput>& rows) {
        exact.begin(id, space, rows.size());
        exact.append(id, rows);
        exact.complete(id);
        exact.activate(id, space);
    };
    activate(generation, exact_rows);

    const auto run = [&](const MdbxKb0TrustedLocalHybridGrant* evidence,
                         const MdbxKb0ExactDotLimits& limits = {}) {
        return facade.retrieve_product_hybrid(query, sources, evidence, limits);
    };
    const auto expect_hits = [&](const MdbxKb0ProductResponse& response,
                                 const std::vector<std::size_t>& ordered) {
        expect(response.status == Status::Complete && response.hits.size() == ordered.size(),
               "Hybrid fixture did not produce the expected complete ordered window");
        for(std::size_t i = 0; i < ordered.size(); ++i) {
            expect(response.hits[i].unit == grant.lexical.targets[ordered[i]].unit &&
                       response.hits[i].source_bytes == bodies[ordered[i]],
                   "Hybrid order or verified source bytes differed from the control");
        }
    };
    const auto expect_refusal = [](const MdbxKb0ProductResponse& response, Status status,
                                    const char* message) {
        expect(response.status == status && response.hits.empty(), message);
    };

    auto all_query = query;
    all_query.limit = bodies.size();
    auto all = grant;
    all.lexical.approved_limit = all.exact.approved_limit = all_query.limit;
    auto lexical_query = all_query;
    lexical_query.embedding.reset();
    auto exact_query = all_query;
    exact_query.text.clear();
    expect_hits(facade.retrieve_product_bm25(lexical_query, lexical_sources, &all.lexical), {0, 1, 3, 2});
    expect_hits(facade.retrieve_product_exact_dot(exact_query, exact_sources, &all.exact), {2, 1, 3, 0, 4});
    expect_refusal(facade.retrieve_product_bm25(all_query, lexical_sources, &all.lexical),
                   Status::UnsupportedQuery, "standalone BM25 implicitly dispatched a Hybrid query");
    expect_refusal(facade.retrieve_product_exact_dot(all_query, exact_sources, &all.exact),
                   Status::UnsupportedQuery, "standalone Exact Dot implicitly dispatched a Hybrid query");
    expect_refusal(facade.retrieve_product_hybrid(lexical_query, sources, &all),
                   Status::UnsupportedQuery, "Hybrid implicitly fell back when the embedding was absent");
    expect_refusal(facade.retrieve_product_hybrid(exact_query, sources, &all),
                   Status::UnsupportedQuery, "Hybrid implicitly fell back when the text was absent");

    // With k=60, B has 2/62, A and C both have 1/61 + 1/64,
    // D has 2/63, and E (no lexical rank) has 1/65. Cross-multiplying
    // gives B > A=C > D > E; neither route's first result may win.
    static_assert(2 * 61 * 64 > (61 + 64) * 62 &&
                  (61 + 64) * 63 > 2 * 61 * 64 && 2 * 65 > 63,
                  "incorrect closed-form RRF fixture order");
    const std::size_t tie_first = grant.lexical.targets[0].unit < grant.lexical.targets[2].unit ? 0 : 2;
    const std::size_t tie_last = tie_first == 0 ? 2 : 0;
    expect(tie_first == 2, "fixture did not invert lexical appearance and numeric tie order");
    expect_hits(run(&grant), {1});
    MdbxKb0ExactDotLimits tight;
    tight.common.candidates = bodies.size();
    tight.common.cas_opens = bodies.size();
    tight.common.query_bytes = query.text.size() + query.embedding->values.size() * sizeof(float);
    tight.common.verification_bytes = 0;
    for(const auto& body : bodies) tight.common.verification_bytes += body.size();
    tight.common.result_bytes = tight.common.verification_bytes;
    expect_hits(facade.retrieve_product_hybrid(all_query, sources, &all, tight),
                {1, tie_first, tie_last, 3, 4});

    // Measure the exact metadata threshold from the individual stores, not by
    // probing the facade. That would miss a whole stage escaping the counter.
    {
        using namespace mdbx_detail;
        constexpr auto ceiling = MdbxKb0ProductLimits{};
        constexpr std::size_t per_value = 64U * 1024U;
        auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto census = units.primary_census_in_transaction(scope, KnowledgeUnitKind::Chunk,
            read, {ceiling.primary_rows, ceiling.primary_bytes});
        expect(census.status == MdbxCanonicalCensusStatus::Complete && census.units.size() == bodies.size(),
               "Hybrid metadata control did not census its canonical population");
        RawMarkdownSourceBudget budget{ceiling.metadata_bytes - census.bytes_examined,
            tight.common.cas_opens, tight.common.verification_bytes, tight.common.result_bytes};
        const auto charge_original_and_manifest = [&](const MdbxKb0ProductTarget& target) {
            const auto original = ProjectionReadAccess::find_original(projections, scope, target.unit,
                target.projection.projection_revision, read, per_value, &budget.metadata_bytes);
            const auto manifest = ResourceManifestReadAccess::find_bounded(manifests,
                target.resource.resource_id, read, per_value, 32, &budget.metadata_bytes);
            expect(original && manifest, "Hybrid metadata control lost an active Original or manifest");
        };
        for(const auto& target : grant.lexical.targets) charge_original_and_manifest(target);
        // The independent standalone result above proves precisely A through D
        // are lexical matches. Exact reuses the already admitted T0 originals.
        for(std::size_t i = 0; i + 1U < bodies.size(); ++i) {
            const auto& target = grant.lexical.targets[i];
            expect(KnowledgeUnitReadAccess::find_bounded(units, target.unit, read,
                       per_value, &budget.metadata_bytes).has_value(), "Hybrid metadata control lost a BM25 unit");
            charge_original_and_manifest(target);
        }
        std::vector<RevisionBoundRetrievalResult> union_sources;
        for(const auto& unit : census.units)
            union_sources.push_back(make_current_original_summary(unit, unit.sources.front(), 0.0F));
        const auto prepared = RawMarkdownSourceReadAccess::prepare(scope, prefix, union_sources,
            joins, catalog, read, budget);
        expect(prepared.status == RawMarkdownSourceStatus::Ready && prepared.plan,
               "Hybrid metadata control could not prepare the union once");
        tight.common.metadata_bytes = ceiling.metadata_bytes - budget.metadata_bytes;
        read.commit();
    }
    expect_hits(facade.retrieve_product_hybrid(all_query, sources, &all, tight),
                {1, tie_first, tie_last, 3, 4});
    auto limited = tight;
    --limited.common.metadata_bytes;
    expect_refusal(run(&grant, limited), Status::BudgetExceeded,
                   "Hybrid reset or skipped a stage of the cumulative metadata envelope");
    limited = tight;
    --limited.common.cas_opens;
    expect_refusal(run(&grant, limited), Status::BudgetExceeded,
                   "a short shared CAS envelope allowed partial Hybrid release before final K");
    limited = tight;
    --limited.common.query_bytes;
    expect_refusal(run(&grant, limited), Status::BudgetExceeded,
                   "Hybrid checked the query components separately instead of their combined cap");
    limited = tight;
    --limited.common.candidates;
    expect_refusal(run(&grant, limited), Status::BudgetExceeded,
                   "a partial candidate window received Complete");
    limited = tight;
    limited.generation_payload_bytes = 1;
    expect_refusal(run(&grant, limited), Status::BudgetExceeded,
                   "Exact budget exhaustion fell back to lexical retrieval");
    limited = tight;
    limited.common.lexical_bytes = 1;
    expect_refusal(run(&grant, limited), Status::BudgetExceeded,
                   "lexical budget exhaustion fell back to Exact Dot");

    expect_refusal(run(nullptr), Status::AuthorityUnavailable,
                   "Hybrid did not require a separate host grant");
    auto denied_leader = grant;
    const auto deny_b = [&](auto& targets) {
        targets.erase(std::remove_if(targets.begin(), targets.end(), [&](const auto& entry) {
            return entry.unit == grant.lexical.targets[1].unit;
        }), targets.end());
    };
    deny_b(denied_leader.lexical.targets);
    deny_b(denied_leader.exact.targets);
    expect_hits(run(&denied_leader), {tie_first});
    auto wrong = grant;
    deny_b(wrong.exact.targets);
    expect_refusal(run(&wrong), Status::AuthorityUnavailable,
                   "different source grants were unioned or intersected by Hybrid");
    wrong = grant;
    ++wrong.exact.targets.front().range.offset;
    expect_refusal(run(&wrong), Status::AuthorityUnavailable,
                   "matching ID sets substituted for exact matching source authorities");
    wrong = grant;
    wrong.exact.authenticated_subject = "different-reader";
    expect_refusal(run(&wrong), Status::AuthorityUnavailable,
                   "Hybrid combined grants from different subjects");
    wrong = grant;
    wrong.exact.audience = "different-consumer";
    expect_refusal(run(&wrong), Status::AuthorityUnavailable,
                   "Hybrid combined grants for different audiences");
    wrong = grant;
    wrong.approved_fusion = MdbxKb0HybridFusion::Unspecified;
    expect_refusal(run(&wrong), Status::AuthorityUnavailable,
                   "two independent ranker grants substituted for explicit fusion approval");

    auto miss_query = all_query;
    miss_query.text = "nonexistentfixtureword";
    auto lexical_miss = all;
    lexical_miss.lexical.approved_query = miss_query.text;
    expect_hits(facade.retrieve_product_hybrid(miss_query, sources, &lexical_miss), {2, 1, 3, 0, 4});

    // E has no lexical rank. Its row is still part of BOTH complete
    // populations, and neither individually healthy arm can mask the gap.
    expect(lexical.erase(lexical_rows.back().unit_id), "could not open a lexical publication gap");
    expect_hits(facade.retrieve_product_exact_dot(exact_query, exact_sources, &all.exact), {2, 1, 3, 0, 4});
    expect_refusal(run(&grant), Status::InconsistentSnapshot,
                   "Hybrid accepted an incomplete lexical publication");
    lexical.upsert(lexical_rows.back());
    exact_rows.pop_back();
    const std::string incomplete_generation = "hybrid-dot-incomplete";
    activate(incomplete_generation, exact_rows);
    auto omitted = grant;
    omitted.exact.generation_id = incomplete_generation;
    expect(exact.pin(space).size() == exact_rows.size(), "Exact Dot omission fixture was not internally valid");
    expect_hits(facade.retrieve_product_bm25(lexical_query, lexical_sources, &all.lexical), {0, 1, 3, 2});
    expect_refusal(run(&omitted), Status::InconsistentSnapshot,
                   "Hybrid accepted a complete generation missing a canonical Chunk");
    exact.activate(generation, space);
    expect_hits(run(&grant), {1});

    mdbxc::KeyValueTable<std::string, std::string> unrelated{
        context->connection(), prefix + "_product_unrelated"};
    bool committed = false;
    facade.set_candidate_hook_for_testing([&] {
        unrelated.insert_or_assign("hybrid-unrelated-write", "committed");
        committed = true;
    });
    expect_refusal(run(&grant), Status::InconsistentSnapshot,
                   "Hybrid released verified bytes across an MDBX commit after common T0");
    facade.set_candidate_hook_for_testing({});
    expect(committed && unrelated.find("hybrid-unrelated-write").value_or("") == "committed",
           "Hybrid T1 test writer did not commit");
    expect_hits(run(&grant), {1});
}

#ifdef AGENT_MEMORY_INTERNAL_PRODUCT_COMPACT
// Test-only differential model. There is deliberately no Product fast path:
// no current writer registry can attest completeness of every mutation.
void test_coverage_contract(const std::shared_ptr<MdbxStorageContext>& context,
                            const std::string& prefix,
                            const mdbx_detail::CompactInt8Descriptor& profile,
                            const std::vector<mdbx_detail::CompactCanonicalBinding>& canonical,
                            const std::vector<mdbx_detail::CompactCanonicalBinding>& derived) {
    using namespace mdbx_detail;
    std::vector<MdbxResourceFrontierInput> inputs;
    for(const auto& item : canonical)
        inputs.push_back({item.unit, item.projection.unit_revision_at_build, item.source});
    MdbxResourceFrontierSnapshotReader reader(context, prefix);
    const auto roots = reader.read(profile.scope, inputs);
    expect(roots.status == MdbxResourceFrontierSnapshotStatus::Available && roots.snapshot &&
           roots.snapshot->authentic_for(context, prefix) && roots.snapshot->entries.size() == inputs.size(),
           "authoritative input roots unavailable");
    const auto root_identity = sha256(roots.snapshot->identity_token());

    // A population commitment must not depend on physical posting order.
    // Reuse the production typed binding encoder in this single-block probe.
    const auto commit = [&](auto rows) -> std::optional<CompactDigest> {
        if(rows.empty() || rows.size() > compact_int8_rows_per_block) return std::nullopt;
        std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.unit < b.unit; });
        for(std::size_t i = 1; i < rows.size(); ++i)
            if(rows[i - 1].unit == rows[i].unit) return std::nullopt;
        auto shape = profile;
        shape.documents = static_cast<std::uint32_t>(rows.size());
        const auto bytes = encode_compact_bindings(shape, 0, rows);
        Sha256Accumulator digest;
        digest.update("coverage.v1.original-chunk");
        const auto descriptor = compact_int8_profile(shape);
        digest.update({reinterpret_cast<const char*>(descriptor.data()), descriptor.size()});
        digest.update({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
        return digest.finish();
    };
    const auto population = commit(canonical);
    expect(population.has_value() && commit(derived) == population, "initial population mismatch");
    struct Frontier {
        std::uint64_t sequence;
        CompactDigest roots;
        std::optional<CompactDigest> population;
        std::optional<CompactDigest> coverage;
        bool published;
    };
    const Frontier t0{1, root_identity, population, commit(derived), true};
    enum class Decision { Census, Refuse, Covered };
    const auto compare = [&](const Frontier& t1, bool every_writer_participates) {
        if(!every_writer_participates) return Decision::Census;
        if(!t1.published || t1.sequence != t0.sequence || t1.roots != t0.roots ||
           t1.population != t0.population || t1.coverage != t1.population) return Decision::Refuse;
        return Decision::Covered;
    };
    expect(compare(t0, false) == Decision::Census, "unqualified writer coverage bypassed census");
    auto changes = derived;
    std::reverse(changes.begin(), changes.end());
    auto t1 = t0;
    t1.coverage = commit(changes);
    expect(compare(t1, true) == Decision::Covered, "unrelated mutation changed scoped evidence");
    changes.pop_back();
    t1.coverage = commit(changes);
    expect(compare(t1, true) == Decision::Refuse, "omitted canonical unit");
    changes.push_back(changes.front());
    t1.coverage = commit(changes);
    expect(!t1.coverage && compare(t1, true) == Decision::Refuse, "duplicate replaced missing unit");
    changes.back().unit = KnowledgeUnitId{UINT64_MAX - 1};
    t1.coverage = commit(changes);
    expect(t1.coverage && compare(t1, true) == Decision::Refuse, "same-count wrong population");
    changes = canonical;
    changes.push_back(changes.front());
    changes.back().unit = KnowledgeUnitId{UINT64_MAX - 1};
    t1 = t0;
    t1.population = commit(changes);
    expect(compare(t1, true) == Decision::Refuse, "unselected new potential leader");
    changes = canonical;
    changes.back().projection.projection_revision++;
    t1.coverage = t1.population = commit(changes);
    expect(compare(t1, true) == Decision::Refuse, "both witnesses advanced past T0");
    t1 = t0;
    t1.sequence += 2;
    expect(compare(t1, true) == Decision::Refuse, "ABA sequence was ignored");
    t1 = t0;
    t1.roots.back() ^= 1;
    expect(compare(t1, true) == Decision::Refuse, "root mutation was ignored");
    t1 = t0;
    t1.published = false;
    expect(compare(t1, true) == Decision::Refuse, "partial publication was accepted");
}

// Proof-of-cost only. The caller owns a trusted publication of the logical
// object digest and the ordered block digests. Never use as a CAS authority.
void test_immutable_range(const std::filesystem::path& file, const std::string& trusted) {
    constexpr std::size_t width = 8;
    const auto identity = sha256(trusted);
    std::vector<mdbx_detail::CompactDigest> leaves;
    for(std::size_t i = 0; i < trusted.size(); i += width)
        leaves.push_back(sha256(trusted.substr(i, width)));
    auto verify = [&](const auto& expected, std::size_t offset, std::size_t length,
                      std::size_t budget) -> std::optional<std::string> {
        if(expected != identity || !length || offset > trusted.size() || length > trusted.size() - offset ||
           std::filesystem::file_size(file) != trusted.size()) return std::nullopt;
        const auto first = offset / width;
        const auto end = (offset + length - 1) / width;
        std::ifstream input(file, std::ios::binary);
        input.seekg(static_cast<std::streamoff>(first * width));
        std::string opened;
        for(auto index = first; index <= end; ++index) {
            const auto used = std::min(width, trusted.size() - index * width);
            if(used > budget) return std::nullopt;
            budget -= used;
            std::string block(used, ' ');
            if(!input.read(block.data(), static_cast<std::streamsize>(used)) || sha256(block) != leaves.at(index))
                return std::nullopt;
            opened += block;
        }
        return opened.substr(offset % width, length);
    };
    expect(verify(identity, 6, 4, 16) == trusted.substr(6, 4) &&
           !verify(identity, 6, 4, 15) && !verify(identity, 6, SIZE_MAX, 16) &&
           !verify(sha256("foreign"), 6, 4, 16), "range boundary failed");
    std::swap(leaves[0], leaves[1]);
    expect(!verify(identity, 6, 4, 16), "wrong range block accepted");
}

int test_product_compact_process(int argc, char** argv) try {
    using namespace mdbx_detail;
    using namespace index_detail;
    using Status = MdbxKb0ProductStatus;
    const std::string mode = argv[1];
    const bool scale = mode.find("-scale-") != std::string::npos;
    const auto count = scale ? static_cast<std::uint32_t>(std::stoul(mode.substr(mode.rfind('-') + 1))) : 3U;
    expect(count >= 3 && count <= 64, "invalid audit population");
    const bool building = mode == "compact-build" || mode == "compact-build-alt" ||
                          mode.find("compact-build-scale-") == 0;
    expect((building && argc == 3) || ((mode == "compact-query" || mode == "compact-query-alt" || scale) && argc == 4),
           "invalid Product Compact process fixture arguments");
    const auto root = std::filesystem::path{argv[2]};
    const auto database = root / "product.mdbx";
    const auto cas = root / "cas";
    const auto context = MdbxStorageContext::open(database.string());
    const std::string prefix = "raw_catalog_test";
    const std::string dbi = "search_compact_experimental_raw_product";
    const ScopeId scope{"kb0-compact-scope"};
    std::vector<std::string> bodies{"# Leader\n\nPrivate route leader.\n",
        "# Nearby\n\nAllowed alternative in the first posting.\n",
        "# Later\n\nAllowed alternative in a later posting.\n",
        "# Omitted\n\nCurrent but not in the compact generation.\n"};
    if(scale) for(std::size_t i = 3; i < count; ++i)
        bodies.push_back("# Audit " + std::to_string(i) + "\n\nIndependent body.\n");
    const auto resource = [](std::size_t i) { return ResourceId{"compact:" + std::to_string(i)}; };
    const auto bytes_to_hex = [](const auto& bytes) {
        std::string output;
        for(const auto byte : bytes) {
            output += "0123456789abcdef"[byte >> 4];
            output += "0123456789abcdef"[byte & 15];
        }
        return output;
    };
    const auto import = [&](MdbxRawMarkdownProductIngestion& ingestion, std::size_t i) {
        const auto result = ingestion.import(ObservedResource{scope, resource(i),
            "https://example.test/compact-" + std::to_string(i) + ".md", bodies.at(i),
            SourceTextOrigin::OriginalText, std::nullopt, 1});
        expect(result.status == RawMarkdownProductImportStatus::Published && result.resource &&
               result.resource->raw_units.size() == 1, "Compact fixture did not publish its Markdown Chunk");
        return result.resource->raw_units.front();
    };
    CompactInt8Descriptor profile{scope, "fixture-compact-model", "fixture-compact-recipe", {}, count};
    MdbxCompactGeneration compact(context, dbi);
    MdbxKnowledgeUnitStore units(preflight_store_options<MdbxKnowledgeUnitStoreOptions>(context));
    MdbxProjectionStore projections(preflight_store_options<MdbxProjectionStoreOptions>(context));
    const auto target = [&](const KnowledgeUnitEnvelope& unit) {
        const auto projection = projections.list(scope, unit.id, ProjectionKind::Original).at(0);
        const auto& source = unit.sources.at(0);
        return MdbxKb0ProductTarget{unit.id, projection.version, source.resource_revision.value(), source.excerpt};
    };
    if(building) {
        MdbxRawMarkdownProductIngestion ingestion(options(database, cas, context));
        std::vector<NonlearnedR4Document> documents;
        std::vector<CompactCanonicalBinding> bindings;
        for(std::size_t i = 0; i < count; ++i) {
            const auto admitted = target(units.find(import(ingestion, i)).value());
            bindings.push_back({admitted.unit, admitted.projection, admitted.resource});
            const auto group = static_cast<std::uint16_t>(scale ? i / 16 : (i == 2 ? 1 : 0));
            auto& doc = documents.emplace_back(NonlearnedR4Document{admitted.unit, {}, {group, group, group}});
            if(i == 1 || (scale && i > 0 && !group)) {
                doc.coordinates[0] = 0.6F;
                doc.coordinates[1] = 0.8F;
            } else doc.coordinates[group] = 1.0F;
        }
        auto built = build_nonlearned_r4("product-fixture", documents);
        profile.routing_identity = compact_r4_routing_identity(built.route);
        if(mode == "compact-build-alt") built.document_codes.at(2 * compact_int8_dimensions) = 1;
        for(const std::uint64_t id : {1U, 2U}) {
            auto write = context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
            std::size_t remaining = 256U * 1024U;
            publish_compact_r4(compact, write, id, id == 1 ? std::nullopt : std::optional<std::uint64_t>{1},
                profile, built, bindings, remaining);
            write.commit();
        }
        auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        std::size_t remaining = 256U * 1024U;
        const auto opened = compact.open_active(read, compact_int8_profile(profile), remaining);
        expect(opened && opened->generation() == 2, "fixture did not activate its second generation");
        std::cout << bytes_to_hex(profile.routing_identity) << bytes_to_hex(opened->seal_digest()) << '\n';
        read.commit();
        return 0;
    }

    const std::string hash = argv[3];
    CompactGenerationIdentity generation{2, {}};
    const auto digest_chars = profile.routing_identity.size() * 2;
    expect(hash.size() == digest_chars * 2, "wrong compact build receipt length");
    for(std::size_t i = 0; i < profile.routing_identity.size(); ++i) {
        profile.routing_identity[i] = static_cast<std::uint8_t>(std::stoul(hash.substr(2 * i, 2), nullptr, 16));
        generation.seal[i] = static_cast<std::uint8_t>(std::stoul(hash.substr(digest_chars + 2 * i, 2), nullptr, 16));
    }
    std::vector<MdbxKb0ProductTarget> targets(count);
    auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    // Fixture inspection only: independently count even the first refused row.
    const auto census = units.primary_census_in_transaction(scope, KnowledgeUnitKind::Chunk,
        read, {256, 64U * 1024U});
    read.commit();
    expect(census.status == MdbxCanonicalCensusStatus::Complete && census.units.size() == count,
           "reader did not independently find the real canonical population");
    for(const auto& unit : census.units) {
        const auto current = target(unit);
        for(std::size_t i = 0; i < count; ++i) {
            if(current.resource.resource_id == resource(i)) targets[i] = current;
        }
    }
    MdbxResourceManifestStorage manifests(preflight_store_options<MdbxResourceManifestStorageOptions>(context));
    MdbxResourceArtifactBindingStore joins(preflight_store_options<MdbxResourceArtifactBindingStoreOptions>(context));
    auto catalog_options = preflight_store_options<MdbxArtifactCatalogOptions>(context);
    catalog_options.raw_cas_root = cas;
    MdbxArtifactCatalog catalog(catalog_options);
    const MdbxKb0CompactSources sources{compact, units, projections, manifests, joins, catalog};
    StandardTokenizer tokenizer;
    ProjectionAwareLexicalRetrieverOptions admission;
    admission.expected_manifest_schema_id = "agent_memory.m0_resource_importer.raw_chunks_original@" + prefix;
    MdbxKb0RetrievalFacade facade(context, scope, tokenizer, admission, prefix);
    Embedding embedding{std::vector<float>(compact_int8_dimensions)};
    embedding.values[0] = 1.0F;
    const RetrievalQuery query{"", embedding, 1, {}};
    MdbxKb0TrustedLocalCompactGrant grant{"reader", "local", prefix, dbi, generation, profile, embedding.values, 1,
        std::chrono::steady_clock::time_point::max(), true, true, {targets[0], targets[1], targets[2]}};
    MdbxKb0CompactLimits limits;
    limits.routing = {1, 1, 1, 6, 9, 9, 2};
    const auto run = [&] { return MdbxKb0CompactReadAccess::retrieve(facade, query, sources, &grant, limits); };
    const auto hit = [&](std::size_t i, Status status) {
        const auto result = run();
        expect(result.status == status && result.hits.size() == 1 && result.hits[0].unit == targets[i].unit &&
               result.hits[0].source_bytes == bodies[i], "wrong Product Compact coverage or verified hit");
    };
    const auto empty = [&](Status status) {
        const auto result = run();
        expect(result.status == status && result.hits.empty(), "wrong empty Product Compact outcome");
    };
    const auto clock_us = [](auto started) {
        return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - started).count();
    };
    if(scale) {
        if(count >= 62) {
            // This fresh import has an envelope and an ID reservation per
            // chunk, plus three global records. Product charges all of them.
            const auto rows = census.primary_rows_examined;
            expect(rows == 2 * count + 3 && limits.common.primary_rows == 128,
                   "revisit the fresh census boundary");
            grant.targets = {targets.front()};
            limits.routing = {1, 1, 15, 96, 1536, 1024, 16};
            if(count == 62) {
                hit(0, Status::Complete);
                limits.common.primary_rows = rows;
                hit(0, Status::Complete);
                --limits.common.primary_rows;
                empty(Status::BudgetExceeded);
                limits.common.primary_rows = MdbxKb0ProductLimits{}.primary_rows;
                MdbxRawMarkdownProductIngestion other(options(database, cas, context));
                const auto added = other.import(ObservedResource{
                    ScopeId{"other"}, ResourceId{"separate"},
                    "https://example.test/other.md", "# Other scope\n\nIndependent body.\n",
                    SourceTextOrigin::OriginalText, std::nullopt, 1});
                expect(added.status == RawMarkdownProductImportStatus::Published,
                       "failed cross-scope import at physical limit");
            }
            auto t0 = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            const auto inspect = [&](std::size_t bound) {
                return units.primary_census_in_transaction(scope, KnowledgeUnitKind::Chunk,
                    t0, {bound, limits.common.primary_bytes});
            };
            const auto actual = inspect(256);
            const auto capped = inspect(limits.common.primary_rows);
            t0.commit();
            expect(actual.status == MdbxCanonicalCensusStatus::Complete && actual.units.size() == count &&
                   actual.primary_rows_examined == 129 && capped.primary_rows_examined == 129 &&
                   capped.status == MdbxCanonicalCensusStatus::BudgetExceeded && capped.units.empty(),
                   "changed scoped population or partial physical census");
            empty(Status::BudgetExceeded); // Fresh operation, not a T1 race.
            std::cout << "PHYSICAL n=" << count << " initial=" << rows << " final=129 refused=1\n";
            return 0;
        }
        // Keep K=1 and one identical route. Vary only the allowed, admitted
        // width; the full primary census and all typed bindings stay mandatory.
        CompactCanonicalPopulation expected;
        for(const auto& item : targets) {
            expect(expected.emplace(item.unit, CompactCanonicalBinding{
                item.unit, item.projection, item.resource}).second, "duplicate canonical input");
        }
        {
            auto t0 = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            auto left = limits.persisted_bytes;
            const auto opened = compact.open_active(t0, compact_int8_profile(profile), left);
            expect(opened && opened->seal_digest() == generation.seal, "wrong generation for coverage");
            const auto observed = read_compact_int8_population(*opened, t0, profile, expected, left);
            t0.commit();
            std::vector<CompactCanonicalBinding> canonical;
            for(const auto& item : expected) canonical.push_back(item.second);
            test_coverage_contract(context, prefix, profile, canonical, observed);
        }
        for(const auto allowed : {std::size_t{1}, std::min<std::size_t>(16, count)}) {
            grant.targets.assign(targets.begin(), targets.begin() + allowed);
            limits.routing = {1, 1, 15, 96, 1536, 1024, 16};
            const auto checked = [&] {
                const auto result = run();
                expect(result.status == Status::Complete && result.hits.size() == 1 &&
                       result.hits.front().unit == targets[0].unit &&
                       result.hits.front().source_bytes == bodies[0], "unexpected strict scale outcome");
            };
            checked();
            const auto required = [&](auto& capacity) {
                const auto original = capacity;
                std::size_t lo = 0, hi = original;
                while(lo < hi) {
                    const auto mid = lo + (hi - lo) / 2;
                    capacity = mid;
                    const auto result = run();
                    if(result.status == Status::BudgetExceeded && result.hits.empty()) lo = mid + 1;
                    else {
                        expect(result.status == Status::Complete && result.hits.size() == 1, "invalid budget probe");
                        hi = mid;
                    }
                }
                capacity = hi;
                checked();
                if(hi) {
                    capacity = hi - 1;
                    empty(Status::BudgetExceeded);
                }
                capacity = original;
                return hi;
            };
            const auto meta = required(limits.common.metadata_bytes);
            const auto persisted = required(limits.persisted_bytes);
            const auto opens = required(limits.common.cas_opens);
            const auto verified = required(limits.common.verification_bytes);
            const auto returned = required(limits.common.result_bytes);
            expect(opens == allowed && verified == returned, "not all admitted sources were verified");
            std::vector<double> all_us, census_us, binding_us, tail_us;
            std::size_t binding_bytes = 0;
            auto before_t1 = std::chrono::steady_clock::now();
            facade.set_candidate_hook_for_testing([&] { before_t1 = std::chrono::steady_clock::now(); });
            for(int i = 0; i <= 31; ++i) {
                auto t0 = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
                const auto t = std::chrono::steady_clock::now();
                const auto population = units.primary_census_in_transaction(scope, KnowledgeUnitKind::Chunk, t0,
                    {limits.common.primary_rows, limits.common.primary_bytes});
                const auto primary = clock_us(t);
                expect(population.units.size() == count && population.bytes_examined == census.bytes_examined,
                       "canonical census drift");
                auto left = limits.persisted_bytes;
                const auto opened = compact.open_active(t0, compact_int8_profile(profile), left);
                expect(opened && opened->seal_digest() == generation.seal, "unapproved scale generation");
                const auto binding_start = std::chrono::steady_clock::now();
                const auto before = left;
                const auto map = read_compact_int8_population(*opened, t0, profile, expected, left);
                const auto bindings = clock_us(binding_start);
                binding_bytes = before - left;
                expect(map.size() == count, "short admission");
                t0.commit();
                const auto start = std::chrono::steady_clock::now();
                checked();
                const auto total = clock_us(start);
                if(i) {
                    all_us.push_back(total);
                    census_us.push_back(primary);
                    binding_us.push_back(bindings);
                    tail_us.push_back(clock_us(before_t1));
                }
            }
            facade.set_candidate_hook_for_testing({});
            const auto median = [](auto& v) { std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
            std::cout << "STRICT n=" << count << " admitted=" << allowed << " primary=" << census.bytes_examined
                      << " metadata=" << meta << " bindings=" << binding_bytes << " persisted=" << persisted
                      << " opens=" << opens << " cas=" << verified << " result=" << returned
                      << " census_us=" << median(census_us) << " bindings_us=" << median(binding_us)
                      << " total_us=" << median(all_us) << " t1_tail_us=" << median(tail_us) << '\n';
        }
        const auto logical = bytes_to_hex(sha256(bodies.front()));
        test_immutable_range(cas / "sha256" / logical.substr(0, 2) / (logical + ".raw"), bodies.front());
        // Operator-only discovery experiment, NOT another result-release path.
        // Given a fixed selected ID, re-read it from a new complete T0 and open
        // just its source through the same bounded catalog and CAS implementation.
        auto selective = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto snapshot = mdbx_txn_id(selective.handle());
        const auto all = units.primary_census_in_transaction(scope, KnowledgeUnitKind::Chunk, selective,
            {limits.common.primary_rows, limits.common.primary_bytes});
        const auto& wanted = grant.targets.front();
        const auto found = std::find_if(all.units.begin(), all.units.end(), [&](const auto& unit) {
            return unit.id == wanted.unit;
        });
        expect(all.status == MdbxCanonicalCensusStatus::Complete && found != all.units.end() &&
               found->sources.size() == 1, "discovery ID no longer available");
        const auto current = ProjectionReadAccess::find_original(projections, scope, found->id, found->revision,
            selective, 16384);
        const auto manifest = ResourceManifestReadAccess::find_bounded(manifests, wanted.resource.resource_id,
            selective, 16384, 16);
        const auto& source = found->sources.front();
        expect(current && current->version.unit_revision_at_build == found->revision &&
               current->version.projection_revision == wanted.projection.projection_revision &&
               current->version.derivation_generation == wanted.projection.derivation_generation &&
               current->version.derivation_fingerprint == wanted.projection.derivation_fingerprint &&
               source.resource_revision && source.resource_revision->resource_id == wanted.resource.resource_id &&
               source.resource_revision->generation == wanted.resource.generation &&
               source.resource_revision->body_digest.bytes == wanted.resource.body_digest.bytes &&
               manifest && manifest->revision.generation == wanted.resource.generation &&
               manifest->revision.body_digest && manifest->revision.body_digest->bytes == wanted.resource.body_digest.bytes,
               "selected evidence lost its original version");
        RawMarkdownSourceBudget single{16384, 1, bodies.front().size(), bodies.front().size()};
        auto selected = RawMarkdownSourceReadAccess::prepare(scope, prefix,
            {make_current_original_summary(*found, source, 0.0F)}, joins, catalog, selective, single);
        expect(selected.status == RawMarkdownSourceStatus::Ready && selected.plan, "selected source unavailable");
        selective.commit();
        const auto verified = RawMarkdownSourceReadAccess::verify(catalog.raw_cas(), std::move(*selected.plan));
        auto t1 = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        expect(snapshot && mdbx_txn_id(t1.handle()) == snapshot &&
               verified.status == RawMarkdownSourceStatus::Ready && verified.opened_objects == 1 &&
               verified.bytes == std::vector<std::string>{bodies.front()},
               "a discovery reference is not itself verified evidence");
        t1.commit();
        mdbxc::KeyValueTable<std::string, std::string> unrelated{context->connection(), prefix + "_scale_other"};
        // Differential diagnostic only. This table set is deliberately
        // specific to the fixture and is not a Product authorization fence.
        const std::array<std::string, 11> tables{{
            prefix + "_knowledge_units", prefix + "_unit_projections",
            prefix + "_resource_manifests", prefix + "_resource_artifact_bindings",
            prefix + "_artifact_schema", prefix + "_artifact_artifacts",
            prefix + "_artifact_bindings", prefix + "_artifact_revisions",
            prefix + "_artifact_intents", prefix + "_artifact_receipts", dbi}};
        const auto stamps = [&] {
            auto tx = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            std::array<std::uint64_t, 11> result{};
            for(std::size_t i = 0; i < tables.size(); ++i) {
                MDBX_dbi handle{};
                MDBX_stat stat{};
                expect(mdbx_dbi_open(tx.handle(), tables[i].c_str(), MDBX_DB_ACCEDE, &handle) == MDBX_SUCCESS &&
                       mdbx_dbi_stat(tx.handle(), handle, &stat, sizeof(stat)) == MDBX_SUCCESS,
                       "unable to inspect dependency DBI");
                result[i] = stat.ms_mod_txnid;
            }
            return std::make_pair(mdbx_txn_id(tx.handle()), result);
        };
        // Prove by actual import that re-opening even every originally
        // selected root cannot detect a new out-of-set member.
        const auto old_inputs = [&] {
            std::vector<MdbxResourceFrontierInput> requested;
            for(const auto& item : targets)
                requested.push_back({item.unit, item.projection.unit_revision_at_build, item.resource});
            MdbxResourceFrontierSnapshotReader reader(context, prefix);
            const auto outcome = reader.read(scope, requested);
            expect(outcome.snapshot && outcome.snapshot->authentic_for(context, prefix),
                   "original inputs no longer available");
            return sha256(outcome.snapshot->identity_token());
        };
        const auto original = old_inputs();
        auto baseline = stamps();
        std::vector<double> timings;
        for(int i = 0; i < 32; ++i) {
            const auto t = std::chrono::steady_clock::now();
            const auto actual = stamps();
            if(i) timings.push_back(clock_us(t));
            expect(actual == baseline, "dependency sample changed without writer");
        }
        std::sort(timings.begin(), timings.end());
        for(unsigned i = 0; i < 8; ++i) {
            facade.set_candidate_hook_for_testing([&] { unrelated.insert_or_assign("unrelated", std::to_string(i)); });
            empty(Status::InconsistentSnapshot);
            const auto next = stamps();
            expect(next.first > baseline.first && next.second == baseline.second && original == old_inputs(),
                   "independent write changed a watched table or original root");
            baseline = next;
        }
        MdbxRawMarkdownProductIngestion ingestion(options(database, cas, context));
        // A DBI-wide stamp is still coarser than this search scope.
        // A real import elsewhere uses the same primary and projection DBIs.
        facade.set_candidate_hook_for_testing([&] {
            const auto elsewhere = ingestion.import(ObservedResource{
                ScopeId{"compact-unrelated-scope"}, ResourceId{"separate-resource"},
                "https://example.test/other.md", "# Other scope\n\nIndependent body.\n",
                SourceTextOrigin::OriginalText, std::nullopt, 1});
            expect(elsewhere.status == RawMarkdownProductImportStatus::Published,
                   "failed independent-scope import");
        });
        empty(Status::InconsistentSnapshot);
        facade.set_candidate_hook_for_testing({});
        const auto other = stamps();
        expect(other.first > baseline.first && other.second[0] != baseline.second[0] &&
               other.second[1] != baseline.second[1] && other.second.back() == baseline.second.back() &&
               original == old_inputs(), "shared DBIs did not track the other scope");
        hit(0, Status::Complete);
        // Same input bytes at both endpoints do not prove an unbroken
        // publication. Remove and restore a non-winning projection after CAS.
        const auto victim = targets.back().unit;
        const auto projection = projections.list(scope, victim, ProjectionKind::Original).at(0);
        const auto remove = [&] {
            expect(projections.delete_revision(scope, victim, ProjectionKind::Original,
                                               projection.version.projection_revision),
                   "projection gap was not created");
        };
        facade.set_candidate_hook_for_testing([&] {
            remove();
            projections.put(projection);
        });
        empty(Status::InconsistentSnapshot);
        facade.set_candidate_hook_for_testing({});
        const auto aba = stamps();
        expect(aba.first > other.first && aba.second[1] != other.second[1] &&
               aba.second[0] == other.second[0] && aba.second.back() == other.second.back() &&
               original == old_inputs(), "projection ABA was not isolated");
        hit(0, Status::Complete);
        remove();
        empty(Status::InconsistentSnapshot); // A missing projection below K is still a gap.
        projections.put(projection);
        hit(0, Status::Complete);
        baseline = stamps();
        facade.set_candidate_hook_for_testing([&] { (void)import(ingestion, count); });
        empty(Status::InconsistentSnapshot);
        facade.set_candidate_hook_for_testing({});
        empty(Status::InconsistentSnapshot); // New member not in the derived population.
        const auto refreshed = stamps();
        expect(refreshed.first > baseline.first && refreshed.second[0] != baseline.second[0] &&
               refreshed.second[1] != baseline.second[1] && refreshed.second[2] != baseline.second[2] &&
               refreshed.second.back() == baseline.second.back(),
               "new canonical publication did not diverge from frozen compact index");
        expect(original == old_inputs(), "old roots changed on unrelated resource import");
        auto full = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto population = units.primary_census_in_transaction(scope, KnowledgeUnitKind::Chunk, full,
            {limits.common.primary_rows, limits.common.primary_bytes});
        expect(population.status == MdbxCanonicalCensusStatus::Complete &&
               population.units.size() == count + 1, "current scope lost the unindexed addition");
        full.commit();
        // Remove a different original primary to restore the previous
        // cardinality, without modifying Compact. Test-fixture DB only.
        expect(units.erase(victim), "missing primary in replacement control");
        auto fresh_read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto replaced = units.primary_census_in_transaction(scope, KnowledgeUnitKind::Chunk, fresh_read,
            {limits.common.primary_rows, limits.common.primary_bytes});
        fresh_read.commit();
        expect(replaced.status == MdbxCanonicalCensusStatus::Complete && replaced.units.size() == count &&
               std::none_of(replaced.units.begin(), replaced.units.end(), [&](const auto& unit) {
                   return unit.id == victim;
               }) && std::any_of(replaced.units.begin(), replaced.units.end(), [&](const auto& unit) {
                   return !expected.count(unit.id);
               }) && stamps().second.back() == baseline.second.back(),
               "replacement did not preserve count and frozen index");
        grant.targets = {targets.front()};
        empty(Status::InconsistentSnapshot);
        std::cout << "DEPENDENCIES n=" << count << " stamp_us=" << timings[timings.size()/2]
                  << " independent=8 shared_dbis=1 old_roots_equal=1 new_members=1 aba=1 gap=1 same_count_mismatch=1\n";
        return 0;
    }
    if(mode == "compact-query-alt") {
        auto t0 = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        std::size_t remaining = 256U * 1024U;
        const auto opened = compact.open_active(t0, compact_int8_profile(profile), remaining);
        expect(opened && opened->generation() == generation.id && opened->seal_digest() != generation.seal,
               "alternate environment must retain the approved ID/profile but have a different valid seal");
        const auto alternate_seal = opened->seal_digest();
        t0.commit();
        empty(Status::AuthorityUnavailable);
        grant.generation.seal = alternate_seal;
        hit(0, Status::Approximate); // The difference is authority, not a damaged generation.
        return 0;
    }
    hit(0, Status::Approximate); // K is not a completeness witness.
    grant.targets = {targets[1]};
    hit(1, Status::Complete); // A denied leader cannot occupy the window.
    grant.targets = {targets[2]};
    empty(Status::Approximate); // All selected streams exhausted, but later postings were not selected.
    limits.routing.refine_addresses_per_seed = 2;
    hit(2, Status::Complete); // The entirely denied first window must not stop routing.
    limits.routing.max_posting_entries = 2;
    empty(Status::BudgetExceeded); // The denied posting was still charged against the hard cap.
    limits.routing.max_posting_entries = 9;
    limits.persisted_bytes = 0;
    empty(Status::BudgetExceeded);
    limits.persisted_bytes = MdbxKb0CompactLimits{}.persisted_bytes;
    limits.score_code_bytes = compact_int8_dimensions - 1;
    empty(Status::BudgetExceeded);
    limits.score_code_bytes = MdbxKb0CompactLimits{}.score_code_bytes;
    grant.generation.id = 1;
    empty(Status::AuthorityUnavailable); // Same profile, different exact generation.
    grant.generation.id = 2;
    grant.approved_embedding[0] = 2.0F;
    empty(Status::AuthorityUnavailable); // Exact FP32 bytes, not normalization equivalence.
    grant.approved_embedding = embedding.values;
    grant.index_name += "_other";
    empty(Status::AuthorityUnavailable);
    grant.index_name = dbi;
    grant.population.model = "wrong-model";
    empty(Status::Unavailable);
    grant.population = profile;
    grant.permits_ranking_population = false;
    empty(Status::AuthorityUnavailable);
    grant.permits_ranking_population = true;

    mdbxc::KeyValueTable<std::string, std::string> unrelated{context->connection(), prefix + "_compact_t1"};
    facade.set_candidate_hook_for_testing([&] { unrelated.insert_or_assign("commit", "after-cas"); });
    empty(Status::InconsistentSnapshot);
    facade.set_candidate_hook_for_testing({});

    limits.routing = {1, 1, 1, 6, 9, 9, 2};
    const auto digest = bytes_to_hex(sha256(bodies[1]));
    const auto cas_file = cas / "sha256" / digest.substr(0, 2) / (digest + ".raw");
    expect(std::filesystem::is_regular_file(cas_file), "lower rank CAS object is missing from fixture");
    std::ofstream corrupt(cas_file, std::ios::binary | std::ios::trunc);
    corrupt << "the wrong source";
    corrupt.close();
    expect(static_cast<bool>(corrupt), "could not corrupt lower-ranked CAS fixture");
    grant.targets = {targets[0]};
    hit(0, Status::Complete); // Denied CAS bytes are not needed even when routed.
    grant.targets = {targets[0], targets[1]};
    empty(Status::SourceUnavailable); // Do not truncate at K before checking the whole admitted window.
    MdbxRawMarkdownProductIngestion ingestion(options(database, cas, context));
    (void)import(ingestion, 3);
    empty(Status::InconsistentSnapshot); // A canonical omission is not an approximate miss.
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
#endif

} // namespace

int main([[maybe_unused]] int argc, [[maybe_unused]] char** argv) {
#ifdef AGENT_MEMORY_INTERNAL_PRODUCT_COMPACT
    if(argc > 1) return test_product_compact_process(argc, argv);
#endif
    const auto database = unique_path("agent_memory_raw_markdown_product_");
    const auto cas = database.parent_path() / (database.stem().string() + "_cas");
    std::error_code error;
    std::filesystem::remove(database, error);
    std::filesystem::remove_all(cas, error);

    const ScopeId scope{"raw-markdown-scope"};
    const ResourceId resource{"resource:raw-markdown"};
    const std::string body_v1 =
        "# Product path\n\nThe exact retained Markdown bytes are authoritative.\n";
    const std::string body_v2 =
        "# Product path\n\nThe revised Markdown evidence remains revision bound.\n";

    auto assert_fail_closed = [](const std::vector<RawMarkdownProductHit>& hits,
                                 const char* message,
                                 bool require_candidate,
                                 AuthoritativeArticleHydrationDiagnostic code =
                                     AuthoritativeArticleHydrationDiagnostic::BindingMissing) {
        if(require_candidate) expect(hits.size() == 1, message);
        else expect(hits.empty(), message);
        for(const auto& hit : hits) {
            expect(hit.hydration.bytes.empty() &&
                   hit.hydration.status == (code ==
                       AuthoritativeArticleHydrationDiagnostic::CasCorrupt
                           ? AuthoritativeArticleHydrationStatus::Corrupt
                           : AuthoritativeArticleHydrationStatus::Missing),
                   message);
            expect(hit.candidate.freshness == RevisionBoundFreshness::Current &&
                   hit.hydration.diagnostic_code == code &&
                   !hit.hydration.diagnostic.empty(), message);
        }
    };
    const auto assert_recovered = [](MdbxRawMarkdownProductIngestion& ingestion,
                                      const ScopeId& recovered_scope,
                                      const RawMarkdownProductImportResult& replay,
                                      const std::string& body) {
        expect(replay.status == RawMarkdownProductImportStatus::Published &&
               replay.resource && replay.resource->raw_units.size() == 1,
               "replay did not complete source-backed product publication");
        const auto hits = ingestion.retrieve_and_hydrate(
            recovered_scope, RetrievalQuery{body, std::nullopt, 8, {}}, 4096);
        expect(hits.size() == 1 &&
               hits.front().candidate.knowledge_unit_id == replay.resource->raw_units.front() &&
               hits.front().hydration.status == AuthoritativeArticleHydrationStatus::Hydrated &&
               hits.front().hydration.bytes == body,
               "recovered product did not hydrate its exact published Chunk");
    };

    {
        auto context = MdbxStorageContext::open(database.string());
        auto ingestion = MdbxRawMarkdownProductIngestion(
            options(database, cas, context));
        const auto first = ingestion.import(ObservedResource{
            scope, resource, "https://example.test/product.md", body_v1,
            SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 1);
        if(first.status != RawMarkdownProductImportStatus::Published) {
            throw std::runtime_error("Raw Markdown import was not published: " + first.diagnostic);
        }
        expect(first.source_revision_id && first.artifact_binding_id &&
               first.resource_artifact_binding,
               "published import omitted provenance identities");
        check_operation_read(context, cas, scope, first.resource->raw_units.at(0), body_v1);
        test_aggregate_source_budget(ingestion, context, cas);
        test_product_bm25(ingestion, context, cas);
        test_product_exact_dot(ingestion, context, cas);
        test_product_hybrid(ingestion, context, cas);

        const auto replay = ingestion.import(ObservedResource{
            scope, resource, "https://example.test/product.md", body_v1,
            SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 1);
        expect(replay.status == RawMarkdownProductImportStatus::Published,
               "identical Raw Markdown replay was not idempotent");
        expect(replay.resource && replay.resource->revision.generation == 1,
               "identical replay advanced the source generation");

        const auto hits = ingestion.retrieve_and_hydrate(
            scope, RetrievalQuery{"authoritative", std::nullopt, 8, {}}, 4096);
        bool hydrated = false;
        std::optional<RawMarkdownProductHit> old_hit;
        for(const auto& hit : hits) {
            old_hit = hit;
            expect(hit.hydration.bytes.empty() ||
                   hit.hydration.status == AuthoritativeArticleHydrationStatus::Hydrated,
                   "failed product hydration exposed bytes");
            if(hit.hydration.status == AuthoritativeArticleHydrationStatus::Hydrated) {
                hydrated = true;
                expect(!hit.hydration.bytes.empty(),
                       "Hydrated result omitted source bytes");
                expect(hit.hydration.bytes == body_v1.substr(
                           hit.hydration.source_range.offset,
                           hit.hydration.source_range.length),
                       "hydrated bytes did not match the exact retained range");
            }
        }
        expect(hydrated, "lexical candidate did not reach authoritative hydration");
        expect(old_hit.has_value(), "initial import produced no retained candidate identity");

        const auto second = ingestion.import(ObservedResource{
            scope, resource, "https://example.test/product.md", body_v2,
            SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 2);
        expect(second.status == RawMarkdownProductImportStatus::Published &&
               second.resource && second.resource->revision.generation == 2,
               "Markdown update did not publish a new revision");
        expect(second.resource->revision.body_digest &&
               second.resource->revision.body_digest->bytes == sha256(body_v2),
               "A@2 publication omitted its exact SHA-256 digest");
        const auto updated = ingestion.retrieve_and_hydrate(
            scope, RetrievalQuery{"revised evidence", std::nullopt, 8, {}}, 4096);
        bool found_v2 = false;
        for(const auto& hit : updated) {
            expect(hit.hydration.bytes.empty() ||
                   hit.hydration.status == AuthoritativeArticleHydrationStatus::Hydrated,
                   "updated failed hydration exposed bytes");
            if(hit.hydration.status == AuthoritativeArticleHydrationStatus::Hydrated) {
                const auto& range = hit.hydration.source_range;
                expect(range.offset <= body_v2.size() &&
                       range.length <= body_v2.size() - range.offset,
                       "updated hydration returned an invalid source range");
                found_v2 = hit.hydration.bytes ==
                    body_v2.substr(static_cast<std::size_t>(range.offset),
                                   static_cast<std::size_t>(range.length));
            }
        }
        expect(found_v2, "updated Markdown revision was not hydrated");

        MdbxAuthoritativeArticleHydrationOptions stale_options;
        stale_options.context = context;
        stale_options.table_prefix = "raw_catalog_test";
        stale_options.raw_cas_root = cas;
        stale_options.expected_manifest_schema_id =
            "agent_memory.m0_resource_importer.raw_chunks_original@raw_catalog_test";
        MdbxAuthoritativeArticleHydrator stale_hydrator(std::move(stale_options));
        MdbxAuthoritativeArticleHydrationRequest stale_request;
        stale_request.candidate = ProjectionAwareLexicalCandidate{
            old_hit->candidate.knowledge_unit_id,
            old_hit->candidate.unit_revision,
            old_hit->candidate.projection_kind,
            old_hit->candidate.score
        };
        stale_request.scope_id = scope;
        stale_request.source_range = old_hit->candidate.source
            ? old_hit->candidate.source->excerpt : TextRange{};
        stale_request.claimed_resource_revision = old_hit->candidate.source
            ? old_hit->candidate.source->resource_revision : std::nullopt;
        stale_request.max_bytes = 4096;
        const auto stale = stale_hydrator.hydrate(stale_request);
        expect(stale.status == AuthoritativeArticleHydrationStatus::Stale &&
               stale.bytes.empty(),
               "A@1 candidate remained hydratable after A@2 publication");
        StandardTokenizer tokenizer;
        ProjectionAwareLexicalRetrieverOptions admission_options;
        admission_options.expected_manifest_schema_id =
            "agent_memory.m0_resource_importer.raw_chunks_original@raw_catalog_test";
        MdbxSnapshotRevisionBoundRetriever admission(
            context, scope, tokenizer, admission_options, "raw_catalog_test");
        const auto stale_admission = admission.admit_candidate(stale_request.candidate);
        expect(stale_admission.freshness == RevisionBoundFreshness::Stale &&
               stale_admission.text.empty(), "old A@1 admission was not Stale");

        const auto timestamp_replay = ingestion.import(ObservedResource{
            scope, resource, "https://example.test/product.md", body_v2,
            SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 999);
        expect(timestamp_replay.status == RawMarkdownProductImportStatus::Conflict,
               "changed binding timestamp was not rejected as a conflicting replay");
    }

    {
        auto context = MdbxStorageContext::open(database.string());
        auto reopened = MdbxRawMarkdownProductIngestion(
            options(database, cas, context));
        const auto hits = reopened.retrieve_and_hydrate(
            scope, RetrievalQuery{"revised evidence", std::nullopt, 8, {}}, 4096);
        bool hydrated = false;
        for(const auto& hit : hits) {
            expect(hit.hydration.bytes.empty() ||
                   hit.hydration.status == AuthoritativeArticleHydrationStatus::Hydrated,
                   "reopen failure exposed bytes");
            hydrated = hydrated ||
                hit.hydration.status == AuthoritativeArticleHydrationStatus::Hydrated;
        }
        expect(hydrated, "reopen lost the published Raw Markdown product path");
    }

    {
        auto context = MdbxStorageContext::open(database.string());
        auto bounded_options = options(database, cas, context);
        bounded_options.max_indexed_projection_bytes = 1;
        auto bounded = MdbxRawMarkdownProductIngestion(std::move(bounded_options));
        bool budget_exceeded = false;
        try {
            (void)bounded.retrieve_and_hydrate(
                scope, RetrievalQuery{"revised evidence", std::nullopt, 8, {}}, 4096);
        } catch(const ProjectionAwareLexicalRetrievalBudgetExceeded&) {
            budget_exceeded = true;
        }
        expect(budget_exceeded,
               "lexical budget overflow returned a partial result instead of failing closed");
    }

    {
        auto context = MdbxStorageContext::open(database.string());
        const ScopeId race_scope{"interleaved"};
        const ResourceId race_resource{"resource:interleaved"};
        std::optional<RawMarkdownProductHit> old_candidate;
        auto delayed_options = options(database, cas, context);
        auto newer = MdbxRawMarkdownProductIngestion(options(database, cas, context));
        delayed_options.before_final_observation_hook_for_testing = [&] {
            const auto old_hits = newer.retrieve_and_hydrate(
                race_scope, RetrievalQuery{"oldrevision", std::nullopt, 8, {}}, 4096);
            expect(old_hits.size() == 1 &&
                   old_hits.front().hydration.status ==
                       AuthoritativeArticleHydrationStatus::Hydrated,
                   "interleaving did not pause at the joined A@1 boundary");
            old_candidate = old_hits.front();
            const auto replacement = newer.import(ObservedResource{
                race_scope, race_resource, "https://example.test/interleaved.md",
                "# newrevision\n", SourceTextOrigin::OriginalText, std::nullopt, 1
            }, 8);
            expect(replacement.status == RawMarkdownProductImportStatus::Published &&
                   replacement.resource->revision.generation == 2,
                   "interleaved A@2 did not complete product publication");
        };
        auto delayed = MdbxRawMarkdownProductIngestion(std::move(delayed_options));
        const auto superseded = delayed.import(ObservedResource{
            race_scope, race_resource, "https://example.test/interleaved.md",
            "# oldrevision\n", SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 7);
        if(!(old_candidate &&
               superseded.status == RawMarkdownProductImportStatus::Conflict &&
               superseded.diagnostic.find("superseded") != std::string::npos)) {
            throw std::runtime_error("superseded A@1 returned status " +
                std::to_string(static_cast<int>(superseded.status)) + ": " +
                superseded.diagnostic);
        }
        MdbxAuthoritativeArticleHydrationOptions hydration_options;
        hydration_options.context = context;
        hydration_options.table_prefix = "raw_catalog_test";
        hydration_options.raw_cas_root = cas;
        hydration_options.expected_manifest_schema_id =
            "agent_memory.m0_resource_importer.raw_chunks_original@raw_catalog_test";
        MdbxAuthoritativeArticleHydrator hydrator(std::move(hydration_options));
        MdbxAuthoritativeArticleHydrationRequest old_request;
        old_request.candidate = ProjectionAwareLexicalCandidate{
            old_candidate->candidate.knowledge_unit_id,
            old_candidate->candidate.unit_revision, ProjectionKind::Original, 1.0F};
        old_request.scope_id = race_scope;
        old_request.source_range = old_candidate->hydration.source_range;
        old_request.claimed_resource_revision = old_candidate->hydration.resource_revision;
        old_request.max_bytes = 4096;
        const auto rejected = hydrator.hydrate(old_request);
        expect(rejected.status == AuthoritativeArticleHydrationStatus::Stale &&
               rejected.bytes.empty(), "superseded A@1 hydration returned bytes");
        const auto current = newer.retrieve_and_hydrate(
            race_scope, RetrievalQuery{"newrevision", std::nullopt, 8, {}}, 4096);
        expect(current.size() == 1 &&
               current.front().candidate.root_generation == 2 &&
               current.front().hydration.bytes == "# newrevision\n",
               "interleaved A@2 did not remain current and exactly hydratable");
    }

    {
        // Corrupt the immutable CAS object after a successful publication.
        // The catalog and manifest remain present, so the candidate must be
        // observable, but complete-object verification must reject its bytes.
        auto context = MdbxStorageContext::open(database.string());
        const ScopeId scope{"corrupt-cas-scope"};
        auto reader = MdbxRawMarkdownProductIngestion(options(database, cas, context));
        const auto published = reader.import(ObservedResource{
            scope, ResourceId{"resource:corrupt-cas"},
            "https://example.test/corrupt-cas.md", "# Corrupt CAS\n",
            SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 4);
        expect(published.status == RawMarkdownProductImportStatus::Published &&
               published.artifact, "corrupt-CAS fixture was not published");
        const auto& artifact_id = published.artifact->artifact.id.value();
        const auto cas_file = cas / "sha256" / artifact_id.substr(7, 2) /
            (artifact_id.substr(7) + ".raw");
        std::ofstream corrupt(cas_file, std::ios::binary | std::ios::trunc);
        corrupt << "not the published bytes";
        corrupt.close();
        const auto hits = reader.retrieve_and_hydrate(
            scope, RetrievalQuery{"Corrupt CAS", std::nullopt, 8, {}}, 4096);
        assert_fail_closed(hits, "corrupt CAS bytes escaped authoritative hydration", true,
                           AuthoritativeArticleHydrationDiagnostic::CasCorrupt);
        expect(hits.front().candidate.root_resource_id == ResourceId{"resource:corrupt-cas"} &&
               hits.front().hydration.status == AuthoritativeArticleHydrationStatus::Corrupt &&
               hits.front().hydration.diagnostic_code ==
                   AuthoritativeArticleHydrationDiagnostic::CasCorrupt,
               "corrupt CAS did not exercise exact candidate verification");
    }

    const auto run_importer_fault = [&](ResourceImporterFaultPoint point,
                                        const char* label,
                                        bool candidate_visible) {
        auto context = MdbxStorageContext::open(database.string());
        const ScopeId scope{std::string{"fault-"} + label};
        auto fault_options = options(database, cas, context);
        std::uint64_t clock = 1000;
        fault_options.importer_ownership_lease_ms = 1;
        fault_options.importer_clock_ms = [&clock] { return clock; };
        fault_options.importer_fault_injector = [point](ResourceImporterFaultPoint actual) {
            if(actual == point) throw std::runtime_error("deterministic importer interruption");
        };
        const ResourceId id{std::string{"imp:"} + label};
        auto interrupted = std::make_unique<MdbxRawMarkdownProductIngestion>(std::move(fault_options));
        const auto pending = interrupted->import(ObservedResource{
            scope, id, "https://example.test/importer-" + std::string{label} + ".md",
            "# Importer fault " + std::string{label} + "\n",
            SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 5);
        expect(pending.status == RawMarkdownProductImportStatus::Incomplete,
               "importer interruption was reported as published");
        const auto hits = interrupted->retrieve_and_hydrate(
            scope, RetrievalQuery{"Importer fault " + std::string{label},
                                  std::nullopt, 8, {}}, 4096);
        assert_fail_closed(hits, "importer interruption exposed hydrated bytes",
                           candidate_visible);
        if(candidate_visible) {
            expect(hits.front().candidate.root_resource_id == id &&
                   hits.front().hydration.diagnostic_code ==
                       AuthoritativeArticleHydrationDiagnostic::BindingMissing,
                   "post-manifest fault did not exercise the missing typed join");
        }
        clock += 2;
        interrupted.reset();
        context.reset();
        context = MdbxStorageContext::open(database.string());
        auto recovery_options = options(database, cas, context);
        recovery_options.importer_ownership_lease_ms = 1;
        recovery_options.importer_clock_ms = [&clock] { return clock; };
        auto recovered = MdbxRawMarkdownProductIngestion(std::move(recovery_options));
        const auto replay = recovered.import(ObservedResource{
            scope, id, "https://example.test/importer-" + std::string{label} + ".md",
            "# Importer fault " + std::string{label} + "\n",
            SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 5);
        expect(replay.status == RawMarkdownProductImportStatus::Published,
               "importer interruption did not recover through replay");
        assert_recovered(recovered, scope, replay,
                         "# Importer fault " + std::string{label} + "\n");
    };

    run_importer_fault(ResourceImporterFaultPoint::AfterIntent,
                       "after-intent", false);
    run_importer_fault(ResourceImporterFaultPoint::AfterRawUnitPublication,
                       "after-raw", false);
    run_importer_fault(ResourceImporterFaultPoint::BeforeManifestPublication,
                       "before-manifest", false);
    run_importer_fault(ResourceImporterFaultPoint::AfterManifestPublication,
                       "after-manifest", true);

    {
        auto context = MdbxStorageContext::open(database.string());
        const ScopeId scope{"before-join-scope"};
        auto fault_options = options(database, cas, context);
        fault_options.before_join_publication_hook_for_testing = [] {
            throw std::runtime_error("deterministic interruption before typed join");
        };
        auto interrupted = std::make_unique<MdbxRawMarkdownProductIngestion>(std::move(fault_options));
        const auto pending = interrupted->import(ObservedResource{
            scope, ResourceId{"resource:before-join"},
            "https://example.test/before-join.md", "# Before join\n",
            SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 6);
        expect(pending.status == RawMarkdownProductImportStatus::Incomplete,
               "pre-join interruption was reported as published");
        const auto hits = interrupted->retrieve_and_hydrate(
            scope, RetrievalQuery{"Before join", std::nullopt, 8, {}}, 4096);
        assert_fail_closed(hits, "pre-join interruption exposed hydrated bytes", true);
        expect(hits.front().candidate.root_resource_id == ResourceId{"resource:before-join"} &&
               hits.front().hydration.diagnostic_code ==
                   AuthoritativeArticleHydrationDiagnostic::BindingMissing,
               "pre-join fault did not exercise the missing typed join");
        interrupted.reset();
        context.reset();
        context = MdbxStorageContext::open(database.string());
        auto recovered = MdbxRawMarkdownProductIngestion(
            options(database, cas, context));
        const auto replay = recovered.import(ObservedResource{
            scope, ResourceId{"resource:before-join"},
            "https://example.test/before-join.md", "# Before join\n",
            SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 6);
        expect(replay.status == RawMarkdownProductImportStatus::Published,
               "pre-join interruption did not recover through replay");
        assert_recovered(recovered, scope, replay, "# Before join\n");
    }

    {
        // The typed join has committed, but the original caller has not yet
        // observed final publication. Incomplete is not a rollback promise.
        auto context = MdbxStorageContext::open(database.string());
        const ScopeId joined_scope{"postjoin"};
        const ResourceId joined_resource{"postjoin"};
        const ObservedResource observed{
            joined_scope, joined_resource, "postjoin.md", "# joinedold\n",
            SourceTextOrigin::OriginalText, std::nullopt, 1};
        auto fault_options = options(database, cas, context);
        fault_options.before_final_observation_hook_for_testing = [] {
            throw std::runtime_error("interrupted after typed join");
        };
        auto interrupted = std::make_unique<MdbxRawMarkdownProductIngestion>(
            std::move(fault_options));
        const auto pending = interrupted->import(observed, 10);
        expect(pending.status == RawMarkdownProductImportStatus::Incomplete &&
               pending.resource && pending.source_revision_id && pending.artifact_binding_id &&
               pending.resource_artifact_binding,
               "post-join interruption lost publication identities or claimed completion");
        const auto visible = interrupted->retrieve_and_hydrate(
            joined_scope, RetrievalQuery{"joinedold", std::nullopt, 8, {}}, 4096);
        expect(visible.size() == 1 &&
               visible.front().hydration.status == AuthoritativeArticleHydrationStatus::Hydrated &&
               visible.front().hydration.bytes == observed.utf8_body,
               "completed typed join was not readable after caller interruption");
        interrupted.reset();
        context.reset();
        context = MdbxStorageContext::open(database.string());
        MdbxRawMarkdownProductIngestion recovered{options(database, cas, context)};
        const auto replay = recovered.import(observed, 10);
        assert_recovered(recovered, joined_scope, replay, observed.utf8_body);
        expect(replay.resource->revision.generation == 1 &&
               replay.resource->raw_units == pending.resource->raw_units &&
               replay.source_revision_id == pending.source_revision_id &&
               replay.artifact_binding_id == pending.artifact_binding_id &&
               replay.resource_artifact_binding &&
               *replay.resource_artifact_binding == *pending.resource_artifact_binding,
               "post-join replay invented a revision or duplicate identity");
        const auto updated = recovered.import(ObservedResource{
            joined_scope, joined_resource, "postjoin.md", "# joinednew\n",
            SourceTextOrigin::OriginalText, std::nullopt, 1}, 11);
        expect(updated.status == RawMarkdownProductImportStatus::Published &&
               updated.resource && updated.resource->revision.generation == 2,
               "post-join replay fixture did not publish its replacement");
        MdbxAuthoritativeArticleHydrationOptions hydration_options;
        hydration_options.context = context;
        hydration_options.table_prefix = "raw_catalog_test";
        hydration_options.raw_cas_root = cas;
        hydration_options.expected_manifest_schema_id =
            "agent_memory.m0_resource_importer.raw_chunks_original@raw_catalog_test";
        MdbxAuthoritativeArticleHydrator hydrator{std::move(hydration_options)};
        MdbxAuthoritativeArticleHydrationRequest request;
        request.candidate = {visible.front().candidate.knowledge_unit_id,
                             visible.front().candidate.unit_revision,
                             ProjectionKind::Original, 1.0F};
        request.scope_id = joined_scope;
        request.source_range = visible.front().hydration.source_range;
        request.claimed_resource_revision = visible.front().hydration.resource_revision;
        request.max_bytes = 4096;
        const auto stale = hydrator.hydrate(request);
        expect(stale.status == AuthoritativeArticleHydrationStatus::Stale && stale.bytes.empty(),
               "superseded post-join evidence returned source bytes");
    }

    {
        auto context = MdbxStorageContext::open(database.string());
        const ScopeId scope{"before-cas-scope"};
        auto fault_options = options(database, cas, context);
        fault_options.catalog_fault_injector = [](ArtifactCatalogFaultPoint point) {
            if(point == ArtifactCatalogFaultPoint::BeforeCasPublication) {
                throw std::runtime_error("deterministic pre-CAS interruption");
            }
        };
        auto interrupted = MdbxRawMarkdownProductIngestion(std::move(fault_options));
        const auto pending = interrupted.import(ObservedResource{
            scope, ResourceId{"resource:before-cas"}, "https://example.test/before-cas.md",
            "# Before CAS\n", SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 3);
        expect(pending.status == RawMarkdownProductImportStatus::Incomplete,
               "pre-CAS interruption was reported as published");
        const auto hits = interrupted.retrieve_and_hydrate(
            scope, RetrievalQuery{"Before CAS", std::nullopt, 8, {}}, 4096);
        assert_fail_closed(hits, "pre-CAS interruption exposed hydrated bytes", true);
        expect(pending.resource && hits.front().candidate.knowledge_unit_id ==
                   pending.resource->raw_units.front(), "pre-CAS candidate identity changed");
    }

    {
        auto context = MdbxStorageContext::open(database.string());
        const ScopeId scope{"after-cas-scope"};
        auto fault_options = options(database, cas, context);
        fault_options.catalog_fault_injector = [](ArtifactCatalogFaultPoint point) {
            if(point == ArtifactCatalogFaultPoint::AfterCasPublication) {
                throw std::runtime_error("deterministic post-CAS interruption");
            }
        };
        auto interrupted = MdbxRawMarkdownProductIngestion(std::move(fault_options));
        const auto pending = interrupted.import(ObservedResource{
            scope, ResourceId{"resource:after-cas"}, "https://example.test/after-cas.md",
            "# After CAS\n", SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 3);
        expect(pending.status == RawMarkdownProductImportStatus::Incomplete,
               "post-CAS interruption was reported as published");
        const auto hits = interrupted.retrieve_and_hydrate(
            scope, RetrievalQuery{"After CAS", std::nullopt, 8, {}}, 4096);
        assert_fail_closed(hits, "post-CAS interruption exposed hydrated bytes", true);
        expect(pending.resource && hits.front().candidate.knowledge_unit_id ==
                   pending.resource->raw_units.front(), "post-CAS candidate identity changed");
    }

    {
        auto context = MdbxStorageContext::open(database.string());
        const ScopeId scope{"catalog-fault-scope"};
        auto fault_options = options(database, cas, context);
        fault_options.catalog_fault_injector = [](ArtifactCatalogFaultPoint point) {
            if(point == ArtifactCatalogFaultPoint::AfterCatalogCommit) {
                throw std::runtime_error("deterministic catalog interruption");
            }
        };
        auto interrupted = MdbxRawMarkdownProductIngestion(std::move(fault_options));
        const auto pending = interrupted.import(ObservedResource{
            scope, ResourceId{"resource:fault"}, "https://example.test/fault.md",
            "# Fault recovery\n\nThe catalog receipt is replayable.\n",
            SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 3);
        expect(pending.status == RawMarkdownProductImportStatus::Incomplete,
               "catalog interruption was reported as published");
        const auto hits = interrupted.retrieve_and_hydrate(
            scope, RetrievalQuery{"catalog receipt", std::nullopt, 8, {}}, 4096);
        assert_fail_closed(hits, "catalog interruption exposed hydrated bytes", true);
        expect(pending.resource && hits.front().candidate.knowledge_unit_id ==
                   pending.resource->raw_units.front(), "post-catalog candidate identity changed");
    }

    {
        auto context = MdbxStorageContext::open(database.string());
        const ScopeId scope{"catalog-fault-scope"};
        auto recovered = MdbxRawMarkdownProductIngestion(
            options(database, cas, context));
        const auto replay = recovered.import(ObservedResource{
            scope, ResourceId{"resource:fault"}, "https://example.test/fault.md",
            "# Fault recovery\n\nThe catalog receipt is replayable.\n",
            SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 3);
        expect(replay.status == RawMarkdownProductImportStatus::Published,
               "catalog interruption did not recover on replay");
        assert_recovered(recovered, scope, replay,
                         "# Fault recovery\n\nThe catalog receipt is replayable.\n");
    }

    {
        auto context = MdbxStorageContext::open(database.string());
        auto recovered = MdbxRawMarkdownProductIngestion(
            options(database, cas, context));
        const auto before_cas_replay = recovered.import(ObservedResource{
            ScopeId{"before-cas-scope"}, ResourceId{"resource:before-cas"},
            "https://example.test/before-cas.md", "# Before CAS\n",
            SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 3);
        expect(before_cas_replay.status == RawMarkdownProductImportStatus::Published,
               "pre-CAS interruption did not recover on replay");
        assert_recovered(recovered, ScopeId{"before-cas-scope"}, before_cas_replay,
                         "# Before CAS\n");
        const auto after_cas_replay = recovered.import(ObservedResource{
            ScopeId{"after-cas-scope"}, ResourceId{"resource:after-cas"},
            "https://example.test/after-cas.md", "# After CAS\n",
            SourceTextOrigin::OriginalText, std::nullopt, 1
        }, 3);
        expect(after_cas_replay.status == RawMarkdownProductImportStatus::Published,
               "post-CAS interruption did not recover on replay");
        assert_recovered(recovered, ScopeId{"after-cas-scope"}, after_cas_replay,
                         "# After CAS\n");
    }

    {
        std::error_code missing_error;
        std::filesystem::remove_all(cas, missing_error);
        auto context = MdbxStorageContext::open(database.string());
        auto missing = MdbxRawMarkdownProductIngestion(
            options(database, cas, context));
        const auto hits = missing.retrieve_and_hydrate(
            scope, RetrievalQuery{"revised evidence", std::nullopt, 8, {}}, 4096);
        assert_fail_closed(hits, "missing CAS body escaped through product hydration", true,
                           AuthoritativeArticleHydrationDiagnostic::CasMissing);
    }

    {
        auto context = MdbxStorageContext::open(database.string());
        auto invalid = MdbxRawMarkdownProductIngestion(
            options(database, cas, context));
        const auto result = invalid.import(ObservedResource{
            scope, ResourceId{"resource:html"}, "https://example.test/page.html",
            "<p>not Markdown</p>", SourceTextOrigin::OriginalText, std::nullopt, 1
        });
        expect(result.status == RawMarkdownProductImportStatus::InvalidArgument,
               "non-Markdown input crossed the Raw Markdown boundary");

        const auto invalid_scope = invalid.import(ObservedResource{
            ScopeId{}, ResourceId{"resource:invalid-scope"},
            "https://example.test/invalid-scope.md", "# invalid\n",
            SourceTextOrigin::OriginalText, std::nullopt, 1
        });
        expect(invalid_scope.status == RawMarkdownProductImportStatus::InvalidArgument,
               "empty scope crossed the Raw Markdown boundary");
    }

    std::filesystem::remove_all(cas, error);
    std::filesystem::remove(database, error);
    std::cout << "raw Markdown product ingestion: PASS\n";
    return 0;
}

#else

int main() { return 0; }

#endif
