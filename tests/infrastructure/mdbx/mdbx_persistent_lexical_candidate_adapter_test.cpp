#include <agent_memory/infrastructure/mdbx/MdbxPersistentLexicalCandidateAdapter.hpp>
#include <agent_memory/lexical/FlatLexicalIndex.hpp>
#include <agent_memory/lexical/ExactLexicalIndex.hpp>
#include <agent_memory/lexical/StandardTokenizer.hpp>
#include <agent_memory/retrieval/OriginalProjection.hpp>

#if AGENT_MEMORY_HAS_MDBX

#include <agent_memory/infrastructure/mdbx/MdbxPersistentLexicalReadInternal.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <array>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <exception>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <tuple>
#include <vector>

namespace {

using namespace agent_memory;

LexicalIndexDescriptor descriptor(const ScopeId& scope) {
    std::array<std::uint8_t, 16> bytes{};
    bytes[0] = 7;
    bytes[15] = 8;
    return LexicalIndexDescriptor{
        LexicalIndexDescriptorRef{scope, ProjectionKind::Original,
                                  LexicalStatisticsEpoch{bytes}},
        "original", 1, "standard-v1", "lowercase-v1", {1}
    };
}

FlatLexicalUnitInput unit(
    const ScopeId& scope,
    std::uint64_t id,
    std::uint64_t revision,
    const char* resource,
    std::vector<std::string> tokens
) {
    return FlatLexicalUnitInput{
        scope, KnowledgeUnitId{id}, ProjectionKind::Original,
        ResourceId{resource}, revision, revision,
        ProjectionVersionRef{revision, revision, 1,
                             "m0.original.primary_text.v1"},
        std::move(tokens)
    };
}

MdbxPersistentLexicalIndexOptions options(
    const std::filesystem::path& path,
    const std::shared_ptr<MdbxStorageContext>& context,
    const ScopeId& scope
) {
    MdbxPersistentLexicalIndexOptions result;
    result.path = path.string();
    result.context = context;
    result.table_prefix = "candidate_adapter_test";
    result.descriptor = descriptor(scope);
    return result;
}

void require(bool value, const char* message) {
    if(!value) throw std::runtime_error(message);
}

class TestMdbxWorkspace final {
public:
    TestMdbxWorkspace() {
        const auto base = std::filesystem::temp_directory_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for(std::uint64_t attempt = 0; attempt < 1000; ++attempt) {
            const auto sequence = next_sequence.fetch_add(1);
            const auto candidate = base /
                ("agent_memory_candidate_adapter_" +
                 std::to_string(stamp) + "_" + std::to_string(sequence));
            std::error_code error;
            if(!std::filesystem::create_directory(candidate, error)) continue;
            m_root = candidate;
            m_database = m_root / "database.mdbx";
            m_marker = m_root / "owner.marker";
            std::ofstream marker(m_marker, std::ios::binary);
            marker << "agent-memory-candidate-adapter-owner-v1";
            if(!marker) throw std::runtime_error("failed to create workspace marker");
            m_foreign = base / (candidate.filename().string() + ".foreign");
            return;
        }
        throw std::runtime_error("failed to allocate exclusive MDBX workspace");
    }

    ~TestMdbxWorkspace() noexcept {
        try {
            std::ifstream marker(m_marker, std::ios::binary);
            std::string value;
            std::getline(marker, value);
            if(value == "agent-memory-candidate-adapter-owner-v1") {
                std::error_code error;
                std::filesystem::remove_all(m_root, error);
            }
        } catch(...) {
        }
    }

    [[nodiscard]] const std::filesystem::path& database_path() const noexcept {
        return m_database;
    }
    [[nodiscard]] const std::filesystem::path& foreign_path() const noexcept {
        return m_foreign;
    }

private:
    inline static std::atomic<std::uint64_t> next_sequence{0};
    std::filesystem::path m_root;
    std::filesystem::path m_database;
    std::filesystem::path m_marker;
    std::filesystem::path m_foreign;
};

class TestUnits final : public IKnowledgeUnitStore {
public:
    void upsert(KnowledgeUnitEnvelope value) override {
        values[value.id.value()] = std::move(value);
    }
    bool erase(const KnowledgeUnitId& id) override {
        return values.erase(id.value()) != 0;
    }
    std::vector<KnowledgeUnitId> scan_by_scope_and_kind(
        const ScopeId& scope, KnowledgeUnitKind kind
    ) const override {
        std::vector<KnowledgeUnitId> result;
        for(const auto& entry : values) {
            if(entry.second.scope_id == scope && entry.second.kind == kind) {
                result.emplace_back(entry.first);
            }
        }
        return result;
    }
    std::vector<KnowledgeUnitId> scan_by_scope(
        const ScopeId& scope
    ) const override {
        std::vector<KnowledgeUnitId> result;
        for(const auto& entry : values) {
            if(entry.second.scope_id == scope) result.emplace_back(entry.first);
        }
        return result;
    }
    KnowledgeUnitEnvelope create_or_get_unit(
        KnowledgeUnitCreateRequest
    ) override { throw std::logic_error("unused"); }
    std::optional<KnowledgeUnitEnvelope> find(
        const KnowledgeUnitId& id
    ) const override {
        const auto found = values.find(id.value());
        return found == values.end()
            ? std::nullopt : std::optional<KnowledgeUnitEnvelope>{found->second};
    }
    std::optional<KnowledgeUnitId> find_by_content_key(
        const KnowledgeUnitKey&
    ) const override { return std::nullopt; }
    KnowledgeUnitEnvelope update_mutable_fields(
        const KnowledgeUnitId&, KnowledgeUnitMutablePatch
    ) override { throw std::logic_error("unused"); }
private:
    std::map<std::uint64_t, KnowledgeUnitEnvelope> values;
};

class TestProjections final : public IProjectionStore {
public:
    void put(SearchProjection value) override {
        values.push_back(std::move(value));
    }
    std::vector<SearchProjection> list(
        const ScopeId& scope,
        const KnowledgeUnitId& id,
        std::optional<ProjectionKind> kind
    ) const override {
        std::vector<SearchProjection> result;
        for(const auto& value : values) {
            if(value.scope_id == scope && value.unit_id == id &&
               (!kind || value.kind == *kind)) result.push_back(value);
        }
        return result;
    }
    bool delete_revision(
        const ScopeId&, const KnowledgeUnitId&, ProjectionKind, std::uint64_t
    ) override { return false; }
private:
    std::vector<SearchProjection> values;
};

class TestManifests final : public IResourceManifestStorage {
public:
    void upsert_manifest(ResourceManifest value) override {
        values[value.revision.resource_id.value()] = std::move(value);
    }
    std::optional<ResourceManifest> find_manifest(
        const ResourceId& id
    ) const override {
        const auto found = values.find(id.value());
        return found == values.end()
            ? std::nullopt : std::optional<ResourceManifest>{found->second};
    }
    bool erase_manifest(const ResourceId& id) override {
        return values.erase(id.value()) != 0;
    }
private:
    std::map<std::string, ResourceManifest> values;
};

SourceRefSummary source_ref(const ResourceId& resource) {
    SourceRefSummary value;
    value.resource_id = resource;
    value.uri = "memory://" + resource.value();
    value.resource_revision = ResourceRevisionRef{resource, 1, ResourceBodyDigest{}};
    value.preview = "shared evidence";
    value.quote_hash = compute_quote_hash(value.preview);
    value.excerpt = TextRange{0, value.preview.size()};
    value.confidence = 1.0;
    return value;
}

KnowledgeUnitEnvelope admitted_unit(
    const ScopeId& scope,
    const KnowledgeUnitId& id,
    const ResourceId& resource,
    const std::string& text
) {
    KnowledgeUnitEnvelope value;
    value.id = id;
    value.kind = KnowledgeUnitKind::Chunk;
    value.scope_id = scope;
    value.primary_text = text;
    value.display_text = text;
    value.sources = {source_ref(resource)};
    value.revision = 1;
    value.content_hash_recipe_version = 2;
    return value;
}

ResourceManifest admitted_manifest(
    const ResourceId& resource,
    const KnowledgeUnitId& id,
    std::uint64_t generation = 1
) {
    ResourceManifest value;
    value.revision.resource_id = resource;
    value.revision.generation = generation;
    value.revision.body_digest = ResourceBodyDigest{};
    value.records = {
        {DerivedRecordKind::Custom, {},
         "knowledge_unit:" + std::to_string(id.value()), 0},
        {DerivedRecordKind::Custom, {},
         "original_projection:" + std::to_string(id.value()), 0}
    };
    value.schema = ResourceManifestSchema{
        "agent_memory.m0_resource_importer.raw_chunks_original@agent_memory", 1};
    value.payload_version = ResourceManifestPayloadVersion::V6;
    return value;
}

void test_bm25_window(const std::filesystem::path& path) {
    const ScopeId scope{"bm25-window"};
    StandardTokenizer tokenizer;
    const std::vector<std::string> bodies{
        "alpha alpha", "alpha alpha alpha filler filler filler",
        "alpha alpha", "beta filler filler filler"};
    TokenId beta_id;
    const auto check_retired_beta = [&](MdbxPersistentLexicalIndex& index,
                                       const MdbxPersistentLexicalCandidateAdapter& adapter) {
        {
            const auto snapshot = index.read_snapshot();
            require(snapshot.index.find_token_id("beta") == beta_id &&
                        snapshot.index.posting_count(beta_id) == 0 &&
                        !snapshot.index.find_token_stats(beta_id),
                    "erased term did not keep its ID without active postings/statistics");
        }
        RetrievalQuery query;
        query.limit = 1;
        query.text = "beta";
        const auto retired = adapter.generate_window(query);
        require(retired.completeness == PersistentLexicalCandidateCompleteness::Complete &&
                    retired.candidates.empty() && retired.examined_postings == 0 &&
                    retired.diagnostic.empty(),
                "retired dictionary term was not a complete empty BM25 window");

        query.text = "alpha";
        const auto active = adapter.generate_window(query);
        query.text = "beta alpha";
        const auto mixed = adapter.generate_window(query);
        require(active.completeness == PersistentLexicalCandidateCompleteness::Complete &&
                    mixed.completeness == active.completeness &&
                    active.candidates.size() == 1 && mixed.candidates.size() == 1 &&
                    active.examined_postings == 1 && mixed.examined_postings == 1 &&
                    mixed.candidates[0].identity.knowledge_unit_id ==
                        active.candidates[0].identity.knowledge_unit_id &&
                    mixed.candidates[0].identity.score == active.candidates[0].identity.score,
                "retired term changed the active term's BM25 result");
    };
    {
        auto context = MdbxStorageContext::open(path.string());
        auto config = options(path, context, scope);
        config.table_prefix = "bm25_window_test";
        MdbxPersistentLexicalIndex index{config};
        ExactLexicalIndex oracle;
        TestUnits units;
        TestProjections projections;
        TestManifests manifests;
        for(std::size_t i = 0; i < bodies.size(); ++i) {
            const auto id = static_cast<std::uint64_t>(i + 1);
            const auto resource = "bm25-resource-" + std::to_string(id);
            const auto tokens = tokenizer.tokenize(bodies[i]).tokens;
            std::vector<std::string> normalized;
            for(const auto& token : tokens) normalized.push_back(token.text);
            index.upsert(unit(scope, id, 1, resource.c_str(), normalized));
            oracle.upsert(LexicalDocumentRecord{
                ChunkId{"oracle-" + std::to_string(id)},
                ResourceRevision{ResourceId{resource}, 1}, tokens, {}});
            const auto canonical = admitted_unit(
                scope, KnowledgeUnitId{id}, ResourceId{resource}, bodies[i]);
            units.upsert(canonical);
            projections.put(make_original_projection(canonical, 1));
            manifests.upsert_manifest(admitted_manifest(ResourceId{resource}, canonical.id));
        }
        PersistentLexicalCandidateOptions bm25;
        bm25.scoring = PersistentLexicalScoring::Bm25;
        MdbxPersistentLexicalCandidateAdapter adapter{index, tokenizer, bm25};
        MdbxPersistentLexicalCandidateAdapter legacy{index, tokenizer};
        RetrievalQuery query;
        query.text = "alpha";
        query.limit = 1;
        const auto window = adapter.generate_window(query);
        require(window.completeness == PersistentLexicalCandidateCompleteness::Complete &&
                    window.candidates.size() == 3 && window.examined_postings == 3,
                "BM25 window was prematurely limited to query.limit");
        require(window.candidates[0].identity.knowledge_unit_id == KnowledgeUnitId{1} &&
                    window.candidates[1].identity.knowledge_unit_id == KnowledgeUnitId{3} &&
                    window.candidates[2].identity.knowledge_unit_id == KnowledgeUnitId{2},
                "BM25 length normalization or deterministic tie order failed");
        // Independently computed double-precision formula, frozen as literals.
        require(std::fabs(window.candidates[0].identity.score - 0.5909407355197933) < 1e-6 &&
                    std::fabs(window.candidates[2].identity.score - 0.5043888096103286) < 1e-6,
                "persistent BM25 scores disagree with independent numeric goldens");
        const auto complete = admit_persistent_lexical_candidates(
            scope, window, units, projections, manifests, tokenizer);
        require(complete.completeness == RevisionBoundCompleteness::Complete &&
                    complete.candidate_count == window.candidates.size() &&
                    complete.results.size() == window.candidates.size() &&
                    complete.admitted_count == 3 && complete.stale_count == 0 &&
                    complete.unavailable_count == 0,
                "complete generated BM25 window was not fully admitted");
        for(std::size_t i = 0; i < window.candidates.size(); ++i) {
            const auto& identity = window.candidates[i].identity;
            const auto& result = complete.results[i];
            require(result.knowledge_unit_id == identity.knowledge_unit_id &&
                        result.score == identity.score &&
                        result.freshness == RevisionBoundFreshness::Current &&
                        result.materialization == RevisionBoundMaterialization::SummaryOnly &&
                        result.text == bodies[identity.knowledge_unit_id.value() - 1],
                    "complete admission changed candidate order, score or canonical text");
        }
        require(legacy.generate(query).candidates.front().identity.knowledge_unit_id ==
                    KnowledgeUnitId{2},
                "opt-in BM25 changed the default TF ranking");
        require(adapter.generate(query).candidates.size() == 1,
                "legacy generate limiting semantics changed");
        LexicalSearchQuery exact_query;
        exact_query.terms = {"alpha"};
        exact_query.limit = 8;
        const auto exact = oracle.search(exact_query);
        require(exact.size() == window.candidates.size(), "BM25 oracle membership count differs");
        for(std::size_t i = 0; i < exact.size(); ++i) {
            require(exact[i].chunk_id == ChunkId{"oracle-" + std::to_string(
                        window.candidates[i].identity.knowledge_unit_id.value())} &&
                        std::fabs(exact[i].score - window.candidates[i].identity.score) < 1e-5F,
                    "persistent BM25 membership/score parity failed");
        }
        query.text = "alpha alpha";
        const auto repeated = adapter.generate_window(query);
        require(repeated.examined_postings == 6 && repeated.candidates.size() == 3 &&
                    std::fabs(repeated.candidates[0].identity.score -
                        2.0F * window.candidates[0].identity.score) < 1e-6F,
                "repeated query terms did not contribute repeatedly");
        auto no_normalization = bm25;
        no_normalization.bm25.b = 0.0F;
        MdbxPersistentLexicalCandidateAdapter unnormalized{index, tokenizer, no_normalization};
        query.text = "alpha";
        require(unnormalized.generate_window(query).candidates[0].identity.knowledge_unit_id ==
                    KnowledgeUnitId{2}, "explicit BM25 parameter override was ignored");
        auto invalid_options = bm25;
        invalid_options.bm25.k1 = 0.0F;
        auto invalid_policy = bm25;
        invalid_policy.scoring = static_cast<PersistentLexicalScoring>(255);
        for(const auto& invalid : {invalid_options, invalid_policy}) {
            bool rejected = false;
            try {
                MdbxPersistentLexicalCandidateAdapter bad{index, tokenizer, invalid};
            } catch(const std::invalid_argument&) {
                rejected = true;
            }
            require(rejected, "invalid BM25 adapter configuration was accepted");
        }
        query.text = "unmatched";
        require(adapter.generate_window(query).candidates.empty(),
                "zero-score candidates leaked into BM25 window");

        query.text = "alpha";
        auto bounded_options = bm25;
        bounded_options.max_candidates = 1;
        MdbxPersistentLexicalCandidateAdapter bounded{index, tokenizer, bounded_options};
        const auto bounded_result = bounded.generate_window(query);
        require(bounded_result.completeness ==
                    PersistentLexicalCandidateCompleteness::Truncated &&
                    bounded_result.candidates.size() == 1,
                "candidate cap masqueraded as complete BM25 top-K");
        const auto bounded_admission = admit_persistent_lexical_candidates(
            scope, bounded_result, units, projections, manifests, tokenizer);
        require(bounded_admission.completeness == RevisionBoundCompleteness::BudgetExceeded &&
                    bounded_admission.candidate_count == 1 &&
                    bounded_admission.results.size() == 1 &&
                    bounded_admission.admitted_count == 1 &&
                    bounded_admission.results[0].knowledge_unit_id ==
                        bounded_result.candidates[0].identity.knowledge_unit_id &&
                    bounded_admission.results[0].freshness == RevisionBoundFreshness::Current &&
                    bounded_admission.results[0].materialization ==
                        RevisionBoundMaterialization::SummaryOnly &&
                    !bounded_admission.results[0].text.empty(),
                "generated candidate truncation lost its budget outcome during admission");
        bounded_options = bm25;
        bounded_options.max_postings_per_term = 1;
        MdbxPersistentLexicalCandidateAdapter prefix{index, tokenizer, bounded_options};
        const auto prefix_result = prefix.generate_window(query);
        require(prefix_result.completeness == PersistentLexicalCandidateCompleteness::Truncated &&
                    prefix_result.examined_postings == 1 && prefix_result.candidates.size() == 1,
                "posting cap did not bound work and report truncation");
        const auto prefix_admission = admit_persistent_lexical_candidates(
            scope, prefix_result, units, projections, manifests, tokenizer);
        require(prefix_admission.completeness == RevisionBoundCompleteness::BudgetExceeded &&
                    prefix_admission.candidate_count == 1 &&
                    prefix_admission.results.size() == 1 &&
                    prefix_admission.admitted_count == 1 &&
                    prefix_admission.results[0].knowledge_unit_id ==
                        prefix_result.candidates[0].identity.knowledge_unit_id &&
                    prefix_admission.results[0].freshness == RevisionBoundFreshness::Current &&
                    prefix_admission.results[0].materialization ==
                        RevisionBoundMaterialization::SummaryOnly &&
                    !prefix_admission.results[0].text.empty(),
                "generated posting truncation lost its budget outcome during admission");

        // Reject a stale top hit and an out-of-scope tie before final top-K.
        auto stale = units.find(KnowledgeUnitId{1}).value();
        ++stale.revision;
        units.upsert(stale);
        auto foreign = units.find(KnowledgeUnitId{3}).value();
        foreign.scope_id = ScopeId{"foreign"};
        units.upsert(foreign);
        const auto admitted = admit_persistent_lexical_candidates(
            scope, window, units, projections, manifests, tokenizer);
        require(admitted.completeness == RevisionBoundCompleteness::Complete &&
                    admitted.candidate_count == window.candidates.size() &&
                    admitted.results.size() == window.candidates.size() &&
                    admitted.admitted_count == 1 && admitted.stale_count == 2 &&
                    admitted.unavailable_count == 0,
                "canonical rejection changed complete-window outcome or accounting");
        for(std::size_t i = 0; i < window.candidates.size(); ++i) {
            require(admitted.results[i].knowledge_unit_id ==
                        window.candidates[i].identity.knowledge_unit_id &&
                        admitted.results[i].score == window.candidates[i].identity.score,
                    "canonical rejection reordered or rescored candidate observations");
        }
        require(admitted.results[0].freshness == RevisionBoundFreshness::Stale &&
                    admitted.results[1].freshness == RevisionBoundFreshness::Stale &&
                    admitted.results[2].freshness == RevisionBoundFreshness::Current,
                "stale and out-of-scope observations did not precede the current result");
        std::vector<RevisionBoundRetrievalResult> current;
        for(const auto& result : admitted.results) {
            if(result.freshness == RevisionBoundFreshness::Current &&
               result.materialization == RevisionBoundMaterialization::SummaryOnly) {
                current.push_back(result);
            } else {
                require(result.materialization == RevisionBoundMaterialization::Unavailable &&
                            result.text.empty(),
                        "rejected candidate exposed canonical text");
            }
        }
        if(current.size() > query.limit) current.resize(query.limit);
        require(admitted.stale_count == 2 && current.size() == 1 &&
                    current.front().knowledge_unit_id == KnowledgeUnitId{2},
                "full-window admission failed to retain a lower ranked current hit");

        const auto alpha_id = index.read_snapshot().index.find_token_id("alpha").value();
        for(const auto fault : {FlatLexicalStatisticsFaultPoint::RemoveTokenStatistics,
                               FlatLexicalStatisticsFaultPoint::DocumentFrequencyTooHigh,
                               FlatLexicalStatisticsFaultPoint::DocumentFrequencyTooLow}) {
            index.set_statistics_fault_for_testing(alpha_id, fault);
            const auto corrupt = adapter.generate_window(query);
            require(corrupt.completeness ==
                        PersistentLexicalCandidateCompleteness::InconsistentSnapshot &&
                        corrupt.candidates.empty(),
                    "BM25 accepted corrupt statistics");
            const auto corrupt_admission = admit_persistent_lexical_candidates(
                scope, corrupt, units, projections, manifests, tokenizer);
            require(corrupt_admission.completeness ==
                        RevisionBoundCompleteness::InconsistentSnapshot &&
                        corrupt_admission.results.empty() &&
                        corrupt_admission.candidate_count == 0 &&
                        corrupt_admission.admitted_count == 0 &&
                        !corrupt_admission.diagnostic.empty(),
                    "generated corrupt-statistics outcome did not fail closed during admission");
        }
        index.set_statistics_fault_for_testing(
            alpha_id, FlatLexicalStatisticsFaultPoint::RemoveTokenStatistics);
        query.metadata_filters = {{"tag", "restricted"}};
        const auto unsupported = adapter.generate_window(query);
        require(unsupported.completeness ==
                    PersistentLexicalCandidateCompleteness::UnsupportedQuery &&
                    unsupported.candidates.empty() &&
                    unsupported.frontier.publication_sequence.empty(),
                "unsupported filters read the lexical snapshot or returned hits");
        const auto unsupported_admission = admit_persistent_lexical_candidates(
            scope, unsupported, units, projections, manifests, tokenizer);
        require(unsupported_admission.completeness == RevisionBoundCompleteness::UnsupportedQuery &&
                    unsupported_admission.results.empty() &&
                    unsupported_admission.candidate_count == 0 &&
                    unsupported_admission.admitted_count == 0 &&
                    !unsupported_admission.diagnostic.empty(),
                "generated unsupported-filter outcome did not fail closed during admission");
        query.metadata_filters.clear();
        require(adapter.generate_window(query).completeness ==
                    PersistentLexicalCandidateCompleteness::InconsistentSnapshot,
                "unsupported-query preflight consumed the snapshot fault hook");

        // Update and erase must change N/DF/avgdl, not only candidate identity.
        index.upsert(unit(scope, 1, 2, "bm25-resource-1", {"updated"}),
            FlatLexicalExpectedState{KnowledgeUnitId{1}, 1, 1,
                ProjectionVersionRef{1, 1, 1, "m0.original.primary_text.v1"}});
        require(index.erase(KnowledgeUnitId{3}), "BM25 fixture erase failed");
        query.text = "alpha";
        const auto after = adapter.generate_window(query);
        // N=3, total=11, df=1, dl=6, tf=3 (independent formula below).
        const double expected = std::log(1.0 + 2.5 / 1.5) *
            (3.0 * 2.5 / (3.0 + 1.5 * (0.25 + 0.75 * 6.0 / (11.0 / 3.0))));
        require(after.candidates.size() == 1 &&
                    after.candidates[0].identity.knowledge_unit_id == KnowledgeUnitId{2} &&
                    std::fabs(after.candidates[0].identity.score - expected) < 1e-6,
                "BM25 update/erase left stale N/DF/length statistics");

        {
            const auto snapshot = index.read_snapshot();
            beta_id = snapshot.index.find_token_id("beta").value();
            require(snapshot.index.posting_count(beta_id) == 1 &&
                        snapshot.index.find_token_stats(beta_id).has_value(),
                    "retirement fixture needs an active beta posting before erase");
        }
        require(index.erase(KnowledgeUnitId{4}), "last beta posting erase failed");
        check_retired_beta(index, adapter);
    }
    {
        auto context = MdbxStorageContext::open(path.string());
        auto config = options(path, context, scope);
        config.table_prefix = "bm25_window_test";
        MdbxPersistentLexicalIndex reopened{config};
        PersistentLexicalCandidateOptions bm25;
        bm25.scoring = PersistentLexicalScoring::Bm25;
        MdbxPersistentLexicalCandidateAdapter adapter{reopened, tokenizer, bm25};
        RetrievalQuery query;
        query.text = "updated";
        query.limit = 1;
        const auto result = adapter.generate_window(query);
        require(result.candidates.size() == 1 &&
                    result.candidates[0].identity.unit_revision == 2 &&
                    result.candidates[0].identity.score > 0.0F,
                "reopen lost BM25 revision/scoring");
        check_retired_beta(reopened, adapter);
    }
}

void test_operation_owned_read(const std::filesystem::path& path) {
    using mdbx_detail::PersistentLexicalReadAccess;
    using mdbx_detail::score_persistent_lexical_window;
    using mdbx_detail::score_selected_persistent_lexical_window;
    const ScopeId scope{"op"};
    auto context = MdbxStorageContext::open(path.string());
    auto config = options(path, context, scope);
    config.table_prefix = "operation_read_test";
    config.max_payload_bytes = 4096;
    MdbxPersistentLexicalIndex index{config};
    index.upsert(unit(scope, 1, 1, "resource-first", {"alpha"}));
    StandardTokenizer tokenizer;
    PersistentLexicalCandidateOptions bm25;
    bm25.scoring = PersistentLexicalScoring::Bm25;
    const RetrievalQuery query{"alpha", std::nullopt, 1, {}};
    MdbxPersistentLexicalCandidateAdapter legacy{index, tokenizer, bm25};
    const auto original = legacy.generate_window(query);
    auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    const auto view = PersistentLexicalReadAccess::capture(index, read);
    std::exception_ptr writer_error;
    std::thread writer([&] {
        try {
            index.upsert(unit(scope, 2, 1, "resource-new", {"alpha", "alpha"}));
        } catch(...) {
            writer_error = std::current_exception();
        }
    });
    writer.join();
    if(writer_error) std::rethrow_exception(writer_error);
    const auto old_pin = PersistentLexicalReadAccess::capture(index, read);
    require(old_pin.index.size() == 1 && old_pin.frontier.publication_sequence.value() ==
                view.frontier.publication_sequence.value(),
            "capture reopened after the concurrent commit");
    require(score_persistent_lexical_window(old_pin, query, tokenizer, bm25).candidates.size() == 1,
            "scorer did not work under the caller's existing transaction");
    const auto selected = score_selected_persistent_lexical_window(index, read, query, tokenizer, bm25);
    require(selected.candidates.size() == 1 && selected.examined_postings == 1 &&
                selected.frontier.publication_sequence.value() == view.frontier.publication_sequence.value() &&
                selected.candidates.front().identity.knowledge_unit_id == KnowledgeUnitId{1},
            "selective read moved to the new generation instead of using the caller's pin");
    read.commit();
    const auto next = legacy.generate_window(query);
    auto fresh_read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    const auto fresh_view = PersistentLexicalReadAccess::capture(index, fresh_read);
    fresh_read.commit();
    class CountingTokenizer final : public ITokenizer {
    public:
        TokenizationResult tokenize(std::string_view text,
                                    const TokenizeOptions& opts) const override {
            ++calls;
            return delegate.tokenize(text, opts);
        }
        StandardTokenizer delegate;
        mutable std::size_t calls = 0;
    } count_tokens;
    using mdbx_detail::score_authorized_reference_lexical_window;
    auto strict = bm25;
    strict.max_candidates = 1;
    const std::set<KnowledgeUnitId> eligible{KnowledgeUnitId{2}};
    const auto raw_refused = score_authorized_reference_lexical_window(
        fresh_view, query, count_tokens, strict, eligible, {query.text.size() - 1, 2});
    require(raw_refused.completeness == PersistentLexicalCandidateCompleteness::Truncated &&
                raw_refused.candidates.empty() && count_tokens.calls == 0,
            "raw-query byte budget must refuse before tokenizer invocation");
    const auto filtered = score_authorized_reference_lexical_window(
        fresh_view, query, count_tokens, strict, eligible, {query.text.size(), 2});
    const auto baseline_hit = std::find_if(next.candidates.begin(), next.candidates.end(),
        [](const auto& candidate) { return candidate.identity.knowledge_unit_id == KnowledgeUnitId{2}; });
    require(filtered.completeness == PersistentLexicalCandidateCompleteness::Complete &&
                filtered.candidates.size() == 1 && baseline_hit != next.candidates.end() &&
                filtered.candidates.front().identity.knowledge_unit_id == KnowledgeUnitId{2} &&
                filtered.candidates.front().identity.score == baseline_hit->identity.score &&
                filtered.examined_postings == 2 && count_tokens.calls == 1,
            "denied posting consumed the candidate budget or changed authorized corpus statistics");
    const RetrievalQuery repeated{"alpha alpha", std::nullopt, 1, {}};
    const auto repeat_refused = score_authorized_reference_lexical_window(
        fresh_view, repeated, count_tokens, strict, eligible, {repeated.text.size(), 3});
    require(repeat_refused.completeness == PersistentLexicalCandidateCompleteness::Truncated &&
                repeat_refused.candidates.empty() && repeat_refused.examined_postings == 2,
            "aggregate posting budget must charge repeated terms before their next visit");
    const auto from_owned = score_persistent_lexical_window(view, query, tokenizer, bm25);
    require(next.candidates.size() == 2 && from_owned.candidates.size() == 1 &&
                original.candidates.size() == 1 &&
                from_owned.completeness == original.completeness &&
                from_owned.examined_postings == original.examined_postings &&
                from_owned.candidates.front().identity.score == original.candidates.front().identity.score,
            "owned view did not preserve the old ranked window after transaction close");
    const auto& hit = from_owned.candidates.front();
    require(hit.identity.knowledge_unit_id == KnowledgeUnitId{1} &&
                hit.identity.unit_revision == 1 && hit.identity.projection_kind == ProjectionKind::Original &&
                hit.scope_id == scope && hit.resource_id == ResourceId{"resource-first"} &&
                hit.resource_generation == 1 && hit.projection_version.unit_revision_at_build == 1 &&
                hit.projection_version.projection_revision == 1 &&
                hit.projection_version.derivation_generation == 1 &&
                hit.projection_version.derivation_fingerprint == "m0.original.primary_text.v1",
            "operation window lost the full candidate binding");

    auto rejected = [&](const mdbxc::Transaction& transaction) {
        try {
            (void)PersistentLexicalReadAccess::capture(index, transaction);
            return false;
        } catch(const std::invalid_argument&) {
            return true;
        }
    };
    require(rejected(read), "closed transaction accepted");
    auto write = context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    require(rejected(write), "write transaction accepted");
    write.rollback();
    auto other = MdbxStorageContext::open((path.parent_path() / "other.mdbx").string());
    auto foreign = other->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    require(rejected(foreign), "foreign transaction accepted");
    foreign.commit();

    mdbxc::KeyValueTable<std::string, std::string> raw{
        context->connection(), "operation_read_test_lexical_posting_segments"};
    const auto key = std::string{"flat-v2\x1f" "6f70\x1f"}
        + std::to_string(static_cast<std::uint16_t>(ProjectionKind::Original));
    raw.insert_or_assign(key, std::string(config.max_payload_bytes + 1, 'x'));
    auto oversized = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    bool refused = false;
    try {
        (void)PersistentLexicalReadAccess::capture(index, oversized);
    } catch(const std::runtime_error& error) {
        refused = std::string_view(error.what()) == "persistent lexical payload exceeds configured limit";
    }
    require(refused, "owned read did not enforce the payload budget before decode");
    refused = false;
    try {
        (void)score_selected_persistent_lexical_window(index, oversized, query, tokenizer, bm25);
    } catch(const std::runtime_error& error) {
        refused = std::string_view(error.what()) == "persistent lexical payload exceeds configured limit";
    }
    require(refused, "selective read did not enforce the payload budget before decode");
}

void require_same_window(const PersistentLexicalCandidateResponse& full,
                         const PersistentLexicalCandidateResponse& selected) {
    const auto& left = full.frontier;
    const auto& right = selected.frontier;
    require(selected.completeness == full.completeness &&
                selected.diagnostic == full.diagnostic &&
                selected.examined_postings == full.examined_postings &&
                selected.candidates.size() == full.candidates.size() &&
                right.publication_sequence.value() == left.publication_sequence.value() &&
                right.index_descriptor.ref == left.index_descriptor.ref &&
                right.index_descriptor.projection_schema_id == left.index_descriptor.projection_schema_id &&
                right.index_descriptor.projection_schema_version == left.index_descriptor.projection_schema_version &&
                right.index_descriptor.tokenizer_fingerprint == left.index_descriptor.tokenizer_fingerprint &&
                right.index_descriptor.normalization_fingerprint == left.index_descriptor.normalization_fingerprint &&
                right.index_descriptor.supported_posting_layout_versions ==
                    left.index_descriptor.supported_posting_layout_versions &&
                right.active_snapshot.statistics_epoch == left.active_snapshot.statistics_epoch &&
                right.active_snapshot.statistics_generation == left.active_snapshot.statistics_generation &&
                right.active_snapshot.posting_layout_version == left.active_snapshot.posting_layout_version &&
                right.consistency == left.consistency &&
                left.observed_unit_revisions.empty() && right.observed_unit_revisions.empty(),
            "selective window changed its frontier, completeness or visited postings");
    const auto binding = [](const PersistentLexicalCandidate& candidate) {
        const auto& id = candidate.identity;
        const auto& version = candidate.projection_version;
        return std::tie(id.knowledge_unit_id, id.unit_revision, id.projection_kind, id.score,
                        candidate.scope_id, candidate.resource_id, candidate.resource_generation,
                        version.unit_revision_at_build, version.projection_revision,
                        version.derivation_generation, version.derivation_fingerprint);
    };
    for(std::size_t i = 0; i < full.candidates.size(); ++i) {
        require(binding(selected.candidates[i]) == binding(full.candidates[i]),
                "selective window changed candidate order, score or revision binding");
    }
}

void test_authorized_daat_window(const std::filesystem::path& path) {
    using namespace mdbx_detail;
    using Completeness = PersistentLexicalCandidateCompleteness;

    const ScopeId scope{"daat-window"};
    const auto context = MdbxStorageContext::open(path.string());
    auto config = options(path, context, scope);
    config.table_prefix = "daat_window_test";
    MdbxPersistentLexicalIndex index{config};
    index.upsert(unit(scope, 98, 1, "retired", {"retired"}));
    require(index.erase(KnowledgeUnitId{98}), "DAAT fixture failed to retire term");
    const std::vector<std::string> tie{"alpha", "alpha", "beta", "gamma"};
    std::map<KnowledgeUnitId, FlatLexicalUnitInput> publication;
    std::set<KnowledgeUnitId> eligible;
    const KnowledgeUnitId denied{120};
    const KnowledgeUnitId wide{0x100000001ULL};
    for(const auto& row : {
        unit(scope, 401, 2, "tie-a", tie), unit(scope, 7, 3, "tie-b", tie),
        unit(scope, wide.value(), 4, "tie-wide", tie),
        unit(scope, denied.value(), 5, "denied-leader", std::vector<std::string>(8, "rare")),
        unit(scope, 2, 1, "near-tie", {"alpha", "alpha", "beta", "gamma", "pad"}),
        unit(scope, 256, 1, "short", {"beta", "alpha"}),
        unit(scope, 601, 1, "nonmatch", {"noise"}),
        unit(scope, 111, 1, "dual", {"alpha", "gamma"}),
        unit(scope, 513, 1, "repeat", {"alpha", "alpha", "alpha"})
    }) {
        index.upsert(row); // Persist in deliberately non-numeric order.
        publication.emplace(row.unit_id, row);
        if(row.unit_id != denied) eligible.insert(row.unit_id);
    }
    StandardTokenizer tokenizer;
    // Keep the leader sensitive to sorting repeated FP32 contributions
    // with both the original and the log1p IDF.
    const auto query = tokenizer.tokenize(
        "gamma alpha beta gamma beta rare alpha alpha alpha retired unknown rare rare").tokens;
    constexpr auto payload_cap = 16'384;
    constexpr std::size_t visited = 51;
    constexpr std::size_t scored = 7;
    const SelectedDaatScoringLimits limits{query.size(), 7, visited, scored, scored};
    auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    const auto view = PersistentLexicalReadAccess::capture_matching_selected_publication(
        index, read, publication, query, payload_cap, 18);
    require(view && view->work.postings_constructed == 18 && view->find_token_id("retired"),
            "DAAT fixture did not capture strict B1 with a retired dictionary term");
    const auto reference = [&](const std::vector<Token>& terms, const auto& permitted,
                               const Bm25Options& bm25 = Bm25Options{}) {
        PersistentLexicalCandidateOptions policy{16, 7, query.size(), PersistentLexicalScoring::Bm25, bm25};
        return score_authorized_selected_reference_terms(index, read, publication, payload_cap,
            terms, policy, permitted, ReferenceLexicalScoringLimits{256, visited, 18});
    };
    const auto result = score_authorized_selected_daat(*view, query, {}, eligible, limits);
    require(result.response.completeness == Completeness::Complete && result.scored_units == scored &&
                result.retained_peak == scored && result.response.examined_postings == visited &&
                result.response.candidates.size() == scored,
            "DAAT did not retain the complete authorized window at exact caps");
    require_same_window(reference(query, eligible), result.response);
    const auto& ranked = result.response.candidates;
    require(ranked[0].identity.knowledge_unit_id == KnowledgeUnitId{7} &&
                ranked[1].identity.knowledge_unit_id == KnowledgeUnitId{401} &&
                ranked[2].identity.knowledge_unit_id == wide &&
                ranked[0].identity.score == ranked[2].identity.score,
            "DAAT changed numeric tie order across sparse/wide IDs");

    auto all = eligible;
    all.insert(denied);
    auto unbounded = limits;
    ++unbounded.max_scored_units;
    ++unbounded.max_retained_candidates;
    const auto allowed = score_authorized_selected_daat(*view, query, {}, all, unbounded);
    require_same_window(reference(query, all), allowed.response);
    require(allowed.response.candidates.size() == 8 &&
                allowed.response.candidates.front().identity.knowledge_unit_id == denied,
            "DAAT denied-leader fixture was not a leader before eligibility");

    // The title is the first alpha of exactly one tied document. Re-use
    // the flat TF/DF population for every formula, including both roles.
    ProjectionFieldSplit fields;
    fields.descriptor = view->frontier.index_descriptor.ref;
    fields.sequence = view->frontier.publication_sequence;
    const KnowledgeUnitId title_id{401};
    for(const auto& item : publication) {
        const auto& u = item.second;
        ProjectionFieldSplit::Unit row{u.resource_id, u.resource_generation, u.projection_version, {}};
        if(item.first == title_id) {
            row.parts.push_back({ProjectionFieldSplit::Title, 1, {{*view->find_token_id("alpha"), 1}}});
            ++fields.totals[ProjectionFieldSplit::Title];
        }
        fields.units.emplace(item.first, std::move(row));
    }
    const SelectedBm25Policy title_body{SelectedBm25::Fields, 0, &fields};
    for(auto policy : {SelectedBm25Policy{}, SelectedBm25Policy{SelectedBm25::Plus, 1},
                       SelectedBm25Policy{SelectedBm25::L, 0.5}, title_body,
                       SelectedBm25Policy{SelectedBm25::PlusLogN, 1}}) {
        const auto daat = score_authorized_selected_daat(*view, query, {}, eligible, limits, policy);
        const auto taat = score_authorized_selected_taat(*view, query, {}, eligible, limits, policy);
        require_same_window(taat, daat.response);
        if(!policy.fields) {
            const PersistentLexicalCandidateOptions rank{
                scored, 7, query.size(), PersistentLexicalScoring::Bm25, {}};
            for(auto walk : {SelectedWalk::Linear, SelectedWalk::Heap, SelectedWalk::Dense,
                             SelectedWalk::ReferenceDaat, SelectedWalk::ReferenceTaat}) {
                ProductBm25Execution execution{walk, policy};
                const auto actual = score_authorized_selected_reference_terms(
                    index, read, publication, payload_cap, query, rank, eligible,
                    {256, visited, 18}, &execution);
                require_same_window(taat, actual);
                require(execution.visits == visited, "selected policy lost repeated or denied visits");
            }
        }
        for(auto walk : {SelectedWalk::Linear, SelectedWalk::Heap, SelectedWalk::Dense}) {
            const auto checked = score_prepared_selected(*view, query, {}, eligible, limits, policy, walk);
            require_same_window(taat, checked.response);
            require(checked.response.examined_postings == visited && checked.scored_units == scored &&
                    checked.distinct_terms == 4 && checked.physical_postings == 18 &&
                    checked.response.candidates.capacity() <= scored, "prepared work or capacity");
            for(const auto& cap : {SelectedDaatScoringLimits{query.size(), 7, visited - 1, scored, scored},
                                    SelectedDaatScoringLimits{query.size(), 7, visited, scored - 1, scored},
                                    SelectedDaatScoringLimits{query.size(), 7, visited, scored, scored - 1}}) {
                const auto refused = score_prepared_selected(*view, query, {}, eligible, cap, policy, walk);
                require(refused.response.completeness == Completeness::Truncated &&
                        refused.response.candidates.empty(), "prepared walker bypassed a work limit");
            }
        }
        require(taat.candidates.size() == scored && taat.examined_postings == visited,
                "BM25 variant changed positive support or work");
        if(policy.formula != SelectedBm25::Fields) {
            require(taat.candidates[0].identity.knowledge_unit_id == KnowledgeUnitId{7} &&
                        taat.candidates[1].identity.knowledge_unit_id == title_id,
                    "variant changed tie order");
        }
    }
    const auto alpha_terms = tokenizer.tokenize("alpha").tokens;
    // Nine docs, 7 containing alpha. Title is empty in eight (including
    // unit 7). The one nonempty title takes a token from the 33 total.
    for(float b : {0.0F, 0.75F, 1.0F}) {
        const Bm25Options params{1.5F, b};
        const auto weighted = score_authorized_selected_daat(*view, alpha_terms, params, eligible, limits, title_body);
        require_same_window(score_authorized_selected_taat(*view, alpha_terms, params, eligible, limits, title_body),
                            weighted.response);
        const auto compare = [&](KnowledgeUnitId id, double normalized) {
            const double idf = std::log1p(2.5 / 7.5);
            const double expected = idf * 2.5 * normalized / (1.5 + normalized);
            const auto& hits = weighted.response.candidates;
            const auto row = std::find_if(hits.begin(), hits.end(), [&](const auto& item) {
                return item.identity.knowledge_unit_id == id;
            });
            require(row != hits.end() && std::abs(row->identity.score - expected) < 1e-6,
                    "field TF, normalization or saturation changed");
        };
        compare(title_id, 2.0 / (1.0 - b + b * 9.0) + 1.0 / (1.0 - b + b * 27.0 / 32.0));
        compare(KnowledgeUnitId{7}, 2.0 / (1.0 - b + b * 36.0 / 32.0));
    }
    // The role is an explicit partition of the same four-token input; an
    // extra tag is not permission to insert an extra posting. The optional
    // structured recipe identifies exactly the given tag occurrence.
    using Split = ProjectionFieldSplit;
    const auto alpha = view->find_token_id("alpha").value();
    const Bm25Options role_params{1.2F, .75F};
    const auto value_for = [&](const SelectedBm25Policy& policy) {
        const auto granted = score_authorized_selected_daat(*view, alpha_terms, role_params, eligible, limits, policy);
        require_same_window(score_authorized_selected_taat(*view, alpha_terms, role_params, eligible, limits, policy),
                            granted.response);
        for(auto walk : {SelectedWalk::Linear, SelectedWalk::Heap, SelectedWalk::Dense})
            require_same_window(granted.response,
                score_prepared_selected(*view, alpha_terms, role_params, eligible, limits, policy, walk).response);
        for(const auto& hit : granted.response.candidates)
            if(hit.identity.knowledge_unit_id == title_id) return hit.identity.score;
        throw std::runtime_error("valid role missing");
    };
    for(auto role : {Split::Title, Split::Heading, Split::Code, Split::Symbol,
                     Split::Tag, Split::Structured, Split::Body}) {
        auto qualified = fields;
        auto& row = qualified.units.at(title_id);
        qualified.totals.fill(0);
        row.parts.clear();
        SearchProjection source;
        source.unit_id = title_id;
        source.scope_id = scope;
        source.version = row.version;
        source.body = "alpha beta gamma";
        if(role == Split::Title) source.title = "alpha";
        if(role == Split::Heading) source.heading = "alpha";
        if(role == Split::Code) source.code = "alpha";
        if(role == Split::Symbol) source.symbols = {"alpha"};
        if(role == Split::Tag || role == Split::Structured) source.tags = {"alpha"};
        if(role == Split::Body) source.body += " alpha";
        if(role == Split::Structured) qualified.structured_recipe = "test.author-tag@1";
        require(is_valid_search_projection(source) && source.scope_id == qualified.descriptor.scope_id &&
                source.kind == qualified.descriptor.projection_kind, "projection identity");
        std::vector<std::string> tokens;
        const auto add = [&](Split::Role r, const std::string& text) {
            Split::Part part{r, 0, {}};
            for(const auto& item : tokenizer.tokenize(text).tokens) {
                ++part.length;
                ++part.frequencies[view->find_token_id(item.text).value()];
                tokens.push_back(item.text);
            }
            if(r != Split::Body && part.length) {
                qualified.totals[r] += part.length;
                row.parts.push_back(std::move(part));
            }
        };
        add(Split::Title, source.title);
        add(Split::Heading, source.heading);
        add(Split::Code, source.code);
        for(const auto& s : source.symbols) add(Split::Symbol, s);
        for(const auto& s : source.tags)
            add(qualified.structured_recipe.empty() ? Split::Tag : Split::Structured, s);
        add(Split::Body, source.body);
        std::sort(tokens.begin(), tokens.end());
        require(tokens == tie, "field split changed indexed TF");
        const SelectedBm25Policy bound{SelectedBm25::Fields, 0, &qualified, qualified.structured_recipe};
        const double weight[] = {2, 1.5, 1.25, 1.75, 1.125, 1.375, 1};
        const double f = role == Split::Body
            ? 2 / (.25 + .75 * 36 / 33.)
            : weight[role] / 7. + 1 / (.25 + .75 * 27 / 32.);
        const auto expected = std::log1p(2.5 / 7.5) * 2.2 * f / (1.2 + f);
        require(std::abs(value_for(bound) - expected) < 1e-6, "role score differs");
        const auto reject = [&](SelectedBm25Policy policy) {
            const auto response = score_prepared_selected(*view, query, role_params, eligible,
                                                          limits, policy, SelectedWalk::Linear).response;
            require(response.completeness == Completeness::InconsistentSnapshot &&
                    response.candidates.empty(), "invalid role evidence admitted");
        };
        if(role == Split::Structured)
            reject({SelectedBm25::Fields, 0, &qualified, "test.recipient-tag@1"});
        ++qualified.units.at(denied).version.projection_revision;
        reject(bound);
        --qualified.units.at(denied).version.projection_revision;
        auto diverted = qualified.units.extract(denied);
        diverted.key() = KnowledgeUnitId{777};
        qualified.units.insert(std::move(diverted));
        reject(bound); // Same count and aggregate TF, different retained revision.
        auto restored = qualified.units.extract(KnowledgeUnitId{777});
        restored.key() = denied;
        qualified.units.insert(std::move(restored));
        if(role != Split::Body) {
            ++qualified.totals[role];
            row.parts.push_back({role, 1, {{alpha, 1}}});
            reject(bound);
            row.parts.pop_back();
            ++row.parts.front().length;
            ++row.parts.front().frequencies[alpha];
            ++qualified.totals[role];
            ++row.parts.front().length;
            ++row.parts.front().frequencies[alpha];
            reject(bound); // Local length is three; global TF is only two.
        }
    }

    auto& title = fields.units.at(title_id);
    const auto bad_split = [&] {
        const auto actual = score_authorized_selected_daat(*view, query, {}, eligible, limits, title_body);
        const auto term = score_authorized_selected_taat(*view, query, {}, eligible, limits, title_body);
        require(actual.response.completeness == Completeness::InconsistentSnapshot &&
                    actual.response.candidates.empty() && term.completeness == Completeness::InconsistentSnapshot &&
                    term.candidates.empty(), "invalid title binding returned hits");
    };
    for(auto invalid : {SelectedBm25Policy{SelectedBm25::Plus, -1},
                        SelectedBm25Policy{SelectedBm25::L, std::numeric_limits<double>::quiet_NaN()},
                        SelectedBm25Policy{SelectedBm25::Plus, std::numeric_limits<double>::infinity()},
                        SelectedBm25Policy{SelectedBm25::Classic, 1},
                        SelectedBm25Policy{SelectedBm25::Plus, 1, &fields},
                        SelectedBm25Policy{SelectedBm25::Fields, 0, nullptr}}) {
        for(bool daat : {false, true}) {
            bool rejected = false;
            try {
                if(daat) (void)score_authorized_selected_daat(*view, query, {}, eligible, limits, invalid);
                else (void)score_authorized_selected_taat(*view, query, {}, eligible, limits, invalid);
            } catch(const std::invalid_argument&) {
                rejected = true;
            }
            require(rejected, "invalid field or delta policy accepted");
        }
    }
    auto overflow = SelectedBm25Policy{SelectedBm25::Plus, std::numeric_limits<double>::max()};
    const auto extreme = score_authorized_selected_daat(*view, query, {}, eligible, limits, overflow);
    require(extreme.response.completeness == Completeness::InconsistentSnapshot &&
            extreme.response.candidates.empty(), "non-finite gain returned hits");
    // Individual contributions fit in a float, their sum does not.
    const auto repeated = tokenizer.tokenize("alpha alpha alpha alpha alpha alpha alpha alpha").tokens;
    const SelectedBm25Policy huge{SelectedBm25::Plus, std::numeric_limits<float>::max()};
    const auto doc = score_authorized_selected_daat(*view, repeated, {}, eligible,
                                                   {8, 7, 56, scored, scored}, huge);
    const auto term = score_authorized_selected_taat(*view, repeated, {}, eligible,
                                                    {8, 7, 56, scored, scored}, huge);
    require(doc.response.completeness == Completeness::InconsistentSnapshot &&
                term.completeness == Completeness::InconsistentSnapshot &&
                term.candidates.empty() && doc.response.candidates.empty(), "overflow returned hits");
    fields.totals[ProjectionFieldSplit::Title] = 0;
    bad_split();
    fields.totals[ProjectionFieldSplit::Title] = 2;
    bad_split();
    fields.sequence = LexicalPublicationSequence{fields.sequence.value()+1};
    fields.totals[ProjectionFieldSplit::Title] = 1;
    bad_split();
    fields.sequence = view->frontier.publication_sequence;
    fields.descriptor.scope_id = ScopeId{"other"};
    bad_split();
    fields.descriptor = view->frontier.index_descriptor.ref;
    title.parts.at(0).frequencies.begin()->second = 0;
    bad_split();
    title.parts.at(0).frequencies.begin()->second = 1;
    title.parts.at(0).frequencies.emplace(*view->find_token_id("beta"), 1);
    bad_split(); // Each count fits separately, but not their sum.
    title.parts.at(0).frequencies.erase(*view->find_token_id("beta"));
    title.parts.at(0).frequencies.clear();
    bad_split(); // Removing all title TF must not silently shift TF into body.
    title.parts.at(0).frequencies.emplace(*view->find_token_id("alpha"), 1);
    ++title.version.projection_revision;
    bad_split();
    --title.version.projection_revision;
    ++title.resource_generation;
    bad_split();
    --title.resource_generation;
    title.parts.at(0).frequencies.begin()->second = 3;
    bad_split();
    fields.units.erase(title_id);
    bad_split();

    auto reordered = query;
    std::sort(reordered.begin(), reordered.end(), [](const Token& a, const Token& b) { return a.text < b.text; });
    require(reference(reordered, eligible).candidates.front().identity.score != ranked.front().identity.score,
            "DAAT fixture does not distinguish reordered repeated FP32 contributions");
    const std::set<KnowledgeUnitId> near_tie{KnowledgeUnitId{2}, KnowledgeUnitId{7}};
    const Bm25Options near_options{1.5F, 0x1p-14F};
    const auto near_result = score_authorized_selected_daat(*view, query, near_options, near_tie,
        {query.size(), 7, visited, 2, 2});
    require_same_window(reference(query, near_tie, near_options), near_result.response);
    const auto& near_hits = near_result.response.candidates;
    require(near_hits.size() == 2 && near_hits[0].identity.knowledge_unit_id == KnowledgeUnitId{7} &&
                near_hits[0].identity.score > near_hits[1].identity.score &&
                near_hits[0].identity.score - near_hits[1].identity.score < 1e-4F,
            "DAAT rounded a near-tie into a numeric ID tie");

    const auto only_denied = score_authorized_selected_daat(*view, query, {}, {},
        {query.size(), 7, visited, 0, 0});
    require(only_denied.response.completeness == Completeness::Complete &&
                only_denied.response.candidates.empty() && only_denied.response.examined_postings == visited &&
                only_denied.scored_units == 0 && only_denied.retained_peak == 0,
            "DAAT scored denied units or hid their consumed posting visits");
    auto without_denied_stats = *view;
    require(without_denied_stats.units.erase(denied) == 1, "DAAT fixture lost the denied unit");
    require_same_window(result.response, score_authorized_selected_daat(
        without_denied_stats, query, {}, eligible, limits).response);
    const auto missed = score_authorized_selected_daat(*view, tokenizer.tokenize("retired unknown").tokens,
        {}, eligible, {2, 0, 0, 0, 0});
    require(missed.response.completeness == Completeness::Complete && missed.response.candidates.empty() &&
                missed.response.examined_postings == 0 && missed.scored_units == 0,
            "DAAT consumed a budget on retired or unknown terms");

    const auto check_refusal = [](const SelectedDaatScoringResult& run, Completeness reason) {
        require(run.response.completeness == reason && run.response.candidates.empty() &&
                    !run.response.diagnostic.empty(), "DAAT refusal leaked hits or lost its failure outcome");
    };
    const auto visit_cap = score_authorized_selected_daat(*view, query, {}, eligible,
        {query.size(), 7, visited - 1, scored, scored});
    check_refusal(visit_cap, Completeness::Truncated);
    require(visit_cap.response.examined_postings == visited - 1 && visit_cap.scored_units == scored - 1 &&
                visit_cap.retained_peak == scored - 1, "DAAT visit cap counted a partial unit score");
    const auto score_cap = score_authorized_selected_daat(*view, query, {}, eligible,
        {query.size(), 7, visited, scored - 1, scored});
    check_refusal(score_cap, Completeness::Truncated);
    require(score_cap.scored_units == scored - 1 && score_cap.retained_peak == scored - 1 &&
                score_cap.response.examined_postings < visited, "DAAT scoring cap became a retention cap");
    const auto retain_cap = score_authorized_selected_daat(*view, query, {}, eligible,
        {query.size(), 7, visited, scored, scored - 1});
    const auto term_cap = score_authorized_selected_taat(*view, query, {}, eligible,
        {query.size(), 7, visited, scored, scored - 1});
    const auto no_window = score_authorized_selected_taat(*view, query, {}, eligible,
        {query.size(), 7, visited, scored, 0});
    require(no_window.completeness == Completeness::Truncated && no_window.candidates.capacity() == 0 &&
                no_window.examined_postings == visited, "TAAT allocated a forbidden output window");
    require(term_cap.completeness == Completeness::Truncated && term_cap.candidates.empty() &&
                !term_cap.diagnostic.empty() && term_cap.examined_postings == visited,
            "TAAT retained the excess candidate before refusing");
    check_refusal(retain_cap, Completeness::Truncated);
    require(retain_cap.scored_units == scored && retain_cap.retained_peak == scored - 1 &&
                retain_cap.response.examined_postings == visited, "DAAT retention cap became a top-K or scoring cap");
    check_refusal(score_authorized_selected_daat(*view, query, {}, eligible,
        {query.size(), 6, visited, scored, scored}), Completeness::Truncated);
    check_refusal(score_authorized_selected_daat(*view, query, {}, eligible,
        {query.size() - 1, 7, visited, scored, scored}), Completeness::UnsupportedQuery);

    const auto check_mutation = [&](auto mutate, const auto& permitted) {
        auto broken = *view;
        mutate(broken);
        const auto failure = score_authorized_selected_daat(broken, query, {}, permitted, limits);
        check_refusal(failure, Completeness::InconsistentSnapshot);
        const auto taat = score_authorized_selected_taat(broken, query, {}, permitted, limits);
        require(taat.completeness == Completeness::InconsistentSnapshot && taat.candidates.empty(),
                "TAAT accepted invalid selected postings");
        for(auto walk : {SelectedWalk::Linear, SelectedWalk::Heap, SelectedWalk::Dense}) {
            const auto bad = score_prepared_selected(broken, query, {}, permitted, limits, {}, walk);
            require(bad.response.completeness == Completeness::InconsistentSnapshot &&
                    bad.response.candidates.empty(), "invalid prepared posting accepted");
        }
        return failure;
    };
    const std::set<KnowledgeUnitId> nobody;
    check_mutation([&](auto& broken) { broken.terms.erase(alpha); }, nobody);
    check_mutation([&](auto& broken) { broken.terms.at(alpha).statistics.reset(); }, nobody);
    check_mutation([&](auto& broken) { broken.terms.at(alpha).statistics->token_id = {}; }, nobody);
    check_mutation([&](auto& broken) { broken.terms.at(alpha).postings.front().term_frequency = 0; }, nobody);
    check_mutation([&](auto& broken) { broken.terms.at(alpha).postings.front().unit_id = {}; }, nobody);
    check_mutation([&](auto& broken) { --broken.terms.at(alpha).statistics->document_frequency; }, nobody);
    check_mutation([&](auto& broken) { broken.terms.at(alpha).postings.back().token_id = {}; }, nobody);
    check_mutation([&](auto& broken) {
        auto& rows = broken.terms.at(alpha).postings;
        std::swap(rows[0], rows[1]);
    }, nobody);
    check_mutation([&](auto& broken) {
        auto& rows = broken.terms.at(alpha).postings;
        rows[1] = rows[0];
    }, nobody);
    const auto wrong_binding = check_mutation([&](auto& broken) {
        ++broken.terms.at(alpha).postings.back().projection_version.derivation_generation;
    }, eligible);
    require(wrong_binding.retained_peak > 0, "DAAT binding mutation did not test clearing retained candidates");
}

std::string wire_fields(std::initializer_list<std::string_view> values) {
    std::string bytes;
    for(const auto value : values) {
        bytes += std::to_string(value.size()) + ':';
        bytes.append(value);
    }
    return bytes;
}

std::string replace_wire_anchor(std::string bytes, const std::string& anchor,
                                const std::string& replacement) {
    const auto offset = bytes.find(anchor);
    require(offset != std::string::npos &&
                bytes.find(anchor, offset + 1U) == std::string::npos,
            "flat-v2 mutation fixture lost its unique anchor");
    bytes.replace(offset, anchor.size(), replacement);
    return bytes;
}

void test_selective_materialization(const std::filesystem::path& path) {
    using mdbx_detail::PersistentLexicalReadAccess;
    using mdbx_detail::score_persistent_lexical_window;
    using mdbx_detail::score_selected_persistent_lexical_window;
    using Completeness = PersistentLexicalCandidateCompleteness;

    const ScopeId scope{"s2"};
    StandardTokenizer tokenizer;
    PersistentLexicalCandidateOptions bm25;
    bm25.scoring = PersistentLexicalScoring::Bm25;
    auto config = options(path, nullptr, scope);
    config.table_prefix = "selective_read_test";
    const auto compare = [&](MdbxPersistentLexicalIndex& source,
                             const std::shared_ptr<MdbxStorageContext>& context,
                             const char* text, const PersistentLexicalCandidateOptions& policy) {
        const RetrievalQuery query{text, std::nullopt, 1, {}};
        auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto full = PersistentLexicalReadAccess::capture(source, read);
        const auto b0 = score_persistent_lexical_window(full, query, tokenizer, policy);
        const auto b1 = score_selected_persistent_lexical_window(source, read, query, tokenizer, policy);
        require_same_window(b0, b1);
        return b1;
    };
    const auto check_retired = [&](MdbxPersistentLexicalIndex& source,
                                  const std::shared_ptr<MdbxStorageContext>& context) {
        const auto retired = compare(source, context, "rare", bm25);
        require(retired.completeness == Completeness::Complete && retired.diagnostic.empty() &&
                    retired.candidates.empty() && retired.examined_postings == 0,
                "known retired term was not a complete empty window in both arms");
        const auto live = compare(source, context, "common", bm25);
        require(live.completeness == Completeness::Complete && !live.candidates.empty(),
                "mixed-query retirement control lost its active term");
        require_same_window(live, compare(source, context, "rare common", bm25));
    };

    {
        const auto context = MdbxStorageContext::open(path.string());
        config.context = context;
        MdbxPersistentLexicalIndex index{config};
        // Insertion order differs from posting order. Units 10 and 30 tie;
        // unit 40 contributes to N and average length but never matches rare.
        std::map<KnowledgeUnitId, FlatLexicalUnitInput> publication;
        for(const auto& row : {
            unit(scope, 30, 1, "doc-thirty", {"common", "rare", "common", "rare"}),
            unit(scope, 10, 1, "doc-ten", {"common", "rare", "common", "rare"}),
            unit(scope, 20, 1, "doc-twenty", {"common", "background", "common", "background"}),
            unit(scope, 40, 1, "doc-forty", {"background", "other", "background", "other", "background"})
        }) {
            publication.emplace(row.unit_id, row);
            index.upsert(row);
        }

        const auto rare = compare(index, context, "rare", bm25);
        // Independent formula: N=4, DF=2, TF=2, length=4, total length=17.
        const double expected = std::log(2.0) * 5.0 / (2.0 + 1.5 * (0.25 + 0.75 * 4.0 / (17.0 / 4.0)));
        require(rare.completeness == Completeness::Complete && rare.examined_postings == 2 &&
                    rare.candidates.size() == 2 &&
                    rare.candidates[0].identity.knowledge_unit_id == KnowledgeUnitId{10} &&
                    rare.candidates[1].identity.knowledge_unit_id == KnowledgeUnitId{30} &&
                    rare.candidates[0].identity.score == rare.candidates[1].identity.score &&
                    std::fabs(rare.candidates[0].identity.score - expected) < 1e-6,
                "selective rare BM25 window omitted population statistics or tie order");
        for(const auto& policy : {PersistentLexicalCandidateOptions{}, bm25}) {
            for(const auto* query : {"common", "common rare", "common rare common", "missing"}) {
                (void)compare(index, context, query, policy);
            }
        }
        const auto repeated_tf = compare(index, context, "common rare common", {});
        require(repeated_tf.examined_postings == 8 && repeated_tf.candidates.size() == 3 &&
                    repeated_tf.candidates[0].identity.score == 6.0F &&
                    repeated_tf.candidates[1].identity.score == 6.0F &&
                    repeated_tf.candidates[2].identity.score == 4.0F,
                "selective TF did not retain repeated query contributions");
        auto capped = bm25;
        capped.max_query_terms = 1;
        const auto term_cap = compare(index, context, "common rare", capped);
        require(term_cap.completeness == Completeness::UnsupportedQuery &&
                    term_cap.examined_postings == 0 && term_cap.candidates.empty(),
                "selective term cap did not stop the query before scoring");
        capped = bm25;
        capped.max_postings_per_term = 1;
        const auto posting_cap = compare(index, context, "common", capped);
        require(posting_cap.completeness == Completeness::Truncated &&
                    posting_cap.examined_postings == 1 && posting_cap.candidates.size() == 1 &&
                    posting_cap.candidates.front().identity.knowledge_unit_id == KnowledgeUnitId{10},
                "selective posting cap lost the first ID-ordered posting");
        capped = bm25;
        capped.max_candidates = 1;
        const auto candidate_cap = compare(index, context, "common", capped);
        require(candidate_cap.completeness == Completeness::Truncated &&
                    candidate_cap.examined_postings == 3 && candidate_cap.candidates.size() == 1,
                "selective candidate cap did not retain the full posting visit count");

        // Raw mutations below use the same physical table and preserve the
        // ordinary writer-generated payload as the healthy control.
        mdbxc::KeyValueTable<std::string, std::string> raw{
            context->connection(), "selective_read_test_lexical_posting_segments"};
        const std::string key{"flat-v2\x1f" "7332\x1f" "1"};
        const auto original = raw.find(key).value();
        const auto inspect_rare = [&](std::size_t raw_rows, std::uint64_t raw_tokens,
                                      std::size_t payload_bytes) {
            auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            const auto view = PersistentLexicalReadAccess::capture_selected(
                index, read, tokenizer.tokenize("rare").tokens);
            const auto id = view.find_token_id("rare").value();
            const auto* stats = view.find_token_stats(id);
            require(view.size() == 4 && view.collection_stats().unit_count == 4 &&
                        view.collection_stats().total_token_count == 17 &&
                        stats && stats->document_frequency == 2 && stats->collection_frequency == 4 &&
                        view.posting_count(id) == 2 && !view.find_token_id("common") &&
                        !view.find_unit_stats(KnowledgeUnitId{40}) &&
                        view.work.decoded_rows == raw_rows && view.work.decoded_tokens == raw_tokens &&
                        view.work.payload_bytes == payload_bytes && view.work.postings_constructed == 2,
                    "selective view omitted decoded work or materialized off-query postings");
        };
        inspect_rare(4, 17, original.size());
        const auto strict_accepts = [&] {
            auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            return PersistentLexicalReadAccess::capture_matching_selected_publication(
                index, read, publication, tokenizer.tokenize("rare").tokens, 16384).has_value();
        };
        require(strict_accepts(), "strict B1 refused one row per canonical unit");

        const auto off_query_row = [](std::string_view revision,
                                      std::initializer_list<std::string_view> tokens) {
            auto bytes = wire_fields({"s2", "40", "1", "doc-forty", revision, revision,
                revision, revision, "1", "m0.original.primary_text.v1",
                std::to_string(tokens.size())});
            for(const auto token : tokens) bytes += wire_fields({token});
            return bytes;
        };
        const auto tail = off_query_row("1", {"background", "other", "background", "other", "background"});
        const auto with_duplicate = replace_wire_anchor(original,
            wire_fields({"4", "s2", "30", "1", "doc-thirty"}),
            wire_fields({"5", "s2", "30", "1", "doc-thirty"}));
        const auto identical = with_duplicate + tail;
        raw.insert_or_assign(key, identical);
        inspect_rare(5, 22, identical.size());
        require_same_window(rare, compare(index, context, "rare", bm25));
        require(!strict_accepts(), "strict B1 accepted a repeated canonical publication");

        const auto rejected_by_both = [&](const std::string& bytes, const char* message) {
            raw.insert_or_assign(key, bytes);
            auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            const auto rejection = [](auto&& capture) -> std::string {
                try { capture(); }
                catch(const std::invalid_argument& error) { return error.what(); }
                catch(const std::runtime_error& error) { return error.what(); }
                return {};
            };
            const auto full_error = rejection([&] { (void)PersistentLexicalReadAccess::capture(index, read); });
            require(!full_error.empty(),
                    "flat-v2 mutation was not rejected by the full replay control");
            const RetrievalQuery query{"rare", std::nullopt, 1, {}};
            const auto selected_error = rejection([&] {
                (void)score_selected_persistent_lexical_window(index, read, query, tokenizer, bm25);
            });
            require(!selected_error.empty(), message);
            require(selected_error == full_error, "flat-v2 paths disagreed on malformed replay input");
        };
        rejected_by_both(with_duplicate + off_query_row("1",
            {"other", "background", "background", "other", "background"}),
            "selective view admitted a same-identity off-query duplicate with reordered tokens");
        rejected_by_both(with_duplicate + off_query_row("2",
            {"background", "other", "background", "other", "background"}),
            "selective view admitted a newer off-query replacement without expected state");
        rejected_by_both(replace_wire_anchor(original, tail, off_query_row("0", {"background"})),
            "selective view admitted a malformed off-query row identity");
        rejected_by_both(replace_wire_anchor(original, tail, off_query_row("1", {"absent-from-dictionary"})),
            "selective view admitted an off-query token absent from the dictionary");
        rejected_by_both(original + "tail", "selective view ignored malformed trailing bytes");

        const auto dictionary = wire_fields({"4", "background", "3", "common", "1", "other", "4", "rare", "2", "5"});
        rejected_by_both(replace_wire_anchor(original, dictionary,
            wire_fields({"4", "common", "1", "background", "3", "other", "4", "rare", "2", "5"})),
            "selective view admitted an out-of-order dictionary");
        rejected_by_both(replace_wire_anchor(original, dictionary,
            wire_fields({"4", "background", "3", "common", "3", "other", "4", "rare", "2", "5"})),
            "selective view admitted a non-bijective dictionary");
        rejected_by_both(replace_wire_anchor(original, dictionary,
            wire_fields({"4", "background", "3", "common", "1", "other", "4", "rare", "2", "4"})),
            "selective view admitted a dictionary ID beyond its allocator high-water mark");

        raw.insert_or_assign(key, original);
        const auto snapshot = index.active_snapshot();
        const auto generation = std::to_string(snapshot.statistics_generation);
        const auto sequence = std::to_string(index.publication_sequence().value());
        const auto layout = std::to_string(snapshot.posting_layout_version);
        const auto& epoch_bytes = snapshot.statistics_epoch.bytes();
        const std::string epoch{reinterpret_cast<const char*>(epoch_bytes.data()), epoch_bytes.size()};
        const auto header = wire_fields({epoch, generation, layout, sequence}) + dictionary;
        const auto maximum = std::numeric_limits<std::uint64_t>::max();
        const auto maximum_text = std::to_string(maximum);
        raw.insert_or_assign(key, replace_wire_anchor(original, header,
            wire_fields({epoch, maximum_text, layout, maximum_text}) + dictionary));
        const auto exhausted = compare(index, context, "rare", bm25);
        require(exhausted.frontier.active_snapshot.statistics_generation == maximum &&
                    exhausted.frontier.publication_sequence.value() == maximum &&
                    exhausted.candidates.size() == 2,
                "selective view treated a read of an exhausted generation as an increment");
        rejected_by_both(replace_wire_anchor(original, header,
            wire_fields({epoch, "18446744073709551616", layout, sequence}) + dictionary),
            "selective view admitted a uint64 generation overflow");
        rejected_by_both(replace_wire_anchor(original, header,
            wire_fields({epoch, generation, "2", sequence}) + dictionary),
            "selective view admitted an unsupported posting layout");
        auto wrong_epoch = epoch;
        wrong_epoch.front() ^= 1;
        rejected_by_both(replace_wire_anchor(original, header,
            wire_fields({wrong_epoch, generation, layout, sequence}) + dictionary),
            "selective view admitted a mismatched statistics epoch");

        // Unsupported requests must not try to decode even a corrupt value.
        {
            auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            const RetrievalQuery filtered{"rare", std::nullopt, 1, {{"tag", "restricted"}}};
            mdbx_detail::SelectiveLexicalReadWork work{};
            const auto unsupported = score_selected_persistent_lexical_window(
                index, read, filtered, tokenizer, bm25, &work);
            require(unsupported.completeness == Completeness::UnsupportedQuery &&
                        unsupported.candidates.empty() && work.payload_bytes == 0,
                    "selective preflight attempted to decode an unsupported query");
        }
        raw.insert_or_assign(key, original);
        {
            auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            const auto full = PersistentLexicalReadAccess::capture(index, read);
            const auto id = full.index.find_token_id("rare").value();
            const RetrievalQuery query{"common rare", std::nullopt, 1, {}};
            for(const auto fault : {FlatLexicalStatisticsFaultPoint::RemoveTokenStatistics,
                                    FlatLexicalStatisticsFaultPoint::DocumentFrequencyTooLow,
                                    FlatLexicalStatisticsFaultPoint::DocumentFrequencyTooHigh}) {
                index.set_statistics_fault_for_testing(id, fault);
                const auto corrupted = PersistentLexicalReadAccess::capture(index, read);
                const auto b0 = score_persistent_lexical_window(corrupted, query, tokenizer, bm25);
                index.set_statistics_fault_for_testing(id, fault);
                const auto b1 = score_selected_persistent_lexical_window(index, read, query, tokenizer, bm25);
                require_same_window(b0, b1);
                require(b1.completeness == Completeness::InconsistentSnapshot && b1.candidates.empty() &&
                            b1.examined_postings == 3,
                        "selective view did not fail closed on active term statistics");
            }
        }

        index.upsert(unit(scope, 30, 2, "doc-thirty", {"updated", "common"}),
            FlatLexicalExpectedState{KnowledgeUnitId{30}, 1, 1,
                ProjectionVersionRef{1, 1, 1, "m0.original.primary_text.v1"}});
        const auto updated = compare(index, context, "updated", bm25);
        require(updated.candidates.size() == 1 &&
                    updated.candidates.front().identity.unit_revision == 2,
                "selective view lost a replacement revision");
        require(index.erase(KnowledgeUnitId{10}), "selective fixture erase failed");
        check_retired(index, context);
        config.context.reset();
    }
    {
        const auto context = MdbxStorageContext::open(path.string());
        config.context = context;
        MdbxPersistentLexicalIndex index{config};
        const auto reopened = compare(index, context, "updated", bm25);
        require(reopened.candidates.size() == 1 &&
                    reopened.candidates.front().identity.unit_revision == 2,
                "selective view lost a replacement after reopen");
        check_retired(index, context);
        auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto retired = PersistentLexicalReadAccess::capture_selected(
            index, read, tokenizer.tokenize("rare").tokens);
        const auto id = retired.find_token_id("rare").value();
        require(!retired.find_token_stats(id) && retired.posting_count(id) == 0,
                "selective view lost the standalone retired dictionary state");
        config.context.reset();
    }
    {
        const auto context = MdbxStorageContext::open(path.string());
        config.context = context;
        config.table_prefix = "selective_read_growing_test";
        MdbxPersistentLexicalIndex index{config};
        const auto append = [&](const std::size_t first, const std::size_t last) {
            for(auto id = first; id <= last; ++id) {
                const auto token = std::string{"token"} + static_cast<char>('a' + id - 1);
                index.upsert(unit(scope, id, 1, "growing-resource", {"anchor", token, token}));
            }
        };
        append(1, 8);
        const auto before = compare(index, context, "tokenp", bm25);
        require(before.completeness == Completeness::Complete && before.candidates.empty(),
                "not-yet-added term in growing vocabulary produced a hit");
        append(9, 16);
        const auto grown = compare(index, context, "anchor tokenp", bm25);
        require(grown.completeness == Completeness::Complete && grown.candidates.size() == 16 &&
                    grown.candidates.front().identity.knowledge_unit_id == KnowledgeUnitId{16},
                "growing vocabulary changed the matched scorer result");
        auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto view = PersistentLexicalReadAccess::capture_selected(
            index, read, tokenizer.tokenize("tokenp").tokens);
        const auto* stats = view.find_token_stats(view.find_token_id("tokenp").value());
        require(view.size() == 16 && view.collection_stats().total_token_count == 48 &&
                    view.work.postings_constructed == 1 && stats &&
                    stats->document_frequency == 1 && stats->collection_frequency == 2,
                "selective growing vocabulary lost whole-population or requested DF/CF");
    }
}

} // namespace

int main() {
    std::filesystem::path foreign_path;
    try {
        {
            TestMdbxWorkspace workspace;
            foreign_path = workspace.foreign_path();
            {
                std::ofstream foreign(foreign_path, std::ios::binary);
                foreign << "foreign-sentinel-v1";
            }
            const auto path = workspace.database_path();
            test_bm25_window(path);
            test_operation_owned_read(path);
            test_selective_materialization(path);
            test_authorized_daat_window(path);
            const ScopeId scope{"candidate-scope"};
            {
                auto context = MdbxStorageContext::open(path.string());
                MdbxPersistentLexicalIndex index{options(path, context, scope)};
            index.upsert(unit(scope, 1, 1, "resource-a", {"alpha", "shared"}));
            index.upsert(unit(scope, 2, 1, "resource-b", {"beta", "shared", "shared"}));
            StandardTokenizer tokenizer;
            MdbxPersistentLexicalCandidateAdapter adapter{
                index, tokenizer, PersistentLexicalCandidateOptions{8, 8, 4}};

            // The dependency-free flat index is the rebuild-per-query logical
            // control. Compare candidate membership only: this adapter uses a
            // bounded TF ranking and does not claim exact BM25 score parity.
            FlatLexicalIndex baseline{descriptor(scope)};
            baseline.upsert(unit(scope, 1, 1, "resource-a", {"alpha", "shared"}));
            baseline.upsert(unit(scope, 2, 1, "resource-b", {"beta", "shared", "shared"}));

            RetrievalQuery query;
            query.text = "shared";
            query.limit = 8;
            const auto initial = adapter.generate(query);
            require(initial.completeness == PersistentLexicalCandidateCompleteness::Complete,
                    "initial candidate window was not complete");
            require(initial.candidates.size() == 2 &&
                        initial.candidates.front().identity.knowledge_unit_id.value() == 2,
                    "persistent candidate ranking did not use term frequency");
            require(initial.candidates.front().scope_id == scope &&
                        initial.candidates.front().resource_generation == 1,
                    "candidate provenance was not typed");
            const auto baseline_token = baseline.find_token_id("shared");
            require(baseline_token.has_value(), "baseline did not index shared token");
            const auto baseline_postings = baseline.postings(*baseline_token);
            std::vector<KnowledgeUnitId> baseline_ids;
            for(const auto& posting : baseline_postings) baseline_ids.push_back(posting.unit_id);
            std::vector<KnowledgeUnitId> persistent_ids;
            for(const auto& candidate : initial.candidates) {
                persistent_ids.push_back(candidate.identity.knowledge_unit_id);
            }
            std::sort(baseline_ids.begin(), baseline_ids.end());
            std::sort(persistent_ids.begin(), persistent_ids.end());
            require(baseline_ids == persistent_ids,
                    "persistent candidates changed baseline membership");

            TestUnits units;
            TestProjections projections;
            TestManifests manifests;
            const auto admitted_first = admitted_unit(
                scope, KnowledgeUnitId{1}, ResourceId{"resource-a"},
                "alpha shared evidence");
            const auto admitted_second = admitted_unit(
                scope, KnowledgeUnitId{2}, ResourceId{"resource-b"},
                "beta shared evidence");
            units.upsert(admitted_first);
            units.upsert(admitted_second);
            projections.put(make_original_projection(
                admitted_first, admitted_first.revision));
            projections.put(make_original_projection(
                admitted_second, admitted_second.revision));
            manifests.upsert_manifest(admitted_manifest(
                ResourceId{"resource-a"}, admitted_first.id));
            manifests.upsert_manifest(admitted_manifest(
                ResourceId{"resource-b"}, admitted_second.id));
            const auto current = admit_persistent_lexical_candidates(
                scope, initial, units, projections, manifests, tokenizer);
            require(current.completeness == RevisionBoundCompleteness::Complete &&
                        current.admitted_count == 2,
                    "current persistent candidates were not admitted");
            for(const auto& result : current.results) {
                require(result.freshness == RevisionBoundFreshness::Current &&
                            result.materialization == RevisionBoundMaterialization::SummaryOnly &&
                            !result.text.empty(),
                        "current admission must retain canonical text");
            }
            MdbxPersistentLexicalCandidateAdapter posting_bounded{
                index, tokenizer, PersistentLexicalCandidateOptions{8, 1, 4}};
            const auto posting_truncated = posting_bounded.generate(query);
            require(posting_truncated.completeness ==
                        PersistentLexicalCandidateCompleteness::Truncated,
                    "posting budget did not report truncation");
            require(baseline.postings_prefix(*baseline_token, 1).size() == 1,
                    "bounded posting prefix did not cap physical consumption");
            require(is_consistent_flat_lexical_posting_count(2, 2) &&
                        !is_consistent_flat_lexical_posting_count(2, 1) &&
                        !is_consistent_flat_lexical_posting_count(1, 2),
                    "posting/statistics consistency seam accepted a mismatch");
            require(
                persistent_lexical_candidate_detail::classify_posting_window(3, 2, false) ==
                    PersistentLexicalCandidateCompleteness::InconsistentSnapshot &&
                persistent_lexical_candidate_detail::classify_posting_window(3, 3, true) ==
                    PersistentLexicalCandidateCompleteness::Truncated &&
                persistent_lexical_candidate_detail::classify_posting_window(3, 3, false) ==
                    PersistentLexicalCandidateCompleteness::Complete,
                "posting-window completeness classification is unsound");

            const auto shared_persistent_token = index.read_snapshot().index
                .find_token_id("shared");
            require(shared_persistent_token.has_value(),
                    "persistent shared token was not materialized");
            const auto physical_shared_postings = index.read_snapshot().index
                .posting_count(*shared_persistent_token);
            require(physical_shared_postings == 2,
                    "persistent physical posting count changed unexpectedly");

            index.set_statistics_fault_for_testing(
                *shared_persistent_token,
                FlatLexicalStatisticsFaultPoint::RemoveTokenStatistics);
            const auto missing_statistics_generated = adapter.generate(query);
            require(missing_statistics_generated.completeness ==
                        PersistentLexicalCandidateCompleteness::InconsistentSnapshot &&
                        missing_statistics_generated.candidates.empty(),
                    "generate accepted a token with missing statistics");

            index.set_statistics_fault_for_testing(
                *shared_persistent_token,
                FlatLexicalStatisticsFaultPoint::DocumentFrequencyTooHigh);
            const auto df_too_high_generated = adapter.generate(query);
            require(df_too_high_generated.completeness ==
                        PersistentLexicalCandidateCompleteness::InconsistentSnapshot &&
                        df_too_high_generated.candidates.empty(),
                    "generate accepted DF greater than physical postings");

            index.set_statistics_fault_for_testing(
                *shared_persistent_token,
                FlatLexicalStatisticsFaultPoint::DocumentFrequencyTooLow);
            const auto df_too_low_generated = adapter.generate(query);
            require(df_too_low_generated.completeness ==
                        PersistentLexicalCandidateCompleteness::InconsistentSnapshot &&
                        df_too_low_generated.candidates.empty(),
                    "generate accepted DF lower than physical postings");
            require(index.read_snapshot().index.posting_count(
                        *shared_persistent_token) == physical_shared_postings,
                    "statistics fault changed physical persistent postings");

            auto forged_scope = initial;
            forged_scope.candidates.front().scope_id = ScopeId{"other-scope"};
            const auto scope_rejected = admit_persistent_lexical_candidates(
                scope, forged_scope, units, projections, manifests, tokenizer);
            require(scope_rejected.stale_count == 1 &&
                        scope_rejected.results.front().text.empty(),
                    "forged candidate scope was not rejected");

            auto forged_projection = initial;
            forged_projection.candidates.front().projection_version.derivation_generation = 9;
            const auto projection_rejected = admit_persistent_lexical_candidates(
                scope, forged_projection, units, projections, manifests, tokenizer);
            require(projection_rejected.stale_count == 1 &&
                        projection_rejected.results.front().text.empty(),
                    "forged projection version was not rejected");

            auto stale_source = initial;
            manifests.upsert_manifest(admitted_manifest(
                ResourceId{"resource-b"}, admitted_second.id, 2));
            const auto stale_rejected = admit_persistent_lexical_candidates(
                scope, stale_source, units, projections, manifests, tokenizer);
            require(stale_rejected.stale_count == 1 &&
                        stale_rejected.results.front().text.empty(),
                    "source-generation drift was not rejected");
            manifests.upsert_manifest(admitted_manifest(
                ResourceId{"resource-b"}, admitted_second.id));

            auto truncated = initial;
            truncated.completeness = PersistentLexicalCandidateCompleteness::Truncated;
            const auto truncated_result = admit_persistent_lexical_candidates(
                scope, truncated, units, projections, manifests, tokenizer);
            require(truncated_result.completeness == RevisionBoundCompleteness::BudgetExceeded,
                    "truncated candidate response was not marked incomplete");
            PersistentLexicalCandidateResponse unsupported;
            unsupported.completeness = PersistentLexicalCandidateCompleteness::UnsupportedQuery;
            unsupported.diagnostic = "metadata filters are unsupported";
            const auto unsupported_result = admit_persistent_lexical_candidates(
                scope, unsupported, units, projections, manifests, tokenizer);
            require(unsupported_result.completeness == RevisionBoundCompleteness::UnsupportedQuery &&
                        !unsupported_result.diagnostic.empty(),
                    "unsupported candidate response lost its diagnostic");

            auto unsupported_with_candidates = initial;
            unsupported_with_candidates.completeness =
                PersistentLexicalCandidateCompleteness::UnsupportedQuery;
            const auto malformed_unsupported = admit_persistent_lexical_candidates(
                scope, unsupported_with_candidates,
                units, projections, manifests, tokenizer);
            require(malformed_unsupported.completeness ==
                        RevisionBoundCompleteness::InconsistentSnapshot &&
                        malformed_unsupported.results.empty(),
                    "unsupported response with candidates was not rejected");

            auto conflicting_observations = initial;
            conflicting_observations.candidates.push_back(
                conflicting_observations.candidates.front());
            conflicting_observations.candidates.back().resource_generation = 2;
            const auto conflict_result = admit_persistent_lexical_candidates(
                scope, conflicting_observations,
                units, projections, manifests, tokenizer);
            require(conflict_result.completeness ==
                        RevisionBoundCompleteness::InconsistentSnapshot &&
                        conflict_result.results.empty(),
                    "conflicting unit observations were not rejected");

            auto duplicate_observations = initial;
            duplicate_observations.candidates.push_back(
                duplicate_observations.candidates.front());
            const auto duplicate_result = admit_persistent_lexical_candidates(
                scope, duplicate_observations,
                units, projections, manifests, tokenizer);
            require(duplicate_result.completeness ==
                        RevisionBoundCompleteness::InconsistentSnapshot &&
                        duplicate_result.results.empty(),
                    "duplicate unit observations were not rejected");

            auto conflicting_revision = initial;
            conflicting_revision.candidates.push_back(
                conflicting_revision.candidates.front());
            conflicting_revision.candidates.back().identity.unit_revision = 99;
            const auto revision_conflict_result = admit_persistent_lexical_candidates(
                scope, conflicting_revision,
                units, projections, manifests, tokenizer);
            require(revision_conflict_result.completeness ==
                        RevisionBoundCompleteness::InconsistentSnapshot &&
                        revision_conflict_result.results.empty(),
                    "conflicting unit revisions were not rejected");

            PersistentLexicalCandidateResponse missing_statistics;
            missing_statistics.completeness =
                PersistentLexicalCandidateCompleteness::InconsistentSnapshot;
            missing_statistics.diagnostic =
                "persistent lexical token is missing collection statistics";
            const auto missing_statistics_result = admit_persistent_lexical_candidates(
                scope, missing_statistics,
                units, projections, manifests, tokenizer);
            require(missing_statistics_result.completeness ==
                        RevisionBoundCompleteness::InconsistentSnapshot &&
                        missing_statistics_result.results.empty(),
                    "missing statistics outcome was not fail-closed");

            PersistentLexicalCandidateResponse df_mismatch;
            df_mismatch.completeness =
                PersistentLexicalCandidateCompleteness::InconsistentSnapshot;
            df_mismatch.diagnostic =
                "persistent lexical posting/statistics counts disagree";
            const auto df_mismatch_result = admit_persistent_lexical_candidates(
                scope, df_mismatch, units, projections, manifests, tokenizer);
            require(df_mismatch_result.completeness ==
                        RevisionBoundCompleteness::InconsistentSnapshot &&
                        df_mismatch_result.results.empty(),
                    "DF/physical mismatch outcome was not fail-closed");

            index.upsert(unit(scope, 1, 2, "resource-a", {"updated"}),
                         FlatLexicalExpectedState{
                             KnowledgeUnitId{1}, 1, 1,
                             ProjectionVersionRef{1, 1, 1,
                                                  "m0.original.primary_text.v1"}
                         });
            query.text = "alpha";
            require(adapter.generate(query).candidates.empty(),
                    "updated unit retained a stale lexical candidate");
            query.text = "updated";
            const auto updated = adapter.generate(query);
            require(updated.candidates.size() == 1 &&
                        updated.candidates.front().identity.unit_revision == 2,
                    "updated candidate did not expose the new revision");

            require(index.erase(KnowledgeUnitId{2}), "candidate erase failed");
            query.text = "shared";
            const auto retired = adapter.generate(query);
            require(retired.completeness == PersistentLexicalCandidateCompleteness::Complete &&
                        retired.candidates.empty() && retired.examined_postings == 0,
                    "retired term was not a complete empty default TF result");

            MdbxPersistentLexicalCandidateAdapter bounded{
                index, tokenizer, PersistentLexicalCandidateOptions{1, 1, 4}};
            query.text = "updated";
            require(bounded.generate(query).completeness ==
                        PersistentLexicalCandidateCompleteness::Complete,
                    "single-posting candidate was incorrectly truncated");
            }

            {
                auto context = MdbxStorageContext::open(path.string());
                MdbxPersistentLexicalIndex reopened{options(path, context, scope)};
                StandardTokenizer tokenizer;
                MdbxPersistentLexicalCandidateAdapter adapter{reopened, tokenizer};
                RetrievalQuery query;
                query.text = "updated";
                query.limit = 4;
                const auto result = adapter.generate(query);
                require(result.candidates.size() == 1 &&
                            result.candidates.front().identity.unit_revision == 2,
                        "reopen lost the current persistent candidate");
            }
        }
        {
            std::ifstream foreign(foreign_path, std::ios::binary);
            std::string value;
            std::getline(foreign, value);
            require(value == "foreign-sentinel-v1",
                    "exclusive workspace cleanup modified a foreign file");
        }
        std::error_code error;
        std::filesystem::remove(foreign_path, error);
        std::cout << "persistent lexical candidate adapter: PASS\n";
        return 0;
    } catch(const std::exception& error) {
        std::error_code cleanup_error;
        if(!foreign_path.empty()) std::filesystem::remove(foreign_path, cleanup_error);
        std::cerr << "persistent lexical candidate adapter: " << error.what() << '\n';
        return 1;
    }
}

#else
int main() { return 0; }
#endif
