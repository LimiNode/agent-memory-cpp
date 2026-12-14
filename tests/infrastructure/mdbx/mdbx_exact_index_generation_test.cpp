#include <agent_memory/infrastructure/mdbx/MdbxExactIndexGenerationStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxExactIndexGenerationStoreInternal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxProjectionStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceManifestStorage.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include "exact_generation_fixture.hpp"

#include <array>
#include <chrono>
#include <cstdlib>
#include <future>
#include <limits>
#include <map>
#include <set>
#include <system_error>
#include <utility>

namespace {
using namespace agent_memory;
using namespace exact_fixture;
std::size_t controls = 0;
template<class F> void rejects(IndexGenerationFailure code, F&& fn) {
    ++controls;
    try { fn(); } catch(const IndexGenerationError& error) {
        expect(error.code() == code, "unexpected typed generation failure"); return;
    }
    throw std::runtime_error("negative generation control accepted invalid state");
}
ExactIndexSpaceDescriptor descriptor() {
    ExactIndexSpaceDescriptor d; d.model_id = "fixture-exact-v1";
    d.recipe_id = "fixture-explicit-fp32-v1"; d.dimensions = 2; d.scope_id = ScopeId{"alpha"}; return d;
}
void frame(std::string& out, const std::string& value) {
    for(unsigned i = 0; i < 8; ++i) out.push_back(static_cast<char>((value.size() >> (8U * i)) & 255U));
    out += value;
}
template<class F> void write_while_pinned(mdbxc::Transaction& read, F&& write) {
    auto done = std::async(std::launch::async, std::forward<F>(write));
    if(done.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
        read.rollback();
        throw std::runtime_error("writer could not commit while capture read transaction stayed open");
    }
    done.get();
}
std::string generation_key(const std::string& generation, char kind, std::uint64_t ordinal = 0) {
    std::string out; frame(out, "test"); frame(out, generation); out.push_back(kind);
    for(unsigned i = 0; i < 8; ++i) out.push_back(static_cast<char>((ordinal >> (8U * i)) & 255U));
    return out;
}
std::string row_key(const std::string& generation) {
    return generation_key(generation, 'r');
}
constexpr std::size_t test_generation_budget = 64U * 1024U;
MdbxExactDotCapture capture(
    const MdbxExactIndexGenerationStore& store, const mdbxc::Transaction& txn,
    const ExactIndexSpaceDescriptor& d, const std::vector<float>& query) {
    return MdbxExactDotReadAccess::capture(store, txn, d, query, test_generation_budget);
}
template<class F> void rejects_generation_budget(F&& fn) {
    ++controls;
    try { fn(); } catch(const MdbxExactDotReadBudgetExceeded&) { return; }
    throw std::runtime_error("exact capture accepted an exhausted generation byte budget");
}

void check_generation_budget(const std::shared_ptr<MdbxStorageContext>& context,
    const MdbxExactIndexGenerationStore& store, const ExactIndexSpaceDescriptor& d, KnowledgeUnitId winner) {
    mdbxc::KeyValueTable<std::string, std::string> rows(context->connection(), "agent_memory_exact_index_generations");
    const std::array keys{generation_key("", 'a'), generation_key("first", 'd'), generation_key("first", 'p'),
                          generation_key("first", 'r'), generation_key("first", 'r', 1), generation_key("first", 'c')};
    std::array<std::string, keys.size()> original;
    std::size_t bytes = 0;
    for(std::size_t i = 0; i < keys.size(); ++i) {
        original[i] = rows.find(keys[i]).value();
        bytes += original[i].size();
    }
    const auto read = [&](std::size_t cap) {
        auto t0 = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        return MdbxExactDotReadAccess::capture(store, t0, d, {1, 0}, cap);
    };
    const auto exact = read(bytes);
    expect(exact.generation_id == "first" && exact.generation_payload_bytes == bytes && exact.retained_count == 2 &&
           exact.canonically_admitted.size() == 2 && exact.canonically_admitted.front().unit.id == winner,
           "capture did not accept and charge the exact aggregate value size");
    rejects_generation_budget([&] { (void)read(0); });
    rejects_generation_budget([&] { (void)read(bytes - 1); });
    {
        // A refusal leaves the same caller-owned snapshot available for retry.
        auto t0 = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto id = mdbx_txn_id(t0.handle());
        rejects_generation_budget([&] { (void)MdbxExactDotReadAccess::capture(store, t0, d, {1, 0}, bytes - 1); });
        const auto retried = MdbxExactDotReadAccess::capture(store, t0, d, {1, 0}, bytes);
        expect(mdbx_txn_id(t0.handle()) == id && retried.generation_payload_bytes == bytes,
               "budget refusal consumed or changed the caller's snapshot");
    }

    // Exceeds the caller's exact cap and every V1 per-value bound in this fixture.
    const std::string malformed(96U * 1024U, 'x');
    expect(malformed.size() > bytes, "oversized generation mutation is not oversized");
    for(std::size_t i = 0; i < keys.size(); ++i) {
        rows.insert_or_assign(keys[i], malformed);
        rejects_generation_budget([&] { (void)read(bytes); });
        rejects(IndexGenerationFailure::Corrupt, [&] { (void)read(bytes + malformed.size()); });
        rows.insert_or_assign(keys[i], original[i]);
    }
    rows.insert_or_assign(keys[2], std::string(1, 'x'));
    rejects(IndexGenerationFailure::Corrupt, [&] { (void)read(bytes); });
    auto excess_count = original[2];
    expect(excess_count.size() == 16, "persisted progress fixture has the wrong counter width");
    std::fill_n(excess_count.begin(), 8, '\0');
    excess_count[0] = 1;
    excess_count[1] = 4;  // 1025 retained rows in V1 little-endian framing.
    rows.insert_or_assign(keys[2], std::move(excess_count));
    rejects(IndexGenerationFailure::Corrupt, [&] { (void)read(bytes); });
    rows.insert_or_assign(keys[2], original[2]);
    expect(read(bytes).generation_payload_bytes == bytes, "budget controls changed restored generation accounting");
}

void check_expected_population(const std::filesystem::path& path, const ExactIndexSpaceDescriptor& d) {
    auto context = MdbxStorageContext::open((path / "population.mdbx").string());
    const auto cas = path / "population-cas";
    create(context, cas);
    import(context, cas, d.scope_id, "resource:c", "# Gamma\n\nIndependent current source.\n");
    const auto all = ids(context, d.scope_id);
    expect(all.size() == 3, "expected three current members for population comparison");

    MdbxExactIndexGenerationStore store(context, "test");
    store.begin("selected", d, 2);
    store.append("selected", {{all[0], 1, {10, 0}}, {all[1], 1, {1, 0}}});
    store.complete("selected");
    store.activate("selected", d);

    MdbxKnowledgeUnitStoreOptions unit_options;
    unit_options.context = context;
    MdbxKnowledgeUnitStore units(unit_options);
    MdbxProjectionStoreOptions projection_options;
    projection_options.context = context;
    MdbxProjectionStore projections(projection_options);
    auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    const auto revision = mdbx_txn_id(read.handle());
    std::array<KnowledgeUnitEnvelope, 3> current;
    std::array<SearchProjection, 3> originals;
    for(std::size_t i = 0; i < all.size(); ++i) {
        current[i] = units.find_in_transaction(all[i], read).value();
        const auto values = projections.list_in_transaction(d.scope_id, all[i], read, ProjectionKind::Original);
        expect(values.size() == 1, "expected one independently obtained Original per member");
        originals[i] = values.front();
    }

    using Population = std::map<KnowledgeUnitId, MdbxExactDotExpectedMember>;
    const auto member = [&](std::size_t i) { return MdbxExactDotExpectedMember{current[i], originals[i]}; };
    // The fixture declares a two-member semantic population, not the whole
    // alpha scope. The independently obtained third row is the replacement control.
    const Population expected{{all[0], member(0)}, {all[1], member(1)}};
    const std::set<KnowledgeUnitId> only_second{all[1]};
    const MdbxExactDotPopulationLimits limits{test_generation_budget, 64U * 1024U, d.dimensions};
    const auto score = [&](const Population& population, const std::set<KnowledgeUnitId>& allowed,
                           MdbxExactDotPopulationLimits budget) {
        return MdbxExactDotReadAccess::capture_population(
            store, read, "agent_memory", d, {1, 0}, population, allowed, budget);
    };
    const auto result = score(expected, only_second, limits);
    ++controls;
    expect(result.generation_id == "selected" && result.retained_count == 2 &&
               result.binding_input_bytes > 0 && result.scored_coordinates == 2 && result.hits.size() == 1 &&
               result.hits.front().unit == all[1] && result.hits.front().score == 1,
           "denied leader was scored, spent the score budget, or changed the winning hit");
    rejects_generation_budget([&] { (void)score(expected, {all[0], all[1]}, limits); });
    const Population expanded{{all[0], member(0)}, {all[1], member(1)}, {all[2], member(2)}};
    rejects(IndexGenerationFailure::Incomplete, [&] { (void)score(expanded, only_second, limits); });
    const Population wrong_member{{all[2], member(2)}, {all[1], member(1)}};
    rejects(IndexGenerationFailure::Incomplete, [&] { (void)score(wrong_member, only_second, limits); });
    rejects(IndexGenerationFailure::Incomplete, [&] { (void)score(wrong_member, {}, limits); });
    rejects(IndexGenerationFailure::InvalidInput, [&] { (void)score(expected, {all[2]}, limits); });
    auto changed = current[0];
    changed.sources.front().uri += "?other-edition";
    const Population wrong_binding{{all[0], {changed, originals[0]}}, {all[1], member(1)}};
    rejects(IndexGenerationFailure::StaleBinding, [&] { (void)score(wrong_binding, only_second, limits); });
    rejects(IndexGenerationFailure::Incompatible, [&] {
        (void)MdbxExactDotReadAccess::capture_population(
            store, read, "other_prefix", d, {1, 0}, expected, only_second, limits);
    });

    auto less = limits;
    less.generation_payload_bytes = result.generation_payload_bytes - 1;
    rejects_generation_budget([&] { (void)score(expected, only_second, less); });
    less = limits;
    less.binding_input_bytes = result.binding_input_bytes - 1;
    rejects_generation_budget([&] { (void)score(expected, only_second, less); });
    less.binding_input_bytes = result.binding_input_bytes;
    less.score_coordinates = 0;
    rejects_generation_budget([&] { (void)score(expected, only_second, less); });
    const auto no_eligible = score(expected, {}, less);
    ++controls;
    expect(no_eligible.retained_count == 2 && no_eligible.scored_coordinates == 0 &&
               no_eligible.hits.empty() && mdbx_txn_id(read.handle()) == revision,
           "an empty eligible set did not preserve the checked population or supplied snapshot");
    read.commit();
}
} // namespace

int main() try {
    const auto path = std::filesystem::current_path() /
        ("exact-generation-" + std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count()));
    expect(std::filesystem::create_directory(path), "test directory is not exclusively owned");
    const auto db = path / "knowledge.mdbx", cas = path / "cas";
    const auto allow = [](const KnowledgeUnitEnvelope&) { return true; };
    const auto d = descriptor();
    check_expected_population(path, d);
    std::optional<ExactIndexGenerationSnapshot> pinned;
    KnowledgeUnitId a, b;
    std::string canonical;
    {
        auto context = MdbxStorageContext::open(db.string()); create(context, cas);
        const auto all = ids(context, d.scope_id); expect(all.size() == 2, "expected two alpha units");
        a = all[0]; b = all[1]; canonical = snapshot(context, cas);
        MdbxExactIndexGenerationStore store(context, "test");
        rejects(IndexGenerationFailure::NotFound, [&] { (void)store.pin(d); });
        {
            auto t0 = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            rejects(IndexGenerationFailure::NotFound, [&] {
                (void)capture(store, t0, d, {1, 0});
            });
        }
        rejects(IndexGenerationFailure::InvalidInput, [&] { store.begin("oversized", d, 1025); });
        store.begin("first", d, 2); store.begin("first", d, 2);
        rejects(IndexGenerationFailure::Conflict, [&] { store.begin("first", d, 3); });
        auto other_space = d; other_space.model_id = "other-space";
        rejects(IndexGenerationFailure::Conflict, [&] { store.begin("first", other_space, 2); });
        rejects(IndexGenerationFailure::Incomplete, [&] { store.activate("first", d); });
        for(float value : {std::numeric_limits<float>::quiet_NaN(),
                           std::numeric_limits<float>::infinity(),
                           -std::numeric_limits<float>::infinity()}) {
            rejects(IndexGenerationFailure::InvalidInput, [&] {
                store.append("first", {{a, 1, {value, 0}}});
            });
        }
        store.append("first", {{a, 1, {10, 0}}});
        rejects(IndexGenerationFailure::Incomplete, [&] { store.complete("first"); });
        rejects(IndexGenerationFailure::RebuildUnavailable, [&] { store.append("first", {{b, 1, {}}}); });
        rejects(IndexGenerationFailure::Conflict, [&] { store.append("first", {{a, 1, {1, 0}}}); });
        store.append("first", {{b, 1, {1, 0}}}); store.complete("first");
        {
            mdbxc::KeyValueTable<std::string, std::string> raw(
                context->connection(), "agent_memory_exact_index_generations");
            const auto sealed_record = raw.find(generation_key("first", 'c')).value();
            Sha256Accumulator oracle;
            oracle.update(raw.find(generation_key("first", 'd')).value());
            oracle.update(raw.find(generation_key("first", 'r', 0)).value());
            oracle.update(raw.find(generation_key("first", 'r', 1)).value());
            const auto checksum = oracle.finish();
            std::string expected(16, '\0');
            expected[0] = 1; // v1
            expected[8] = 2; // Two ordered rows.
            frame(expected, {reinterpret_cast<const char*>(checksum.data()), checksum.size()});
            expect(sealed_record.size() == 96 && sealed_record.compare(0, expected.size(), expected) == 0,
                   "completion bytes do not bind the exact descriptor and retained rows");
            store.complete("first");
            expect(raw.find(generation_key("first", 'c')).value() == sealed_record,
                   "idempotent completion changed persisted evidence");
        }
        store.activate("first", d); pinned = store.pin(d);
        for(float value : {std::numeric_limits<float>::quiet_NaN(),
                           std::numeric_limits<float>::infinity(),
                           -std::numeric_limits<float>::infinity()}) {
            for(std::size_t limit : {std::size_t{0}, std::size_t{1}}) {
                rejects(IndexGenerationFailure::InvalidInput, [&] {
                    (void)store.query(*pinned, d.scope_id, {value, 0}, limit, allow);
                });
            }
        }
        MdbxExactIndexGenerationStore other_index(context, "other-index");
        rejects(IndexGenerationFailure::Incompatible, [&] {
            (void)other_index.query(*pinned, d.scope_id, {1, 0}, 8, allow);
        });
        other_index.begin("other-first", d, 2);
        other_index.append("other-first", {{a, 1, {10, 0}}, {b, 1, {1, 0}}});
        other_index.complete("other-first"); other_index.activate("other-first", d);
        const auto other_pinned = other_index.pin(d);
        rejects(IndexGenerationFailure::Incompatible, [&] {
            (void)other_index.query(*pinned, d.scope_id, {1, 0}, 8, allow);
        });
        rejects(IndexGenerationFailure::Incompatible, [&] {
            (void)store.query(other_pinned, d.scope_id, {1, 0}, 8, allow);
        });
        expect(store.query(*pinned, d.scope_id, {1, 0}, 1, allow).front().unit.id == a,
               "valid snapshot was rejected after another index activation");
        MdbxExactIndexGenerationStore shared_store(context, "test");
        expect(shared_store.query(*pinned, d.scope_id, {1, 0}, 1, allow).front().unit.id == a,
               "shared MDBX connection rejected a valid snapshot");
        std::optional<ExactIndexGenerationSnapshot> expired_snapshot;
        {
            const auto separate_db = path / "separate.mdbx";
            const auto separate_cas = path / "separate-cas";
            auto separate_context = MdbxStorageContext::open(separate_db.string());
            create(separate_context, separate_cas);
            MdbxExactIndexGenerationStore separate_store(separate_context, "test");
            const auto separate_ids = ids(separate_context, d.scope_id);
            separate_store.begin("separate-first", d, 2);
            separate_store.append("separate-first", {
                {separate_ids[0], 1, {10, 0}}, {separate_ids[1], 1, {1, 0}}});
            separate_store.complete("separate-first"); separate_store.activate("separate-first", d);
            rejects(IndexGenerationFailure::Incompatible, [&] {
                (void)separate_store.query(*pinned, d.scope_id, {1, 0}, 8, allow);
            });
            expired_snapshot = separate_store.pin(d);
            auto foreign_txn = separate_context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            rejects(IndexGenerationFailure::InvalidInput, [&] {
                (void)capture(store, foreign_txn, d, {1, 0});
            });
        }
        auto replacement_context = MdbxStorageContext::open((path / "separate.mdbx").string());
        MdbxExactIndexGenerationStore replacement_store(replacement_context, "test");
        rejects(IndexGenerationFailure::Incompatible, [&] {
            (void)replacement_store.query(*expired_snapshot, d.scope_id, {1, 0}, 8, allow);
        });
        mdbxc::KeyValueTable<std::string, std::string> canonical_rows(
            context->connection(), "agent_memory_knowledge_units");
        const auto row_a = canonical_rows.find(std::to_string(a.value()));
        const auto row_b = canonical_rows.find(std::to_string(b.value()));
        expect(row_a && row_b, "missing canonical rows for key-binding control");
        canonical_rows.insert_or_assign(std::to_string(a.value()), *row_b);
        store.begin("wrong-canonical-key", d, 1);
        rejects(IndexGenerationFailure::StaleBinding, [&] {
            store.append("wrong-canonical-key", {{a, 1, {1, 0}}});
        });
        canonical_rows.insert_or_assign(std::to_string(a.value()), *row_a);
        store.begin("atomic-batch", d, 2);
        rejects(IndexGenerationFailure::RebuildUnavailable, [&] {
            store.append("atomic-batch", {{a, 1, {10, 0}}, {b, 1, {}}});
        });
        rejects(IndexGenerationFailure::Incomplete, [&] { store.complete("atomic-batch"); });
        store.append("atomic-batch", {{a, 1, {10, 0}}, {b, 1, {1, 0}}});
        store.complete("atomic-batch");
        {
            auto binding_context = MdbxStorageContext::open((path / "binding.mdbx").string());
            const auto binding_cas = path / "binding-cas";
            create(binding_context, binding_cas);
            const auto regular = ids(binding_context, d.scope_id);
            MdbxRawMarkdownProductIngestion ingestion(ingestion_options(binding_context, binding_cas));
            const auto imported = ingestion.import(ObservedResource{d.scope_id, ResourceId{"resource:oversized"},
                "https://example.test/" + std::string(65536, 'x') + ".md", "# Oversized\n\nSource binding.\n",
                SourceTextOrigin::OriginalText, std::nullopt, 1}, 1);
            expect(imported.status == RawMarkdownProductImportStatus::Published,
                   "canonical ingestion rejected valid long URI");
            auto oversized = ids(binding_context, d.scope_id);
            oversized.erase(std::remove_if(oversized.begin(), oversized.end(), [&](KnowledgeUnitId id) {
                return std::find(regular.begin(), regular.end(), id) != regular.end();
            }), oversized.end());
            expect(regular.size() == 2 && oversized.size() == 1, "long-binding fixture identity mismatch");
            MdbxExactIndexGenerationStore binding_store(binding_context, "test");
            binding_store.begin("binding-limit", d, 2);
            rejects(IndexGenerationFailure::InvalidInput, [&] {
                binding_store.append("binding-limit", {
                    {regular[0], 1, {1, 0}}, {oversized[0], 1, {0, 1}}});
            });
            mdbxc::KeyValueTable<std::string, std::string> binding_rows(
                binding_context->connection(), "agent_memory_exact_index_generations");
            expect(!binding_rows.find(row_key("binding-limit")), "failed binding batch retained its first row");
            rejects(IndexGenerationFailure::Incomplete, [&] { binding_store.complete("binding-limit"); });
            binding_store.append("binding-limit", {{regular[0], 1, {1, 0}}, {regular[1], 1, {0, 1}}});
            binding_store.complete("binding-limit"); binding_store.activate("binding-limit", d);
            expect(binding_store.pin(d).size() == 2, "failed binding batch changed persisted progress");
        }
        rejects(IndexGenerationFailure::InvalidInput, [&] {
            store.append("oversized-batch", std::vector<ExactIndexVectorInput>(33));
        });
        expect(pinned->size() == 2 && pinned->source_frontier().size() == 32, "completion evidence missing");
        auto hits = store.query(*pinned, d.scope_id, {1, 0}, 1, allow);
        expect(hits.size() == 1 && hits[0].unit.id == a && hits[0].score == 10, "dot golden mismatch");
        hits = store.query(*pinned, d.scope_id, {0, 0}, 8, allow);
        expect(hits.size() == 2 && hits[0].unit.id < hits[1].unit.id && hits[0].score == 0 && hits[1].score == 0,
               "zero-score ties are not ordered by canonical unit identity");
        expect(store.query(*pinned, d.scope_id, {-1, 0}, 1, allow).front().unit.id == b,
               "negative dot golden mismatch");
        const auto winner = (std::min)(a, b), loser = (std::max)(a, b);
        store.begin("reverse-ties", d, 2);
        store.append("reverse-ties", {{loser, 1, {1, 0}}, {winner, 1, {1, 0}}});
        store.complete("reverse-ties"); store.activate("reverse-ties", d);
        const auto reverse = store.pin(d);
        std::size_t visited = 0;
        const auto top_tie = store.query(reverse, d.scope_id, {1, 0}, 1,
            [&visited](const KnowledgeUnitEnvelope&) { ++visited; return true; });
        expect(top_tie.size() == 1 && top_tie[0].unit.id == winner && top_tie[0].score == 1 && visited == 2,
               "bounded retention lost a tie by ID or stopped visiting eligible rows");
        store.activate(pinned->generation_id(), d);
        std::size_t zero_limit_authorize_calls = 0;
        const auto zero_limit_allow = [&zero_limit_authorize_calls](const KnowledgeUnitEnvelope&) {
            ++zero_limit_authorize_calls;
            return true;
        };
        expect(store.query(*pinned, d.scope_id, {1, 0}, 0, zero_limit_allow).empty(),
               "zero limit returned results");
        expect(zero_limit_authorize_calls == 0,
               "zero-limit query must not invoke authorization for any row");
        rejects(IndexGenerationFailure::InvalidInput, [&] {
            (void)store.query(*pinned, d.scope_id, {1, 0}, 0, {});
        });
        rejects(IndexGenerationFailure::Incompatible, [&] {
            (void)store.query(*pinned, ScopeId{"other"}, {1, 0}, 0, allow);
        });
        rejects(IndexGenerationFailure::Incompatible, [&] {
            (void)store.query(*pinned, d.scope_id, {1}, 0, allow);
        });
        hits = store.query(*pinned, d.scope_id, {1, 0}, 1,
                           [&](const KnowledgeUnitEnvelope& unit) { return unit.id != a; });
        expect(hits.size() == 1 && hits[0].unit.id == b, "filter was applied after top K");
        expect(store.query(*pinned, d.scope_id, {1, 0}, 8,
                            [](const KnowledgeUnitEnvelope&) { return false; }).empty(), "deny policy ignored");
        rejects(IndexGenerationFailure::InvalidInput, [&] { (void)store.query(*pinned, d.scope_id, {1, 0}, 1, {}); });
        rejects(IndexGenerationFailure::Incompatible, [&] { (void)store.query(*pinned, ScopeId{"other"}, {1, 0}, 1, allow); });
        rejects(IndexGenerationFailure::Incompatible, [&] { (void)store.query(*pinned, d.scope_id, {1}, 1, allow); });
        rejects(IndexGenerationFailure::Conflict, [&] { store.append("first", {{b, 1, {1, 0}}}); });
        const auto foreign = ids(context, ScopeId{"other"}).front();
        store.begin("wrong-scope", d, 1);
        rejects(IndexGenerationFailure::StaleBinding, [&] { store.append("wrong-scope", {{foreign, 1, {1, 0}}}); });
        rejects(IndexGenerationFailure::StaleBinding, [&] { store.append("wrong-scope", {{a, 9, {1, 0}}}); });
        for(int change = 0; change < 7; ++change) {
            auto incompatible = d;
            if(change == 0) incompatible.model_id += "-other";
            if(change == 1) incompatible.dimensions = 3;
            if(change == 2) incompatible.metric = "negative_squared_l2";
            if(change == 3) incompatible.codec = "lossy";
            if(change == 4) incompatible.schema_version = 2;
            if(change == 5) incompatible.scalar_bits = 8;
            if(change == 6) incompatible.recipe_id += "-other";
            rejects(IndexGenerationFailure::Incompatible, [&] { (void)store.pin(incompatible); });
            rejects(IndexGenerationFailure::Incompatible, [&] { store.activate("first", incompatible); });
            expect(store.pin(d).generation_id() == "first", "incompatible activation changed active pointer");
        }
        store.begin("identical", d, 2);
        store.append("identical", {{a, 1, {10, 0}}, {b, 1, {1, 0}}}); store.complete("identical");
        store.activate("identical", d);
        expect(store.pin(d).source_frontier() == pinned->source_frontier(), "identical rebuild frontier differs");
        {
            store.begin("new-leader", d, 2);
            store.append("new-leader", {{a, 1, {1, 0}}, {b, 1, {10, 0}}});
            store.complete("new-leader");
            auto t0 = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            write_while_pinned(t0, [&] { store.activate("new-leader", d); });
            const auto prior = capture(store, t0, d, {1, 0});
            expect(prior.generation_id == "identical" && prior.source_frontier == pinned->source_frontier() &&
                   prior.retained_count == 2 && prior.canonically_admitted.size() == 2,
                   "capture did not use the caller's selected generation and retain all hits");
            expect(prior.canonically_admitted[0].unit.id == a && prior.canonically_admitted[0].score == 10,
                   "captured prior generation returned the new leader");
            t0.commit();
            rejects(IndexGenerationFailure::InvalidInput, [&] {
                (void)capture(store, t0, d, {1, 0});
            });
            t0.begin();
            const auto current = capture(store, t0, d, {1, 0});
            const auto ties = capture(store, t0, d, {0, 0});
            expect(current.generation_id == "new-leader" && current.canonically_admitted.size() == 2 &&
                   current.canonically_admitted[0].unit.id == b && current.canonically_admitted[0].score == 10,
                   "renewed capture did not see new committed leader");
            expect(ties.canonically_admitted.size() == 2 && ties.canonically_admitted[0].score == 0 &&
                   ties.canonically_admitted[1].score == 0 &&
                   ties.canonically_admitted[0].unit.id < ties.canonically_admitted[1].unit.id,
                   "captured dot ties are not ordered by canonical unit ID");
            auto wrong = d;
            wrong.model_id += "-wrong";
            rejects(IndexGenerationFailure::Incompatible, [&] {
                (void)capture(store, t0, wrong, {1, 0});
            });
            wrong = d; wrong.recipe_id += "-wrong";
            rejects(IndexGenerationFailure::Incompatible, [&] {
                (void)capture(store, t0, wrong, {1, 0});
            });
            wrong = d; wrong.scope_id = ScopeId{"other"};
            rejects(IndexGenerationFailure::Incompatible, [&] {
                (void)capture(store, t0, wrong, {1, 0});
            });
            rejects(IndexGenerationFailure::Incompatible, [&] {
                (void)capture(store, t0, d, {1});
            });
            rejects(IndexGenerationFailure::InvalidInput, [&] {
                (void)capture(store, t0, d, {std::numeric_limits<float>::infinity(), 0});
            });
            t0.commit();
            expect(prior.canonically_admitted[0].unit.id == a && prior.canonically_admitted[0].unit.revision == 1,
                   "capture is not owning after renewal and release");
            auto write = context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
            rejects(IndexGenerationFailure::InvalidInput, [&] {
                (void)capture(store, write, d, {1, 0});
            });
            write.rollback();
            store.activate("identical", d);
        }
        auto alternative = d; alternative.model_id = "alternative-model"; alternative.metric = "negative_squared_l2";
        store.begin("alternative", alternative, 2);
        store.append("alternative", {{a, 1, {0, 0}}, {b, 1, {1, 0}}}); store.complete("alternative");
        store.set_before_activation_commit_hook_for_testing([] { throw std::runtime_error("injected commit fault"); });
        bool injected = false;
        try { store.activate("alternative", alternative); } catch(const std::runtime_error&) { injected = true; }
        expect(injected && store.pin(d).generation_id() == "identical", "activation fault advanced pointer");
        store.set_before_activation_commit_hook_for_testing({}); store.activate("alternative", alternative);
        expect(store.query(store.pin(alternative), d.scope_id, {1, 0}, 1, allow).front().unit.id == b,
               "negative L2 golden mismatch");
        {
            auto t0 = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            rejects(IndexGenerationFailure::Incompatible, [&] {
                (void)capture(store, t0, alternative, {1, 0});
            });
        }
        expect(pinned->generation_id() == "first" && store.query(*pinned, d.scope_id, {1, 0}, 1, allow).front().unit.id == a,
               "activation changed pinned generation");
        store.activate("first", d);
        expect(snapshot(context, cas) == canonical, "lifecycle mutated canonical logical records/CAS");
    }
    pinned.reset();
    {
        auto context = MdbxStorageContext::open(db.string());
        MdbxExactIndexGenerationStore store(context, "test");
        auto first = store.pin(d); expect(first.generation_id() == "first", "reopen lost active generation");
        check_generation_budget(context, store, d, a);
        store.begin("retained-rebuild", d, first.size());
        store.append("retained-rebuild", first.retained_inputs()); store.complete("retained-rebuild");
        store.activate("retained-rebuild", d);
        expect(store.pin(d).source_frontier() == first.source_frontier(), "retained-input rebuild changed frontier");
        store.activate("first", d);
        rejects(IndexGenerationFailure::Incomplete, [&] { store.activate("wrong-scope", d); });
        expect(store.pin(d).generation_id() == "first", "failed activation changed selected generation");
        mdbxc::KeyValueTable<std::string, std::string> rows(context->connection(), "agent_memory_exact_index_generations");
        const auto original = rows.find(row_key("first")); expect(original.has_value(), "missing persisted test row");
        rows.insert_or_assign(row_key("first"), std::string("corrupt"));
        rejects(IndexGenerationFailure::Corrupt, [&] { (void)store.pin(d); });
        rejects(IndexGenerationFailure::Corrupt, [&] { store.activate("first", d); });
        rows.insert_or_assign(row_key("first"), *original);
        for(std::uint32_t bits : {0x7fc00000U, 0x7f800000U, 0xff800000U}) {
            auto nonfinite = *original;
            expect(nonfinite.size() >= 8, "retained FP32 payload is missing");
            for(unsigned i = 0; i < 4; ++i)
                nonfinite[nonfinite.size() - 4 + i] = static_cast<char>((bits >> (8U * i)) & 255U);
            rows.insert_or_assign(row_key("first"), nonfinite);
            rejects(IndexGenerationFailure::Corrupt, [&] { (void)store.pin(d); });
            rejects(IndexGenerationFailure::Corrupt, [&] { store.activate("first", d); });
        }
        rows.insert_or_assign(row_key("first"), *original);
        expect(rows.erase(row_key("first")), "retained row deletion failed");
        rejects(IndexGenerationFailure::Corrupt, [&] { (void)store.pin(d); });
        rejects(IndexGenerationFailure::Corrupt, [&] { store.activate("first", d); });
        rows.insert_or_assign(row_key("first"), *original);
        auto corrupted = *original; corrupted.back() ^= 1; rows.insert_or_assign(row_key("first"), corrupted);
        rejects(IndexGenerationFailure::Corrupt, [&] { (void)store.pin(d); });
        {
            auto t0 = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            rejects(IndexGenerationFailure::Corrupt, [&] {
                (void)capture(store, t0, d, {1, 0});
            });
        }
        rows.insert_or_assign(row_key("first"), *original);
        expect(snapshot(context, cas) == canonical, "fault paths mutated canonical logical records/CAS");
        MdbxResourceManifestStorageOptions m; m.context = context; MdbxResourceManifestStorage manifests(m);
        const auto manifest_a = manifests.find_manifest(ResourceId{"resource:a"});
        expect(manifest_a.has_value(), "missing source manifest for pinned admission control");
        {
            auto t0 = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            write_while_pinned(t0, [&] {
                expect(manifests.erase_manifest(ResourceId{"resource:a"}), "pinned-control source deletion failed");
            });
            const auto prior = capture(store, t0, d, {1, 0});
            expect(prior.generation_id == "first" && prior.canonically_admitted.size() == 2 &&
                   prior.canonically_admitted[0].unit.id == a && prior.canonically_admitted[0].unit.revision == 1,
                   "reopened capture did not use the caller snapshot for canonical admission");
            t0.commit();
            t0.begin();
            const auto current = capture(store, t0, d, {1, 0});
            expect(current.generation_id == "first" && current.retained_count == 2 &&
                   current.canonically_admitted.size() == 1 && current.canonically_admitted[0].unit.id == b,
                   "renewed capture returned a stale source or confused retention with admission");
            t0.commit();
        }
        manifests.upsert_manifest(*manifest_a);
        import(context, cas, d.scope_id, "resource:a", "# Alpha revision two\n\nNew retained source.\n", 2);
        const auto after_update = store.query(first, d.scope_id, {1, 0}, 8, allow);
        for(const auto& hit : after_update) expect(hit.unit.id != a, "A@1 survived A@2 publication");
        {
            auto t0 = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            const auto admitted = capture(store, t0, d, {1, 0});
            expect(admitted.retained_count == 2 && admitted.canonically_admitted.size() == 1 &&
                   admitted.canonically_admitted.front().unit.id == b,
                   "capture kept replaced source or treated retention as current admission");
        }
        rejects(IndexGenerationFailure::StaleBinding, [&] { store.activate("first", d); });
        const auto original_manifest = manifests.find_manifest(ResourceId{"resource:b"});
        expect(original_manifest.has_value(), "missing source manifest");
        expect(manifests.erase_manifest(ResourceId{"resource:b"}), "source manifest deletion failed");
        expect(store.query(first, d.scope_id, {1, 0}, 8, allow).empty(), "deleted source remained admissible");
        manifests.upsert_manifest(*original_manifest);
        expect(store.query(first, d.scope_id, {1, 0}, 8, allow).size() == 1, "source restore did not restore admission");
        MdbxKnowledgeUnitStoreOptions u; u.context = context; MdbxKnowledgeUnitStore units(u);
        KnowledgeUnitMutablePatch patch; patch.lifecycle_state = KnowledgeUnitLifecycleState::Deprecated;
        (void)units.update_mutable_fields(b, patch);
        expect(store.query(first, d.scope_id, {1, 0}, 8, allow).empty(), "inactive unit remained admissible");
        expect(units.erase(b), "failed to erase source unit");
        expect(store.query(first, d.scope_id, {1, 0}, 8, allow).empty(), "erased unit remained admissible");
        std::cout << "PASS controls=" << controls << " canonical_snapshot_sha256=" << hash(canonical) << '\n';
    }
    const char* keep_test_data = std::getenv("AGENT_MEMORY_KEEP_EXACT_GENERATION_TEST_DATA");
    if(!keep_test_data || std::string(keep_test_data) != "1") {
        std::error_code cleanup_error;
        std::filesystem::remove_all(path, cleanup_error);
        if(cleanup_error) throw std::system_error(cleanup_error, "failed to remove exact-generation test data");
    }
    return 0;
} catch(const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
