#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxArtifactCatalog.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxExactIndexGenerationStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxPersistentLexicalCandidateAdapter.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxProjectionStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxRawMarkdownProductIngestion.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceArtifactBindingStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceManifestStorage.hpp>
#include <agent_memory/lexical/StandardTokenizer.hpp>

#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace agent_memory;

const ScopeId scope{"frontier-scope"};
const char* prefix = "real_frontier";
const char* schema = "agent_memory.m0_resource_importer.raw_chunks_original@real_frontier";
constexpr std::size_t max_sources = 8;
constexpr std::size_t max_source_bytes = 4096;

void require(bool ok, const std::string& message) {
    if(!ok) throw std::runtime_error(message);
}

bool same_version(const ProjectionVersionRef& a, const ProjectionVersionRef& b) {
    return std::tie(a.unit_revision_at_build, a.projection_revision,
                    a.derivation_generation, a.derivation_fingerprint) ==
           std::tie(b.unit_revision_at_build, b.projection_revision,
                    b.derivation_generation, b.derivation_fingerprint);
}

struct DocumentFixture {
    ResourceId resource;
    std::string markdown;
    std::size_t alpha_count;
    std::size_t token_count;
};

const DocumentFixture high{ResourceId{"fixture:high"}, "# High\n\nalpha alpha alpha alpha.\n", 4, 5};
const DocumentFixture low{ResourceId{"fixture:low"}, "# Low\n\nalpha beta gamma delta.\n", 1, 5};
const DocumentFixture newcomer{ResourceId{"fixture:new"}, "# New\n\nalpha alpha alpha alpha alpha.\n", 5, 6};

std::string fixture_uri(const ResourceId& resource) {
    return "https://example.test/" + resource.value() + ".md";
}

using Frequencies = std::map<std::string, std::uint32_t>;
struct Canonical {
    KnowledgeUnitId id;
    ResourceRevisionRef source;
    ProjectionVersionRef version;
    Frequencies frequencies;
};

enum class Outcome {
    Complete, Publication, Budget, Hydration, Changed, Unsupported, IncompleteGeneration
};

struct Reply {
    Outcome outcome;
    std::string bytes;
};

class Fixture {
public:
    explicit Fixture(const fs::path& path)
        : cas_path(path / "cas"), context(MdbxStorageContext::open((path / "db").string())),
          units(options<MdbxKnowledgeUnitStoreOptions>()),
          projections(options<MdbxProjectionStoreOptions>()),
          manifests(options<MdbxResourceManifestStorageOptions>()),
          joins(options<MdbxResourceArtifactBindingStoreOptions>()),
          catalog(cas_options<MdbxArtifactCatalogOptions>()),
          ingestion(cas_options<RawMarkdownProductIngestionOptions>()),
          lexical(index_options()), hydrator(hydration_options()) {}

    KnowledgeUnitId ingest(const DocumentFixture& doc, std::int64_t observed_at = 1,
                           bool interrupt_join = false, const ScopeId& import_scope = scope) {
        const ObservedResource input{
            import_scope, doc.resource, fixture_uri(doc.resource),
            doc.markdown, SourceTextOrigin::OriginalText, std::nullopt, 1
        };
        RawMarkdownProductImportResult result;
        if(interrupt_join) {
            auto settings = cas_options<RawMarkdownProductIngestionOptions>();
            settings.before_join_publication_hook_for_testing = [] {
                throw std::runtime_error("controlled stop before typed join");
            };
            MdbxRawMarkdownProductIngestion interrupted(std::move(settings));
            result = interrupted.import(input, observed_at);
            require(result.status == RawMarkdownProductImportStatus::Incomplete &&
                        result.artifact.has_value(), "stop did not reach persisted artifact");
        } else {
            result = ingestion.import(input, observed_at);
            require(result.status == RawMarkdownProductImportStatus::Published,
                    "Raw Markdown import: " + result.diagnostic);
        }
        require(result.resource && result.resource->raw_units.size() == 1, "expected one Raw Chunk");
        return result.resource->raw_units.front();
    }

    void index(KnowledgeUnitId id, bool substitute_term = false) {
        const auto unit = units.find(id);
        require(unit && unit->sources.size() == 1 && unit->sources[0].resource_revision,
                "fixture canonical source missing");
        const auto original = projections.list(scope, id, ProjectionKind::Original);
        require(original.size() == 1, "fixture Original not unique");
        const auto& revision = *unit->sources[0].resource_revision;
        std::vector<std::string> tokens;
        for(const auto& token : tokenizer.tokenize(original.front().body).tokens) tokens.push_back(token.text);
        if(substitute_term) tokens.back() = "substitute";
        lexical.upsert({scope, id, ProjectionKind::Original, revision.resource_id,
                        revision.generation, unit->revision, original.front().version, std::move(tokens)});
    }

    std::uint64_t native_id() const {
        auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto id = mdbx_txn_id(read.handle());
        read.commit();
        require(id != 0, "inactive native read");
        return id;
    }

    Reply query(const std::vector<DocumentFixture>& universe, const std::set<ResourceId>& grants,
                const std::function<void()>& after_private_hydration = {},
                std::size_t posting_budget = max_sources, const std::string& term = "alpha",
                bool drop_last_candidate = false) {
        if(grants.empty() || (term != "alpha" && term != "neverindexed" && term != "substitute"))
            return {Outcome::Unsupported, {}};
        const auto t0 = native_id();
        const auto rows = capture(universe);
        if(!rows || !flat_agrees(*rows)) return stopped(t0, Outcome::Publication);

        PersistentLexicalCandidateOptions settings;
        settings.scoring = PersistentLexicalScoring::Bm25;
        settings.max_candidates = max_sources;
        settings.max_postings_per_term = posting_budget;
        MdbxPersistentLexicalCandidateAdapter adapter(lexical, tokenizer, settings);
        auto window = adapter.generate_window({term, std::nullopt, 1, {}});
        using Completeness = PersistentLexicalCandidateCompleteness;
        if(window.completeness != Completeness::Complete) {
            return stopped(t0, window.completeness == Completeness::Truncated
                ? Outcome::Budget : Outcome::Publication);
        }
        if(drop_last_candidate) {
            require(window.candidates.size() > 1, "mutation requires more than one candidate");
            window.candidates.pop_back();
        }

        // The legacy adapter has already scored the full scope privately.
        // This is a fixed fixture grant, not proof of product pre-score admission.
        auto allowed = window;
        allowed.candidates.clear();
        std::set<KnowledgeUnitId> observed;
        for(const auto& hit : window.candidates) {
            const auto row = std::find_if(rows->begin(), rows->end(), [&](const Canonical& candidate) {
                return candidate.id == hit.identity.knowledge_unit_id;
            });
            if(row == rows->end() || row->frequencies.count(term) == 0 ||
               !observed.insert(hit.identity.knowledge_unit_id).second || hit.scope_id != scope ||
               hit.identity.unit_revision != row->version.unit_revision_at_build ||
               hit.resource_id != row->source.resource_id ||
               hit.resource_generation != row->source.generation ||
               !same_version(hit.projection_version, row->version)) {
                return stopped(t0, Outcome::Publication);
            }
            if(grants.count(hit.resource_id) != 0) allowed.candidates.push_back(hit);
        }
        for(const auto& row : *rows) {
            if(row.frequencies.count(term) != observed.count(row.id))
                return stopped(t0, Outcome::Publication);
        }
        ProjectionAwareLexicalRetrieverOptions admission;
        admission.expected_manifest_schema_id = schema;
        const auto admitted = admit_persistent_lexical_candidates(
            scope, allowed, units, projections, manifests, tokenizer, admission);
        if(admitted.completeness != RevisionBoundCompleteness::Complete ||
           admitted.admitted_count != allowed.candidates.size() ||
           admitted.results.size() != allowed.candidates.size()) return stopped(t0, Outcome::Publication);

        std::set<KnowledgeUnitId> seen;
        std::vector<std::string> verified;
        for(const auto& hit : admitted.results) {
            if(hit.freshness != RevisionBoundFreshness::Current || !hit.source ||
               !hit.source->resource_revision) return stopped(t0, Outcome::Publication);
            if(!seen.insert(hit.knowledge_unit_id).second) continue;
            const auto result = hydrator.hydrate({
                {hit.knowledge_unit_id, hit.unit_revision, hit.projection_kind, hit.score}, scope,
                hit.source->excerpt, hit.source->resource_revision, std::nullopt, max_source_bytes
            });
            if(result.status != AuthoritativeArticleHydrationStatus::Hydrated)
                return stopped(t0, Outcome::Hydration);
            verified.push_back(result.bytes);
        }
        if(after_private_hydration) after_private_hydration();
        if(native_id() != t0) return {Outcome::Changed, {}};
        // K=1 applies only after the private allowed window is verified.
        return {Outcome::Complete, verified.empty() ? std::string{} : std::move(verified.front())};
    }

    Reply query_dot(const std::vector<DocumentFixture>& universe,
                    const MdbxExactIndexGenerationStore& store,
                    const ExactIndexSpaceDescriptor& space,
                    const std::vector<float>& query_vector) {
        const auto t0 = native_id();
        const auto rows = capture(universe);
        if(!rows) return stopped(t0, Outcome::Publication);

        using Identity = std::pair<KnowledgeUnitId, std::uint64_t>;
        std::set<Identity> expected;
        for(const auto& row : *rows)
            expected.emplace(row.id, row.version.unit_revision_at_build);

        const auto snapshot = store.pin(space);
        std::set<Identity> retained;
        for(const auto& input : snapshot.retained_inputs())
            retained.emplace(input.unit_id, input.unit_revision);
        if(retained != expected || retained.size() != snapshot.size())
            return stopped(t0, Outcome::IncompleteGeneration);

        // All exact canonical bindings in this fixture are explicitly allowed.
        // The callback only checks the local set; it does not call a host service.
        const auto hits = store.query(snapshot, scope, query_vector, max_sources,
            [&](const KnowledgeUnitEnvelope& unit) {
                return expected.count({unit.id, unit.revision}) != 0;
            });
        std::string winner_bytes;
        for(const auto& hit : hits) {
            if(expected.erase({hit.unit.id, hit.unit.revision}) != 1)
                return stopped(t0, Outcome::Publication);
            const auto& source = hit.unit.sources.front();
            // Hydration uses revision evidence, not the dot score. Keep the
            // durable double score out of the byte-only result.
            const auto verified = hydrator.hydrate({
                {hit.unit.id, hit.unit.revision, ProjectionKind::Original, 0.0F}, scope,
                source.excerpt, source.resource_revision, std::nullopt, max_source_bytes
            });
            if(verified.status != AuthoritativeArticleHydrationStatus::Hydrated)
                return stopped(t0, Outcome::Hydration);
            if(winner_bytes.empty()) winner_bytes = verified.bytes;
        }
        if(!expected.empty()) return stopped(t0, Outcome::IncompleteGeneration);
        if(native_id() != t0) return {Outcome::Changed, {}};
        return {Outcome::Complete, std::move(winner_bytes)};
    }

    fs::path cas_path;
    std::shared_ptr<MdbxStorageContext> context;
    MdbxKnowledgeUnitStore units;
    MdbxProjectionStore projections;
    MdbxResourceManifestStorage manifests;
    MdbxResourceArtifactBindingStore joins;
    MdbxArtifactCatalog catalog;
    MdbxRawMarkdownProductIngestion ingestion;
    MdbxPersistentLexicalIndex lexical;

private:
    template<typename Options>
    Options options() const {
        Options result;
        result.context = context;
        result.table_prefix = prefix;
        return result;
    }

    template<typename Options>
    Options cas_options() const {
        auto result = options<Options>();
        result.raw_cas_root = cas_path;
        return result;
    }

    MdbxAuthoritativeArticleHydrationOptions hydration_options() const {
        auto result = cas_options<MdbxAuthoritativeArticleHydrationOptions>();
        result.expected_manifest_schema_id = schema;
        result.max_range_bytes = max_source_bytes;
        result.max_verified_cas_bytes = max_source_bytes;
        return result;
    }

    MdbxPersistentLexicalIndexOptions index_options() const {
        auto result = options<MdbxPersistentLexicalIndexOptions>();
        std::array<std::uint8_t, 16> epoch{};
        epoch[0] = 1;
        result.descriptor = {{scope, ProjectionKind::Original, LexicalStatisticsEpoch{epoch}},
                             "original", 1, "standard-v1", "lowercase-v1", {1}};
        result.max_active_units = max_sources;
        result.max_payload_bytes = 64 * 1024;
        result.max_total_tokens = 512;
        result.max_dictionary_entries = 512;
        return result;
    }

    Reply stopped(std::uint64_t t0, Outcome reason) const {
        return {native_id() == t0 ? reason : Outcome::Changed, {}};
    }

    std::optional<std::vector<Canonical>> capture(const std::vector<DocumentFixture>& universe) {
        const auto ids = units.scan_by_scope_and_kind(scope, KnowledgeUnitKind::Chunk);
        if(ids.size() > max_sources || universe.size() > max_sources) return std::nullopt;
        auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        std::vector<Canonical> rows;
        std::set<ResourceId> seen;
        ProjectionAwareLexicalRetrieverOptions admission;
        admission.expected_manifest_schema_id = schema;
        for(const auto& id : ids) {
            const auto unit = units.find_in_transaction(id, read, 64 * 1024);
            if(!unit || unit->scope_id != scope || unit->kind != KnowledgeUnitKind::Chunk)
                return std::nullopt;
            if(unit->lifecycle_state != KnowledgeUnitLifecycleState::Active) continue;
            if(unit->sources.size() != 1 ||
               !unit->sources[0].resource_revision) return std::nullopt;
            const auto& source = unit->sources[0];
            const auto& revision = *source.resource_revision;
            const auto fixture = std::find_if(universe.begin(), universe.end(), [&](const auto& doc) {
                return doc.resource == revision.resource_id;
            });
            if(fixture == universe.end() || !seen.insert(revision.resource_id).second ||
               fixture->markdown.size() > max_source_bytes ||
               !is_valid_source_ref_summary(source) ||
               source.resource_id != revision.resource_id ||
               source.uri != fixture_uri(revision.resource_id) ||
               source.excerpt.offset != 0 || source.excerpt.length != fixture->markdown.size() ||
               revision.body_digest.algorithm != ResourceBodyDigestAlgorithm::Sha256 ||
               sha256(fixture->markdown) != revision.body_digest.bytes) return std::nullopt;
            const auto original = projections.list_in_transaction(scope, id, read, ProjectionKind::Original);
            const auto manifest = manifests.find_manifest_in_transaction(revision.resource_id, read, 64 * 1024);
            if(original.size() != 1 || original.front().body != fixture->markdown ||
               !has_current_original_projection_with_readers(
                   *unit, [&](const auto&, const auto&, auto) { return original; },
                   [&](const auto&) { return manifest; }, admission)) return std::nullopt;
            const auto join = joins.find_in_transaction(revision, read);
            if(!join) return std::nullopt;
            const auto binding = catalog.read_binding_in_transaction(join->artifact_binding_id, read);
            if(binding.status != ArtifactCatalogStatus::Ok || !binding.record ||
               !binding.record->receipt_finalized ||
               binding.record->body_state != BindingBodyState::Materialized ||
               binding.record->binding.source_revision_id != join->source_revision_id ||
               binding.record->binding.id != join->artifact_binding_id ||
               binding.record->binding.role != "source-original" ||
               binding.record->binding.retention != ArtifactRetentionClass::SourceOriginal ||
               binding.record->binding.media_type != std::optional<std::string>{"text/markdown"} ||
               binding.record->artifact.size_bytes != fixture->markdown.size() ||
               binding.record->artifact.digest.algorithm != BlobDigestAlgorithm::Sha256 ||
               binding.record->artifact.digest.value != revision.body_digest.bytes) return std::nullopt;

            Canonical row{id, revision, original.front().version, {}};
            const auto source_tokens = tokenizer.tokenize(fixture->markdown).tokens;
            for(const auto& token : source_tokens) ++row.frequencies[token.text];
            require(source_tokens.size() == fixture->token_count &&
                        row.frequencies.at("alpha") == fixture->alpha_count,
                    "tokenizer no longer matches literal oracle counts");
            rows.push_back(std::move(row));
        }
        read.commit();
        if(rows.size() != universe.size()) return std::nullopt;
        return rows;
    }

    bool flat_agrees(const std::vector<Canonical>& rows) const {
        const auto snapshot = lexical.read_snapshot();
        const auto& view = snapshot.index;
        if(view.size() != rows.size()) return false;
        std::map<std::string, std::map<KnowledgeUnitId, std::uint32_t>> expected;
        std::size_t total = 0;
        for(const auto& row : rows) {
            const auto stats = view.find_unit_stats(row.id);
            std::size_t length = 0;
            for(const auto& entry : row.frequencies) {
                expected[entry.first].emplace(row.id, entry.second);
                length += entry.second;
            }
            total += length;
            if(!stats || stats->resource_id != row.source.resource_id ||
               stats->resource_generation != row.source.generation ||
               stats->unit_revision != row.version.unit_revision_at_build ||
               !same_version(stats->projection_version, row.version) ||
               stats->token_count != length || stats->unique_token_count != row.frequencies.size()) return false;
        }
        const auto collection = view.collection_stats();
        if(collection.unit_count != rows.size() || collection.total_token_count != total) return false;
        for(const auto& token : view.token_dictionary_for_storage()) {
            const auto& [term, id] = token;
            const auto want = expected.find(term);
            const auto stats = view.find_token_stats(id);
            const auto postings = view.postings_prefix(id, max_sources + 1);
            if(want == expected.end()) {
                if(stats || !postings.empty()) return false;
                continue; // An unused historical ID is not a live term.
            }
            if(!stats || stats->document_frequency != want->second.size() ||
               postings.size() != want->second.size()) return false;
            std::size_t cf = 0;
            std::map<KnowledgeUnitId, std::uint32_t> actual;
            for(const auto& posting : postings) {
                actual.emplace(posting.unit_id, posting.term_frequency);
                cf += posting.term_frequency;
            }
            if(actual != want->second || cf != stats->collection_frequency) return false;
            expected.erase(want);
        }
        return expected.empty();
    }

    StandardTokenizer tokenizer;
    MdbxAuthoritativeArticleHydrator hydrator;
};

// For this one-term corpus every document contains alpha; its common positive
// IDF cancels out when ranking. Counts below are literal fixture properties.
const DocumentFixture& oracle(const std::vector<DocumentFixture>& universe,
                              const std::set<ResourceId>& grants) {
    double avg = 0;
    for(const auto& doc : universe) avg += static_cast<double>(doc.token_count);
    avg /= static_cast<double>(universe.size());
    const DocumentFixture* winner = nullptr;
    double best = 0;
    for(const auto& doc : universe) {
        if(grants.count(doc.resource) == 0) continue;
        const auto tf = static_cast<double>(doc.alpha_count);
        const auto score = tf / (tf + 1.5 * (0.25 + 0.75 * static_cast<double>(doc.token_count) / avg));
        require(std::abs(score - best) > 1e-10, "fixture does not define a strict winner");
        if(score > best) { best = score; winner = &doc; }
    }
    require(winner != nullptr, "oracle has no eligible winner");
    return *winner;
}

void accepted(const Reply& reply, const DocumentFixture& winner) {
    require(reply.outcome == Outcome::Complete && reply.bytes == winner.markdown,
            "expected oracle winner's complete Markdown source range; got outcome " +
                std::to_string(static_cast<int>(reply.outcome)));
}

void rejected(const Reply& reply, Outcome expected) {
    require(reply.outcome == expected && reply.bytes.empty(),
            "incorrect refusal or bytes escaped; outcome " +
                std::to_string(static_cast<int>(reply.outcome)));
}

void seed(Fixture& f) {
    f.index(f.ingest(high));
    f.index(f.ingest(low));
}

void shared_corpus(Fixture& f, KnowledgeUnitId a, KnowledgeUnitId b) {
    ExactIndexSpaceDescriptor space;
    space.model_id = "shared-corpus-literal";
    space.recipe_id = "shared-corpus-two-coordinates";
    space.dimensions = 2;
    space.scope_id = scope;
    MdbxExactIndexGenerationStore dot{f.context, "shared-corpus-dot", prefix};
    const auto vector_for = [&](KnowledgeUnitId id, std::vector<float> values) {
        return ExactIndexVectorInput{id, f.units.find(id).value().revision, std::move(values)};
    };
    const auto publish = [&](const std::string& generation,
                             const std::vector<ExactIndexVectorInput>& inputs) {
        dot.begin(generation, space, inputs.size());
        dot.append(generation, inputs);
        dot.complete(generation);
        dot.activate(generation, space);
    };

    // Independent literal oracle: q=(1,0) gives scores 1, 2 and later 3.
    // BM25 instead prefers the higher alpha count of equal-length high over low.
    const std::vector<float> q{1.0F, 0.0F};
    const std::vector<ExactIndexVectorInput> initial{
        vector_for(a, {1.0F, 5.0F}), vector_for(b, {2.0F, 0.0F})
    };
    publish("initial", initial);
    const std::set<ResourceId> grants{high.resource, low.resource, newcomer.resource};
    const std::vector<DocumentFixture> corpus{high, low};
    accepted(f.query(corpus, grants), oracle(corpus, grants));
    require(oracle(corpus, grants).resource != low.resource, "fixture lacks opposite winners");
    accepted(f.query_dot(corpus, dot, space, q), low);

    const auto c = f.ingest(newcomer);
    f.index(c);
    const std::vector<DocumentFixture> expanded{high, low, newcomer};
    accepted(f.query(expanded, grants), newcomer);
    const auto pinned = dot.pin(space);
    const auto selected = dot.query(pinned, scope, q, max_sources,
        [&](const KnowledgeUnitEnvelope& unit) { return unit.id == a || unit.id == b || unit.id == c; });
    require(pinned.generation_id() == "initial" && selected.size() == 2 &&
            selected[0].unit.id == b && selected[0].score == 2.0 &&
            selected[1].unit.id == a && selected[1].score == 1.0,
            "old selected generation no longer matches the independent dot oracle");
    rejected(f.query_dot(expanded, dot, space, q), Outcome::IncompleteGeneration);

    auto repaired = initial;
    repaired.push_back(vector_for(c, {3.0F, 0.0F}));
    publish("repaired", repaired);
    require(dot.pin(space).generation_id() == "repaired", "repaired generation is not active");
    accepted(f.query_dot(expanded, dot, space, q), newcomer);
    accepted(f.query(expanded, grants), newcomer);
}

void run(const fs::path& root) {
    const std::vector<DocumentFixture> corpus{high, low};
    const std::set<ResourceId> grants{high.resource, low.resource, newcomer.resource};
    auto control = [&](const char* name, auto test) {
        const auto dir = root / name;
        require(fs::create_directory(dir), "control directory exists");
        Fixture f(dir);
        const auto a = f.ingest(high);
        const auto b = f.ingest(low);
        f.index(a);
        f.index(b);
        test(f, a, b);
        std::cout << name << '\t' << "PASS\n";
    };

    control("coherent", [&](auto& f, auto, auto) {
        accepted(f.query(corpus, grants), oracle(corpus, grants));
    });
    control("late-k", [&](auto& f, auto, auto) {
        const std::set<ResourceId> only_low{low.resource};
        accepted(f.query(corpus, only_low), oracle(corpus, only_low));
        rejected(f.query(corpus, {}), Outcome::Unsupported);
    });
    control("posting-budget", [&](auto& f, auto, auto) {
        rejected(f.query(corpus, grants, {}, 1), Outcome::Budget);
    });
    control("omitted-nonwinner", [&](auto& f, auto, auto) {
        rejected(f.query(corpus, grants, {}, max_sources, "alpha", true), Outcome::Publication);
    });
    control("selected-update", [&](auto& f, auto a, auto) {
        const DocumentFixture newer{high.resource, "# High\n\nalpha verified revision.\n", 1, 4};
        rejected(f.query(corpus, grants, [&] {
            const auto next = f.ingest(newer, 2);
            require(next != a && f.lexical.erase(a), "old selected unit was not retired");
            f.index(next);
        }), Outcome::Changed);
    });
    control("new-winner", [&](auto& f, auto, auto) {
        rejected(f.query(corpus, grants, [&] { f.index(f.ingest(newcomer)); }), Outcome::Changed);
        const std::vector<DocumentFixture> expanded{high, low, newcomer};
        require(oracle(expanded, grants).resource == newcomer.resource, "newcomer is not the oracle leader");
        accepted(f.query(expanded, grants), oracle(expanded, grants));
    });
    control("nonselected-update", [&](auto& f, auto, auto b) {
        const DocumentFixture newer{low.resource, "# Low\n\nalpha plus other vocabulary.\n", 1, 5};
        rejected(f.query(corpus, grants, [&] {
            const auto next = f.ingest(newer, 2);
            require(next != b && f.lexical.erase(b), "old nonselected unit was not retired");
            f.index(next);
        }), Outcome::Changed);
    });
    control("canonical-only", [&](auto& f, auto, auto) {
        const auto sequence = f.lexical.publication_sequence();
        rejected(f.query(corpus, grants, [&] { (void)f.ingest(newcomer); }), Outcome::Changed);
        require(f.lexical.publication_sequence().value() == sequence.value(), "canonical import changed flat-v2");
        const std::vector<DocumentFixture> expanded{high, low, newcomer};
        rejected(f.query(expanded, grants), Outcome::Publication);
    });
    control("stale-original", [&](auto& f, auto a, auto) {
        const auto original = f.projections.list(scope, a, ProjectionKind::Original).at(0);
        require(f.projections.delete_revision(scope, a, ProjectionKind::Original,
                                              original.version.projection_revision),
                "could not remove selected Original");
        rejected(f.query(corpus, grants), Outcome::Publication);
    });
    control("canonical-delete", [&](auto& f, auto a, auto) {
        rejected(f.query(corpus, grants, [&] { require(f.units.erase(a), "could not erase selected Chunk"); }),
                 Outcome::Changed);
        rejected(f.query(corpus, grants), Outcome::Publication);
    });
    control("interrupted-join-at-t0", [&](auto& f, auto, auto) {
        const auto id = f.ingest(newcomer, 1, true);
        f.index(id);
        const auto source = f.units.find(id).value().sources.at(0).resource_revision.value();
        const auto indexed = f.lexical.read_snapshot().index.find_unit_stats(id).has_value();
        require(f.manifests.find_manifest(newcomer.resource).has_value() &&
                indexed && !f.joins.find(source), "expected manifest and flat-v2 row without typed join");
        const auto t0 = f.native_id();
        rejected(f.query({high, low, newcomer}, grants), Outcome::Publication);
        require(t0 == f.native_id(), "missing-join rejection did not isolate equal native IDs");
    });
    control("typed-join-substitution", [&](auto& f, auto, auto b) {
        const auto id = f.ingest(newcomer, 1, true);
        f.index(id);
        const auto source = f.units.find(id).value().sources.at(0).resource_revision.value();
        const auto other = f.units.find(b).value().sources.at(0).resource_revision.value();
        auto wrong = f.joins.find(other).value();
        wrong.resource_revision = source;
        f.joins.put(wrong);
        require(f.joins.find(source).has_value(), "substituted binding did not persist");
        const auto t0 = f.native_id();
        rejected(f.query({high, low, newcomer}, grants), Outcome::Publication);
        require(t0 == f.native_id(), "binding rejection did not isolate equal native IDs");
    });
    control("wrong-posting-at-t0", [&](auto& f, auto a, auto) {
        require(f.lexical.erase(a), "old lexical payload did not erase");
        f.index(a, true);
        const auto t0 = f.native_id();
        rejected(f.query(corpus, grants), Outcome::Publication);
        require(t0 == f.native_id(), "posting rejection did not isolate equal native IDs");
    });
    control("cas-mismatch", [&](auto& f, auto, auto) {
        const BlobDigest digest{BlobDigestAlgorithm::Sha256, sha256(high.markdown)};
        const auto hex = artifact_id_for_digest(digest).value().substr(7);
        const auto path = f.cas_path / "sha256" / hex.substr(0, 2) / (hex + ".raw");
        require(fs::is_regular_file(path), "fixture Raw CAS object missing");
        std::ofstream corrupt(path, std::ios::binary | std::ios::trunc);
        corrupt << std::string(high.markdown.size(), 'x');
        corrupt.close();
        require(static_cast<bool>(corrupt), "could not corrupt fixture Raw CAS object");
        const auto t0 = f.native_id();
        rejected(f.query(corpus, grants), Outcome::Hydration);
        require(t0 == f.native_id(), "CAS mutation unexpectedly changed MDBX native ID");
    });
    control("aba", [&](auto& f, auto a, auto) {
        const auto original = f.projections.list(scope, a, ProjectionKind::Original).at(0);
        rejected(f.query(corpus, grants, [&] {
            require(f.projections.delete_revision(scope, a, ProjectionKind::Original,
                                                  original.version.projection_revision),
                    "ABA removal failed");
            f.projections.put(original);
        }), Outcome::Changed);
        accepted(f.query(corpus, grants), oracle(corpus, grants));
    });
    control("unrelated-write", [&](auto& f, auto, auto) {
        const auto sequence = f.lexical.publication_sequence().value();
        rejected(f.query(corpus, grants, [&] {
            (void)f.ingest(newcomer, 1, false, ScopeId{"other-scope"});
        }), Outcome::Changed);
        require(f.lexical.publication_sequence().value() == sequence, "unrelated write touched flat-v2");
        accepted(f.query(corpus, grants), oracle(corpus, grants));
    });
    control("confirmed-no-match", [&](auto& f, auto, auto) {
        const auto empty = f.query(corpus, grants, {}, max_sources, "neverindexed");
        require(empty.outcome == Outcome::Complete && empty.bytes.empty(), "not proven empty");
    });
    control("retired-dictionary-term", [&](auto& f, auto, auto b) {
        require(f.lexical.erase(b), "old lexical row did not erase");
        f.index(b, true);
        require(f.lexical.erase(b), "substituted lexical row did not erase");
        f.index(b);
        const auto snapshot_has_retired_id = [&] {
            const auto view = f.lexical.read_snapshot();
            const auto id = view.index.find_token_id("substitute");
            return id && !view.index.find_token_stats(*id);
        };
        require(snapshot_has_retired_id(), "fixture did not retain the dictionary-only term");
        accepted(f.query(corpus, grants), high);
        // The current public candidate adapter reports InconsistentSnapshot for
        // this valid dictionary-only ID. Preserve that fail-closed result.
        rejected(f.query(corpus, grants, {}, max_sources, "substitute"), Outcome::Publication);
    });
    control("shared-corpus-lexical-and-exact-dot", shared_corpus);
}

void external_reader(const fs::path& path) {
    require(fs::create_directory(path), "external fixture directory exists");
    Fixture fixture(path);
    seed(fixture);
    const std::set<ResourceId> grants{high.resource, low.resource, newcomer.resource};
    rejected(fixture.query({high, low}, grants, [&] {
        const auto temporary_marker = path / "private-hit-pending";
        std::ofstream marker(temporary_marker);
        marker << "real-frontier-fixture\n";
        marker.close();
        require(static_cast<bool>(marker), "could not mark the external-write phase");
        fs::rename(temporary_marker, path / "private-hit-ready");
        std::string command;
        require(std::getline(std::cin, command) && command == "validate", "reader was not released");
    }), Outcome::Changed);
    const std::vector<DocumentFixture> expanded{high, low, newcomer};
    accepted(fixture.query(expanded, grants), oracle(expanded, grants));
    std::cout << "external-new-winner\tPASS\n";
}

void external_writer(const fs::path& path) {
    std::ifstream marker(path / "private-hit-ready");
    std::string token;
    require(std::getline(marker, token) && token == "real-frontier-fixture", "not a waiting research fixture");
    Fixture fixture(path);
    fixture.index(fixture.ingest(newcomer));
}

} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2 || argc == 3,
                "usage: real_product_search_frontier [--reader|--writer] <fixture-directory>");
        if(argc == 2) {
            const fs::path path(argv[1]);
            require(fs::create_directory(path), "fixture directory already exists");
            run(path);
        } else if(std::string(argv[1]) == "--reader") {
            external_reader(argv[2]);
        } else if(std::string(argv[1]) == "--writer") {
            external_writer(argv[2]);
        } else {
            throw std::invalid_argument("unknown control mode");
        }
        return 0;
    } catch(const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
