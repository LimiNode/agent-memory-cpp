#include <agent_memory/infrastructure/mdbx/MdbxPopulationInternal.hpp>
#include <agent_memory/domain/Sha256.hpp>
#ifdef AGENT_MEMORY_TEST_COMPACT_DIRECTORY
#include <agent_memory/infrastructure/mdbx/MdbxCompactDirectoryInternal.hpp>
#endif
#include <agent_memory/infrastructure/mdbx/MdbxResourceImporter.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxRawMarkdownProductIngestion.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxProjectionStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceManifestStorage.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceArtifactBindingStore.hpp>

#include <mdbx_containers/common/Config.hpp>

#include <chrono>
#include <future>
#include <cstdlib>
#include <utility>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <algorithm>

using namespace agent_memory;
using namespace agent_memory::population;

namespace {

void require(bool ok, const char* msg) {
    if(!ok) throw std::runtime_error(msg);
}

template<class Fn>
void refuse(Fn f) {
    try { f(); } catch(const std::exception&) { return; }
    throw std::runtime_error("invalid operation accepted");
}

struct Scratch {
    std::filesystem::path dir;
    Scratch() {
        dir = std::filesystem::temp_directory_path() / ("managed_population_" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        require(std::filesystem::create_directory(dir), "unique scratch");
    }
    std::string path() const { return (dir / "directory.db").string(); }
    ~Scratch() {
        std::error_code ec;
        std::filesystem::remove(dir / "directory.db", ec);
        std::filesystem::remove(dir / "directory.db-lck", ec);
        std::filesystem::remove_all(dir / "cas", ec);
        std::filesystem::remove(dir, ec);
    }
};


using Mode = mdbxc::TransactionMode;
const ScopeId a{"alpha"}, b{"beta"};

KnowledgeUnitCreateRequest request(const ScopeId& scope, Seq id) {
    KnowledgeUnitCreateRequest r;
    r.kind = KnowledgeUnitKind::Chunk;
    r.scope_id = scope;
    r.primary_text = "qualified source " + std::to_string(id);
    r.display_text = r.primary_text;
    SourceRefSummary source;
    source.resource_id = ResourceId{"resource:manual"};
    ResourceBodyDigest digest;
    digest.bytes = sha256("article");
    source.resource_revision = ResourceRevisionRef{source.resource_id, 7, digest};
    source.uri = "https://example.test/knowledge";
    source.confidence = 0.9;
    source.preview = "qualified";
    source.excerpt = TextRange{0, 9};
    source.quote_hash = compute_quote_hash(source.preview);
    r.sources.push_back(source);
    r.created_at_ms = r.observed_at_ms = 1;
    r.content_hash_recipe_version = 2;
    r.content_hash = compute_chunk_content_hash(r.scope_id, r.primary_text, r.sources, 2);
    return r;
}

MdbxKnowledgeUnitStoreOptions options(const std::shared_ptr<MdbxStorageContext>& ctx) {
    MdbxKnowledgeUnitStoreOptions o;
    o.context = ctx;
    o.table_prefix = "trial";
    return o;
}

void approval_origin() {
    Scratch first, second;
    const auto publish = [&](const std::shared_ptr<MdbxStorageContext>& ctx, Population& pop) {
        MdbxKnowledgeUnitStore store(options(ctx));
        auto unit = store.create_or_get_unit(request(a, 1));
        bool done = false;
        pop.bootstrap(1, {a}, [&]() -> std::optional<KnowledgeUnitEnvelope> {
            if(done) return std::nullopt;
            done = true;
            return unit;
        });
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        return pop.current(a, 1, tx, budget);
    };
    auto left = MdbxStorageContext::open(first.path());
    auto right = MdbxStorageContext::open(second.path());
    Population origin(left, "trial"), replica(right, "trial");
    const auto from_left = publish(left, origin);
    const auto from_right = publish(right, replica);
    require(from_left.root == from_right.root && from_left.generation == from_right.generation,
            "replica control needs equal evidence");
    auto tx = right->connection()->transaction(Mode::READ_ONLY);
    mdbxc::ReadBudget budget({});
    const auto id = KnowledgeUnitId{1};
    require(replica.member(from_right, a, id, tx, budget).has_value(), "lost local member");
    refuse([&] { (void)replica.member(from_left, a, id, tx, budget); });
}

void controls() {
    Scratch disk;
    auto ctx = MdbxStorageContext::open(disk.path());
    MdbxKnowledgeUnitStore store(options(ctx));
    Population pop(ctx, "trial");
    Table other(ctx->connection(), "out_of_contract");
    auto rows = store.create_or_get_units({request(a, 1), request(a, 2), request(b, 3)});
    const auto init = [&](Seq incarnation, std::vector<KnowledgeUnitEnvelope> input) {
        std::size_t next = 0;
        return pop.bootstrap(incarnation, {a, b}, [&]() -> std::optional<KnowledgeUnitEnvelope> {
            if(next == input.size()) return std::nullopt;
            return input[next++];
        });
    };
    const auto stamp = [&](const ScopeId& scope, Seq incarnation = 5) {
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({256, 256, 4, 1024, 4});
        return pop.current(scope, incarnation, tx, budget);
    };
    refuse([&] { init(1, {rows[0], rows[2]}); });
    refuse([&] { init(2, {rows[1], rows[1], rows[2]}); });
    auto substitution = rows;
    substitution[1].id = KnowledgeUnitId{51};
    refuse([&] { init(3, substitution); });
    substitution = rows;
    ++substitution[1].revision;
    refuse([&] { init(4, substitution); });
    init(5, rows);
    const auto first = stamp(a);
    require(first.count == 2, "wrong census");
    refuse([&] { (void)stamp(a, 3); });
    const auto unrelated = store.create_or_get_unit(request(b, 4));
    require(stamp(a).sequence == first.sequence, "unrelated mutation");
    refuse([&] { (void)stamp(b); });
    const auto added = store.create_or_get_unit(request(a, 5));
    require(store.erase(rows[1].id), "erase");
    refuse([&] { (void)stamp(a); });
    require(pop.advance(a, 5, 1) == 1, "partial advance");
    refuse([&] { (void)stamp(a); });
    require(pop.advance(a, 5, 8) == 1, "missing event");
    auto now = stamp(a);
    require(now.sequence == first.sequence + 2 && now.root != first.root &&
            now.count == first.count, "same count substitution");
    const auto member = [&](const Stamp& approved, KnowledgeUnitId id) {
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        return pop.member(approved, a, id, tx, budget);
    };
    require(!member(now, rows[1].id) && member(now, added.id).has_value(), "mask");
    refuse([&] { (void)member(first, rows[0].id); });
    KnowledgeUnitMutablePatch patch;
    patch.display_text = "revision two";
    auto edited = store.update_mutable_fields(added.id, patch);
    require(edited.revision == 2 && pop.advance(a, 5, 1) == 1, "replace");
    require(member(stamp(a), added.id).value().revision == 2, "stale after replace");
    patch.lifecycle_state = KnowledgeUnitLifecycleState::Deprecated;
    edited = store.update_mutable_fields(added.id, patch);
    pop.advance(a, 5, 1);
    require(!member(stamp(a), added.id), "stale after lifecycle");
    require(pop.compact(a, 5, 2) == 2, "bounded compaction");
    require(!member(stamp(a), added.id) && !member(stamp(a), rows[1].id), "resurrection");
    const auto old = stamp(a);
    const auto transient = store.create_or_get_unit(request(a, 999));
    require(store.erase(transient.id), "ABA erase");
    pop.advance(a, 5, 2);
    require(stamp(a).root == old.root && stamp(a).sequence > old.sequence, "lost ABA");
    refuse([&] { (void)member(old, rows[0].id); });
    other.insert_or_assign("raw", "change");
    const auto sixth = store.create_or_get_unit(request(b, 6));
    refuse([&] { (void)stamp(a); });
    refuse([&] { init(5, rows); });
    init(6, {rows[0], rows[2], unrelated, sixth});
    require(stamp(a, 6).count == 1, "recovery");

    // A nonparticipating writer changes an unselected active primary
    // without changing its ID, scope, revision or the population count.
    // A later cooperating writer in beta cannot certify the old alpha.
    const auto second = store.create_or_get_unit(request(a, 7));
    require(pop.advance(a, 6, 1) == 1, "other member missing");
    const auto approved = stamp(a, 6);
    require(approved.count == 2 && member(approved, rows[0].id), "selected member missing");
    Table primary(ctx->connection(), "trial_knowledge_units");
    auto replacement = second;
    replacement.observed_at_ms = 9;
    primary.insert_or_assign(std::to_string(second.id.value()),
                             MdbxKnowledgeUnitStore::encode_envelope_payload(replacement));
    require(store.find(second.id).value().observed_at_ms == 9, "primary did not change");
    refuse([&] { (void)member(approved, rows[0].id); });
    const auto eighth = store.create_or_get_unit(request(b, 8));
    refuse([&] { (void)stamp(a, 6); });
    refuse([&] { (void)pop.advance(b, 6, 1); });
    refuse([&] { init(7, {rows[0], second, rows[2], unrelated, sixth, eighth}); });
    refuse([&] { init(7, {rows[0], replacement, rows[2], unrelated, sixth, eighth}); });
    init(8, {rows[0], replacement, rows[2], unrelated, sixth, eighth});
    const auto recovered = stamp(a, 8);
    require(recovered.count == approved.count && member(recovered, rows[0].id) &&
            member(recovered, second.id).value().observed_at_ms == 9, "wrong audited payload");
    refuse([&] { (void)member(approved, rows[0].id); });
}

void batch_predecessor() {
    Scratch disk;
    auto ctx = MdbxStorageContext::open(disk.path());
    MdbxKnowledgeUnitStore units(options(ctx));
    Population pop(ctx, "trial");
    Table other(ctx->connection(), "out_of_contract");
    const auto one = units.create_or_get_unit(request(a, 1));
    bool sent = false;
    pop.bootstrap(1, {a, b}, [&]() -> std::optional<KnowledgeUnitEnvelope> {
        if(std::exchange(sent, true)) return std::nullopt;
        return one;
    });
    auto before = [&](const ScopeId& scope) {
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        return pop.current(scope, 1, tx, budget);
    };
    auto invalid = request(b, 3);
    invalid.primary_text = "different content hash";
    refuse([&] { (void)units.create_or_get_units({request(a, 2), invalid}); });
    require(before(a).count == 1 && before(a).sequence == 0 && before(b).count == 0 &&
            !units.find(KnowledgeUnitId{2}), "partial batch or witness");
    const auto added = units.create_or_get_units(
        {request(a, 1), request(a, 2), request(b, 3), request(a, 2), request(a, 4)});
    require(added.size() == 5 && added[0].id == one.id && added[1].id == added[3].id,
            "batch replay");
    require(pop.advance(a, 1, 8) == 2 && before(a).sequence == 2 && before(a).count == 3,
            "batched events");
    refuse([&] { (void)before(b); });
    require(pop.advance(b, 1, 8) == 1 && before(b).sequence == 1 && before(b).count == 1,
            "wrong scope state");
    other.insert_or_assign("unrelated", "gap");
    (void)units.create_or_get_units({request(a, 5), request(b, 6), request(a, 7)});
    refuse([&] { (void)before(a); });
    refuse([&] { (void)before(b); });
    refuse([&] { (void)pop.advance(b, 1, 8); });
}

void writer_matrix() {
    Scratch disk;
    auto ctx = MdbxStorageContext::open(disk.path());
    MdbxKnowledgeUnitStore units(options(ctx));
    Population pop(ctx, "trial");
    MdbxResourceImporterOptions importer_options;
    importer_options.context = ctx;
    importer_options.table_prefix = "trial";
    importer_options.publication_profile = ResourceImportPublicationProfile::LexicalWithRawAndOriginalProjections;
    bool interrupt = false;
    importer_options.fault_injector = [&](ResourceImporterFaultPoint point) {
        if(interrupt && point == ResourceImporterFaultPoint::AfterRawUnitPublication)
            throw std::runtime_error("interrupted import");
    };
    MdbxResourceImporter importer(importer_options);
    MdbxProjectionStoreOptions po;
    po.context = ctx;
    po.table_prefix = "trial";
    MdbxProjectionStore projections(po);
    MdbxResourceManifestStorageOptions mo;
    mo.context = ctx;
    mo.table_prefix = "trial";
    MdbxResourceManifestStorage manifests(mo);
    MdbxResourceArtifactBindingStoreOptions bo;
    bo.context = ctx;
    bo.table_prefix = "trial";
    MdbxResourceArtifactBindingStore bindings(bo);
    Seq epoch = 0;
    std::vector<KnowledgeUnitEnvelope> input;
    const auto current = [&] {
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        return pop.current(a, epoch, tx, budget);
    };
    const auto recover = [&] {
        std::size_t next = 0;
        pop.bootstrap(++epoch, {a}, [&]() -> std::optional<KnowledgeUnitEnvelope> {
            if(next == input.size()) return std::nullopt;
            return input[next++];
        });
        require(current().count == input.size(), "wrong audited count");
    };
    recover();
    ObservedResource source;
    source.scope_id = a;
    source.resource_id = ResourceId{"resource:import"};
    source.source_uri = "https://example.test/article";
    source.utf8_body = "canonical source in a real import";
    const auto imported = importer.import(source);
    require(imported.revision.body_digest && manifests.find_manifest(source.resource_id), "import failed");
    refuse(current);
    const auto unit = units.find(KnowledgeUnitId{1});
    require(unit && unit->primary_text == source.utf8_body, "raw publication");
    input.push_back(*unit);
    recover();
    units.upsert(*unit);
    require(current().sequence == 0, "idempotent upsert disturbed coverage");
    const auto projection = projections.list(a, unit->id, ProjectionKind::Original).at(0);
    require(projections.delete_revision(a, unit->id, projection.kind,
        projection.version.projection_revision), "projection erase");
    refuse(current);
    recover();
    projections.put(projection);
    refuse(current);
    recover();
    bindings.put({*unit->sources.front().resource_revision, SourceRevisionId{"src"}, ArtifactBindingId{"bind"}});
    refuse(current);
    recover();
    const auto manifest = manifests.find_manifest(source.resource_id).value();
    require(manifests.erase_manifest(source.resource_id), "manifest erase");
    refuse(current);
    recover();
    manifests.upsert_manifest(manifest);
    refuse(current);
    recover();
    interrupt = true;
    source.utf8_body = "another revision";
    refuse([&] { (void)importer.import(source); });
    require(units.find(KnowledgeUnitId{2}).has_value(), "did not interrupt after guarded unit publication");
    refuse(current);
}

void selective_open() {
    Scratch disk;
    const auto context = MdbxStorageContext::open(disk.path());
    MdbxKnowledgeUnitStore units(options(context));
    RawMarkdownProductIngestionOptions config;
    config.context = context;
    config.table_prefix = "trial";
    config.raw_cas_root = disk.dir / "cas";
    const std::string body = "# Witness\n\nOnly the chosen exact source.";
    MdbxRawMarkdownProductIngestion product(config);
    const auto published = product.import(ObservedResource{
        a, ResourceId{"resource:approved"}, "https://example.test/one.md", body,
        SourceTextOrigin::OriginalText, std::nullopt, 1
    }, 1);
    require(published.status == RawMarkdownProductImportStatus::Published && published.resource &&
            published.resource->raw_units.size() == 1, "raw publication");
    const auto id = published.resource->raw_units.front();
    auto input = units.find(id);
    const auto revision = input.value().revision;
    MdbxAuthoritativeArticleHydrationOptions source;
    source.context = context;
    source.table_prefix = config.table_prefix;
    source.raw_cas_root = config.raw_cas_root;
    source.expected_manifest_schema_id = "agent_memory.m0_resource_importer.raw_chunks_original@trial";
    source.max_range_bytes = source.max_verified_cas_bytes = body.size();
    Population pop(context, "trial");
    pop.bootstrap(1, {a, b}, [&] { return std::exchange(input, std::nullopt); });
    const auto now = [&] {
        auto tx = context->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        return pop.current(a, 1, tx, budget);
    };
    auto approved = now();
    std::size_t grants = 0;
    bool deny = false, revoke = false;
    Seq edit = 0;
    std::optional<KnowledgeUnitEnvelope> parent;
    const auto access = [&](const ScopeId& scope, KnowledgeUnitId unit, Seq rev) {
        ++grants;
        if(grants == 2 && edit)
            parent = units.create_or_get_unit(request(edit == 1 ? a : b, edit + 42));
        return !deny && !(revoke && grants == 2) && scope == a && id == unit && revision == rev;
    };
    const auto load = [&] {
        grants = 0;
        mdbxc::ReadBudget budget({});
        return pop.open_original(approved, a, id, revision, source, access, budget);
    };
    {
        Population reopened(context, "trial");
        mdbxc::ReadBudget budget({});
        refuse([&] { (void)reopened.open_original(approved, a, id, revision, source, access, budget); });
        require(!grants && !budget.usage().probes, "foreign approval reached policy or discovery");
        refuse([&] { (void)pop.open_original(approved, b, id, revision, source, access, budget); });
        require(!grants && !budget.usage().probes, "wrong scope reached policy or discovery");
        auto tx = context->connection()->transaction(Mode::READ_ONLY);
        refuse([&] { (void)reopened.member(approved, a, id, tx, budget); });
        refuse([&] { (void)pop.member(approved, b, id, tx, budget); });
        require(!budget.usage().probes, "misdirected stamp charged a read");
        require(pop.member(approved, a, id, tx, budget).has_value(), "valid stamp was consumed");
    }
    require(load() == body && grants == 2, "wrong selective source");
    deny = true;
    refuse(load);
    require(grants == 1, "denial after source discovery");
    deny = false;
    revoke = true;
    refuse(load);
    require(grants == 2, "missing final grant");
    revoke = false;
    --source.max_verified_cas_bytes;
    refuse(load);
    ++source.max_verified_cas_bytes;
    source.table_prefix = "other";
    refuse(load);
    source.table_prefix = "trial";
    source.max_verified_cas_bytes = 64U * 1024U * 1024U + 1U;
    refuse(load);
    require(!grants, "oversize budget reached policy");
    source.max_verified_cas_bytes = body.size();
    source.max_range_bytes = 65537;
    refuse(load);
    require(!grants, "oversize range reached policy");
    source.max_range_bytes = body.size();
    ++source.expected_manifest_schema_version;
    refuse(load);
    require(!grants, "unsupported version reached policy");
    --source.expected_manifest_schema_version;
    source.expected_manifest_schema_id += "-other";
    refuse(load);
    require(!grants, "unsupported recipe reached policy");
    source.expected_manifest_schema_id.resize(source.expected_manifest_schema_id.size() - 6);
    edit = 2;
    require(load() == body, "covered unrelated update invalidated scope");
    edit = 1;
    refuse(load);
    require(grants == 2 && pop.advance(a, 1, 1) == 1, "missing concurrent edit");
    edit = 0;
    refuse(load);
    approved = now();
    require(approved.count == 2 && load() == body, "repeated discovery after catch-up");

    // Simulate a restore with an additional source dependency. Re-audit both
    // records so the rejection cannot be explained by a stale scope fence.
    auto child = units.find(id).value();
    require(parent && parent->scope_id == a && parent->id != id, "missing other owner");
    require(single_original(child), "original not admitted");
    auto unresolved = child;
    unresolved.sources.front().resource_revision->generation = 0;
    unresolved.content_hash = compute_chunk_content_hash(
        unresolved.scope_id, unresolved.primary_text, unresolved.sources, 2);
    require(!single_original(unresolved), "missing generation admitted for scoring");
    child.sources.front().text_origin = SourceTextOrigin::DerivedExtraction;
    require(!single_original(child), "extraction admitted as original");
    child.sources.front().text_origin = SourceTextOrigin::OriginalText;
    child.derived_from = parent->id;
    Table primary(context->connection(), "trial_knowledge_units");
    primary.insert_or_assign(std::to_string(id.value()),
                             MdbxKnowledgeUnitStore::encode_envelope_payload(child));
    refuse(now);
    auto restored = units.find(id);
    require(restored && restored->derived_from == parent->id, "missing source dependency");
    pop.bootstrap(2, {a}, [&] {
        return restored ? std::exchange(restored, std::nullopt) : std::exchange(parent, std::nullopt);
    });
    {
        auto tx = context->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        approved = pop.current(a, 2, tx, budget);
        const auto covered = pop.member(approved, a, id, tx, budget);
        require(approved.count == 2 && covered && covered->derived_from == child.derived_from &&
                !single_original(*covered),
                "dependent record disappeared from coverage");
    }
    const auto refuse_source = [&] {
        try { (void)load(); }
        catch(const std::runtime_error& e) {
            require(std::string(e.what()) == "not a single original" && grants == 1, "wrong refusal");
            return;
        }
        throw std::runtime_error("one grant disclosed an unsupported chunk");
    };
    refuse_source();

    // The M0 decoder accepts this hash-consistent row. Keep it in the
    // census, but do not score or hydrate an unassigned generation.
    primary.insert_or_assign(std::to_string(id.value()),
                             MdbxKnowledgeUnitStore::encode_envelope_payload(unresolved));
    auto other = units.find(*child.derived_from);
    restored = units.find(id);
    pop.bootstrap(3, {a}, [&] {
        return restored ? std::exchange(restored, std::nullopt) : std::exchange(other, std::nullopt);
    });
    {
        auto tx = context->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        approved = pop.current(a, 3, tx, budget);
        const auto covered = pop.member(approved, a, id, tx, budget);
        require(approved.count == 2 && covered && !covered->derived_from &&
                covered->sources.front().resource_revision->generation == 0 &&
                !single_original(*covered), "unresolved row not counted or admitted for scoring");
    }
    refuse_source();
}

void reservation_conflict() {
    Scratch disk;
    auto ctx = MdbxStorageContext::open(disk.path());
    MdbxKnowledgeUnitStore units(options(ctx));
    Population pop(ctx, "trial");
    const auto old = units.create_or_get_unit(request(a, 1));
    bool intervened = false;
    refuse([&] {
        pop.bootstrap(9, {a}, [&]() -> std::optional<KnowledgeUnitEnvelope> {
            if(intervened) return std::nullopt;
            // An input producer is allowed to use the store. Its write must
            // succeed, but it invalidates this generation's earlier census.
            const auto next = units.create_or_get_unit(request(a, 2));
            intervened = next.id == KnowledgeUnitId{2};
            require(intervened, "producer write");
            return old;
        });
    });
    require(intervened && units.find(KnowledgeUnitId{2}), "writer held across producer");
    auto rebuild = [&](Seq incarnation) {
        Seq i = 0;
        return pop.bootstrap(incarnation, {a}, [&]() -> std::optional<KnowledgeUnitEnvelope> {
            if(++i > 2) return std::nullopt;
            return units.find(KnowledgeUnitId{i});
        });
    };
    refuse([&] { (void)rebuild(8); });
    refuse([&] { (void)rebuild(9); });
    require(rebuild(10).indexed == 2, "fresh rebuild");
}

std::shared_ptr<MdbxStorageContext> fixed_mapping(const std::string& path) {
    // On Windows a mapping resize needs all local readers to drain.
    // Exercise snapshot isolation within a pre-sized environment.
    mdbxc::Config config;
    config.pathname = path;
    config.relative_to_exe = false;
    config.no_subdir = true;
    config.max_dbs = kDefaultMdbxMaxDbs;
    config.size_now = config.size_lower = 16 * 1024 * 1024;
    return MdbxStorageContext::attach(mdbxc::Connection::create(config));
}

template<class F>
void while_pinned(mdbxc::Transaction& pinned, F publish) {
    std::exception_ptr failure;
    std::promise<void> done;
    auto finished = done.get_future();
    std::thread writer([&] {
        try {
            publish();
        } catch(...) { failure = std::current_exception(); }
        done.set_value();
    });
    if(finished.wait_for(std::chrono::seconds(90)) != std::future_status::ready) {
        pinned.commit();
        writer.join();
        throw std::runtime_error("writer stalled while snapshot pinned");
    }
    writer.join();
    if(failure) std::rethrow_exception(failure);
}

#ifdef AGENT_MEMORY_TEST_COMPACT_DIRECTORY
// A deliberately small host-side qualification: the one ordinal is
// bound to the exact primary envelope, not merely to a directory epoch.
// A second, verified publication is not interchangeable with that binding.
void population_first() {
    namespace dir = agent_memory::compact_directory;
    Scratch disk;
    const dir::Layout layout{sha256("by-envelope"), sha256("db"), 1, 4,
        {{sha256("sha256"), 32, 1}, {sha256("marker"), 1, 1}}};
    const auto code = [](const KnowledgeUnitEnvelope& u) {
        const auto digest = sha256(MdbxKnowledgeUnitStore::encode_envelope_payload(u));
        return std::string(reinterpret_cast<const char*>(digest.data()), digest.size());
    };
    const auto seed = [](Population& pop, Seq epoch, const KnowledgeUnitEnvelope& u) {
        bool sent = false;
        pop.bootstrap(epoch, {a}, [&]() -> std::optional<KnowledgeUnitEnvelope> {
            if(std::exchange(sent, true)) return std::nullopt;
            return u;
        });
    };
    dir::Work work;
    dir::Seal staged{};
    std::optional<dir::Certificate> orphan;
    const auto id = KnowledgeUnitId{1};
    {
        const auto ctx = fixed_mapping(disk.path());
        MdbxKnowledgeUnitStore units(options(ctx));
        Population pop(ctx, "trial");
        dir::Directory directory(ctx, "trial", layout);
        const auto unit = units.create_or_get_unit(request(a, 1));
        require(unit.id == id, "unexpected ordinal binding");
        seed(pop, 1, unit);
        const auto rows = [&](auto layer, auto) { return layer ? std::string("x") : code(unit); };
        staged = directory.stage(rows, work);
        orphan.emplace(directory.certify(staged, rows, work));
        // Interrupted before activation: neither layer supplies a usable pair.
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        refuse([&] { (void)pop.current(a, 1, tx, budget); });
        refuse([&] { (void)directory.read(tx, staged, 0, {0}, budget, work); });
    }
    const auto ctx = fixed_mapping(disk.path());
    MdbxKnowledgeUnitStore units(options(ctx));
    Population pop(ctx, "trial");
    dir::Directory directory(ctx, "trial", layout);
    const auto original = units.find(id).value();
    refuse([&] { (void)directory.activate(*orphan); });
    const auto proof = directory.certify(staged, [&](auto layer, auto) {
        return layer ? std::string("x") : code(original);
    }, work);
    const auto first = directory.activate(proof);
    // Even an aborted second layer must leave no surviving first-layer edit.
    dir::Work aborted;
    refuse([&] { directory.replace(first, 0, {std::string(32, 'z'), ""}, aborted); });
    require(aborted.writes > 0, "rollback never reached first layer");
    seed(pop, 2, original);
    dir::Cache cache(4096);
    const auto check = [&](const auto& tx, const Stamp& stamp, const dir::Seal& seal) {
        mdbxc::ReadBudget budget({});
        const auto row = pop.member(stamp, a, id, tx, budget);
        require(row && stamp.count == 1, "missing or extra member");
        require(directory.read(tx, seal, 0, {0}, budget, work, &cache) == code(*row) &&
                directory.read(tx, seal, 1, {0}, budget, work, &cache) == "x",
                "unbound code");
    };
    mdbxc::ReadBudget budget({});
    auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
    const auto before = pop.current(a, 2, tx, budget);
    check(tx, before, first);
    while_pinned(tx, [&] {
        KnowledgeUnitMutablePatch patch;
        patch.display_text = "revision two";
        require(units.update_mutable_fields(id, patch).revision == 2, "edit");
    });
    check(tx, before, first);
    tx.commit();
    tx.begin();
    refuse([&] { (void)pop.current(a, 2, tx, budget); });
    tx.commit();
    require(pop.advance(a, 2, 1) == 1, "journal replay");
    // The dangerous case: both stores are readable on the SAME snapshot
    // but the old code no longer authenticates the revised member.
    tx.begin();
    const auto changed = pop.current(a, 2, tx, budget);
    const auto revised = pop.member(changed, a, id, tx, budget).value();
    require(revised.revision == 2 && changed.root != before.root &&
            directory.read(tx, first, 0, {0}, budget, work) == code(original),
            "control needs two separately valid observations");
    refuse([&] { check(tx, before, first); });
    refuse([&] { check(tx, changed, first); });
    tx.commit();
    refuse([&] { directory.replace(first, 0, {code(revised), "x"}, work); });
    const auto renewed = directory.revalidate(first, work);
    const auto second = directory.replace(renewed, 0, {code(revised), "x"}, work);
    tx.begin();
    refuse([&] { check(tx, changed, second); });
    tx.commit();
    seed(pop, 3, revised);
    tx.begin();
    const auto final = pop.current(a, 3, tx, budget);
    check(tx, final, second);
    refuse([&] { check(tx, final, first); });
    while_pinned(tx, [&] {
        require(units.erase(id) && pop.advance(a, 3, 1) == 1, "deletion replay");
    });
    check(tx, final, second);
    tx.commit();
    tx.begin();
    const auto empty = pop.current(a, 3, tx, budget);
    require(!empty.count && !pop.member(empty, a, id, tx, budget), "stale after deletion");
    refuse([&] { check(tx, final, second); });
    refuse([&] { check(tx, empty, second); });
}

void independent_publication() {
    Scratch disk;
    const auto ctx = fixed_mapping(disk.path());
    MdbxKnowledgeUnitStore units(options(ctx));
    Population pop(ctx, "trial");
    namespace dir = agent_memory::compact_directory;
    dir::Directory directory(ctx, "trial", {sha256("codes"), sha256("db"), 1, 2,
        {{sha256("recipe"), 4, 2}}});
    const auto old = units.create_or_get_unit(request(a, 1));
    dir::Work work;
    const auto stage = directory.stage([](auto, auto) { return "row1"; }, work);
    const auto seal = directory.activate(directory.certify(stage, [](auto, auto) { return "row1"; }, work));
    auto bootstrap = [&](Seq incarnation) {
        bool sent = false;
        pop.bootstrap(incarnation, {a}, [&]() -> std::optional<KnowledgeUnitEnvelope> {
            if(std::exchange(sent, true)) return std::nullopt;
            return old;
        });
    };
    bootstrap(1);
    auto pinned = ctx->connection()->transaction(Mode::READ_ONLY);
    mdbxc::ReadBudget budget({});
    const auto t0 = pop.current(a, 1, pinned, budget);
    dir::Seal updated;
    while_pinned(pinned, [&] {
        // Canonical bootstrap crossed the directory's publication fence.
        refuse([&] { (void)directory.replace(seal, 0, {"row2"}, work); });
        updated = directory.replace(directory.revalidate(seal, work), 0, {"row2"}, work);
    });
    require(directory.read(pinned, seal, 0, {0}, budget, work) == "row1" &&
            pop.member(t0, a, old.id, pinned, budget).has_value(), "mixed old snapshot");
    refuse([&] { (void)directory.read(pinned, updated, 0, {0}, budget, work); });
    pinned.commit();
    auto next = ctx->connection()->transaction(Mode::READ_ONLY);
    require(directory.read(next, updated, 0, {0}, budget, work) == "row2", "lost new code");
    refuse([&] { (void)directory.read(next, seal, 0, {0}, budget, work); });
    refuse([&] { (void)pop.current(a, 1, next, budget); });
    refuse([&] { (void)pop.member(t0, a, old.id, next, budget); });
    next.commit();
    bootstrap(2);
    auto recovered = ctx->connection()->transaction(Mode::READ_ONLY);
    const auto t2 = pop.current(a, 2, recovered, budget);
    require(t2.count == 1, "failed to recover after writer gap");
    refuse([&] { (void)pop.member(t0, a, old.id, recovered, budget); });

    // Revalidation alone publishes a new selector, even without a code edit.
    dir::Seal refreshed;
    while_pinned(recovered, [&] { refreshed = directory.revalidate(updated, work); });
    require(refreshed.publication > updated.publication &&
            refreshed.generation == updated.generation &&
            refreshed.roots.at(0).epoch == updated.roots.at(0).epoch &&
            refreshed.roots.at(0).digest == updated.roots.at(0).digest &&
            directory.read(recovered, updated, 0, {0}, budget, work) == "row2" &&
            pop.member(t2, a, old.id, recovered, budget), "mixed revalidation snapshot");
    recovered.commit();
    const auto gap = [&] {
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        require(directory.read(tx, refreshed, 0, {0}, budget, work) == "row2", "lost revalidation");
        refuse([&] { (void)directory.read(tx, updated, 0, {0}, budget, work); });
        try { (void)pop.current(a, 2, tx, budget); }
        catch(const std::runtime_error& e) {
            if(std::string(e.what()) == "unknown writer or stale incarnation") return;
            throw;
        }
        throw std::runtime_error("revalidation gap was silently bridged");
    };
    gap();
    const auto unrelated = units.create_or_get_unit(request(b, 2));
    require(units.find(unrelated.id).value().scope_id == b, "missing unrelated commit");
    gap();
    refuse([&] { (void)pop.advance(a, 2, 1); });
    bootstrap(3);
    auto fresh = ctx->connection()->transaction(Mode::READ_ONLY);
    const auto t3 = pop.current(a, 3, fresh, budget);
    require(t3.count == 1 && pop.member(t3, a, old.id, fresh, budget) &&
            directory.read(fresh, refreshed, 0, {0}, budget, work) == "row2", "audit after revalidation");
}
#endif

void pinned_overlay() {
    Scratch disk;
    auto ctx = fixed_mapping(disk.path());
    MdbxKnowledgeUnitStore units(options(ctx));
    Population pop(ctx, "trial");
    const auto old = units.create_or_get_unit(request(a, 1));
    bool sent = false;
    pop.bootstrap(1, {a}, [&]() -> std::optional<KnowledgeUnitEnvelope> {
        if(std::exchange(sent, true)) return std::nullopt;
        return old;
    });
    auto pinned = ctx->connection()->transaction(Mode::READ_ONLY);
    mdbxc::ReadBudget budget({});
    const auto t0 = pop.current(a, 1, pinned, budget);
    while_pinned(pinned, [&] {
        auto two = request(a, 2);
        auto three = request(a, 3);
        auto updated = units.create_or_get_units({two, three});
        require(updated.size() == 2, "batch");
        require(units.erase(old.id), "remove");
        require(pop.advance(a, 1, 3) == 3, "missing contiguous suffix");
        require(pop.compact(a, 1, 3) == 3, "base fold");
    });
    require(pop.member(t0, a, old.id, pinned, budget).has_value(), "pinned base was rewritten");
    const std::vector<KnowledgeUnitId> ids{old.id, KnowledgeUnitId{2}, KnowledgeUnitId{3}};
    const auto prior = pop.members(t0, a, ids, pinned, budget);
    require(prior.at(0) && !prior.at(1) && !prior.at(2), "mixed pinned window");
    require(!pop.member(t0, a, KnowledgeUnitId{2}, pinned, budget), "future batch visible at T0");
    pinned.commit();
    refuse([&] { (void)pop.current(a, 1, pinned, budget); });
    auto current = ctx->connection()->transaction(Mode::READ_ONLY);
    const auto t1 = pop.current(a, 1, current, budget);
    require(t1.count == 2 && t1.sequence == 3 &&
            !pop.member(t1, a, old.id, current, budget) &&
            pop.member(t1, a, KnowledgeUnitId{3}, current, budget), "new base");
    refuse([&] { (void)pop.member(t0, a, old.id, current, budget); });
    refuse([&] { (void)pop.members(t0, a, ids, current, budget); });
    const auto rows = pop.members(t1, a, ids, current, budget);
    require(!rows.at(0) && rows.at(1) && rows.at(2), "mixed current window");
    auto mixed = t1;
    mixed.generation = t0.generation;
    refuse([&] { (void)pop.member(mixed, a, KnowledgeUnitId{2}, current, budget); });
}

void crash_case(const std::string& phase, const std::string& path) {
    require(phase == "recover" || phase == "catchup" || phase == "read" ||
            phase == "bootstrap" || phase == "canonical" || phase == "advanced" ||
            phase == "fold" || phase == "backup" || phase == "restore" || phase == "rebuilt",
            "unknown population process phase");
    auto ctx = MdbxStorageContext::open(path);
    MdbxKnowledgeUnitStore units(options(ctx));
    Population pop(ctx, "trial");
    if(phase == "restore" || phase == "rebuilt") {
        const auto first = units.find(KnowledgeUnitId{1});
        require(first && first->primary_text == "qualified source 1" &&
                !units.find(KnowledgeUnitId{2}), "backup did not preserve the earlier cut");
        if(phase == "restore") {
            // A rolled-back catalog can agree with its own rolled-back
            // fence. A restore-aware host requires a fresh incarnation.
            {
                auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
                mdbxc::ReadBudget budget({});
                refuse([&] { (void)pop.current(a, 2, tx, budget); });
            }
            refuse([&] { (void)pop.advance(a, 2, 1); });
            bool sent = false;
            const auto rebuild = [&](Seq incarnation) {
                pop.bootstrap(incarnation, {a}, [&] {
                    return std::exchange(sent, true) ? std::nullopt : first;
                });
            };
            refuse([&] { rebuild(1); });
            require(!sent, "reused incarnation reached the producer");
            rebuild(2);
        }
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        refuse([&] { (void)pop.current(a, 1, tx, budget); });
        const auto now = pop.current(a, 2, tx, budget);
        require(now.sequence == 0 && now.count == 1 &&
                pop.member(now, a, first->id, tx, budget).value().primary_text == first->primary_text &&
                !pop.member(now, a, KnowledgeUnitId{2}, tx, budget), "wrong restored population");
        return;
    }
    if(phase == "recover") {
        require(units.find(KnowledgeUnitId{1}).has_value(), "lost durable canonical owner");
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        refuse([&] { (void)pop.current(a, 1, tx, budget); });
        return;
    }
    if(phase == "catchup" || phase == "read") {
        if(phase == "catchup") {
            {
                auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
                mdbxc::ReadBudget budget({});
                refuse([&] { (void)pop.current(a, 1, tx, budget); });
            }
            require(pop.advance(a, 1, 1) == 1, "lost journal on restart");
        }
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        const auto now = pop.current(a, 1, tx, budget);
        require(now.sequence == 1 && now.count == 2 &&
            pop.member(now, a, KnowledgeUnitId{2}, tx, budget).value().primary_text == "qualified source 2",
            "recovered wrong revision");
        return;
    }
    const auto unit = units.create_or_get_unit(request(a, 1));
    bool sent = false;
    pop.bootstrap(1, {a}, [&]() -> std::optional<KnowledgeUnitEnvelope> {
        if(phase == "bootstrap") std::_Exit(42);
        if(std::exchange(sent, true)) return std::nullopt;
        return unit;
    });
    if(phase == "backup") {
        mdbxc::BackupOptions backup;
        backup.mode = mdbxc::BackupMode::Normal;
        ctx->connection()->backup_to(path + ".normal", backup);
        backup.mode = mdbxc::BackupMode::Compact;
        ctx->connection()->backup_to(path + ".compact", backup);
    }
    require(units.create_or_get_unit(request(a, 2)).id == KnowledgeUnitId{2}, "canonical append");
    if(phase == "canonical") std::_Exit(42);
    require(pop.advance(a, 1, 1) == 1, "lost update");
    if(phase == "backup") return;
    if(phase == "fold") require(pop.compact(a, 1, 1) == 1, "fold");
    std::_Exit(42);
}

using Clock = std::chrono::steady_clock;

double elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count();
}

KnowledgeUnitEnvelope indexed(Seq i, const ScopeId& scope) {
    auto input = request(scope, i);
    KnowledgeUnitEnvelope unit;
    unit.id = KnowledgeUnitId{i};
    unit.scope_id = input.scope_id;
    unit.kind = input.kind;
    unit.primary_text = input.primary_text;
    unit.display_text = input.display_text;
    unit.sources = std::move(input.sources);
    unit.created_at_ms = unit.observed_at_ms = unit.updated_at_ms = 1;
    unit.content_hash = *input.content_hash;
    unit.content_hash_recipe_version = 2;
    unit.priority_weight = input.priority_weight;
    unit.revision = 1;
    return unit;
}

void window_proofs() {
    Scratch disk;
    auto ctx = MdbxStorageContext::open(disk.path());
    MdbxKnowledgeUnitStore store(options(ctx));
    Population pop(ctx, "trial");
    std::vector<KnowledgeUnitId> ids;
    for(Seq first : {1, 129}) {
        std::vector<KnowledgeUnitCreateRequest> inputs;
        for(Seq i = first; i != first + 128; ++i) inputs.push_back(request(a, i));
        for(const auto& row : store.create_or_get_units(std::move(inputs))) ids.push_back(row.id);
    }
    Seq i = 0;
    pop.bootstrap(1, {a}, [&]() -> std::optional<KnowledgeUnitEnvelope> {
        if(i == ids.size()) return std::nullopt;
        return indexed(++i, a);
    });
    auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
    mdbxc::ReadBudget setup({});
    const auto now = pop.current(a, 1, tx, setup);
    mdbxc::ReadBudget work({256, 4096, 6000, 4*1024*1024, 6000});
    for(auto id : ids) require(bool(pop.member(now, a, id, tx, work)), "missing member");
    require(work.usage().probes == 5632, "wrong point cost");
    mdbxc::ReadBudget batch({256, 4096, 804, 4*1024*1024, 804});
    const auto checked = pop.members(now, a, ids, tx, batch);
    require(batch.usage().probes == 804 && checked.size() == ids.size(), "repeated path reads");
    for(std::size_t j = 0; j < ids.size(); ++j)
        require(checked[j] && MdbxKnowledgeUnitStore::encode_envelope_payload(*checked[j]) ==
                MdbxKnowledgeUnitStore::encode_envelope_payload(indexed(j+1, a)), "wrong slot");
    std::cerr << "window probes " << work.usage().probes << " -> " << batch.usage().probes
              << ", bytes " << work.usage().bytes << " -> " << batch.usage().bytes << '\n';
    for(bool short_bytes : {false, true}) {
        mdbxc::ReadBudget shortfall({256, 4096, 804, batch.usage().bytes - short_bytes,
                                     short_bytes ? 804U : 803U});
        refuse([&] { (void)pop.members(now, a, ids, tx, shortfall); });
        require(shortfall.exhausted(), "missed final admission");
    }
    const auto one = ids.front(), two = ids[1];
    mdbxc::ReadBudget invalid({});
    for(const std::vector<KnowledgeUnitId>& bad :
            std::vector<std::vector<KnowledgeUnitId>>{{}, {KnowledgeUnitId{}}, {two, one}, {one, one}})
        refuse([&] { (void)pop.members(now, a, bad, tx, invalid); });
    ids.emplace_back(257);
    refuse([&] { (void)pop.members(now, a, ids, tx, invalid); });
    ids.pop_back();
    refuse([&] { (void)pop.members(now, b, ids, tx, invalid); });
    require(!invalid.usage().probes, "bad window spent probes");
    const auto adjacent = pop.members(now, a, {one, two}, tx, invalid);
    require(adjacent.at(1) && adjacent.at(1)->id == two && invalid.usage().probes == 25, "reused a previous call");
    tx.commit();
    KnowledgeUnitMutablePatch patch;
    patch.display_text = "new";
    const auto edited = store.update_mutable_fields(two, patch);
    require(store.erase(one) && pop.advance(a, 1, 2) == 2, "missing window edits");
    for(bool folded : {false, true}) {
        if(folded) require(pop.compact(a, 1, 2) == 2, "missing window fold");
        auto fresh = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget reads({});
        refuse([&] { (void)pop.members(now, a, ids, fresh, reads); });
        const auto live = pop.current(a, 1, fresh, reads);
        const auto slots = pop.members(live, a, {one, two, ids.back(), KnowledgeUnitId{257}}, fresh, reads);
        require(slots.size() == 4 && !slots[0] && slots[1] && slots[1]->display_text == "new" &&
                slots[1]->revision == edited.revision && slots[2] && slots[2]->id == ids.back() &&
                !slots[3], "overlay window mismatch");
    }

    auto before = ctx->connection()->transaction(Mode::READ_ONLY);
    const auto alpha = pop.current(a, 1, before, setup);
    before.commit();
    const auto other = store.create_or_get_unit(request(b, 257));
    const auto absent = [](auto check) {
        try { check(); } catch(const std::runtime_error& error) {
            if(std::string(error.what()) == "missing population evidence") return;
            throw;
        }
        throw std::runtime_error("untracked scope acquired evidence");
    };
    const auto isolated = [&] {
        auto fresh = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget reads({});
        const auto slots = pop.members(alpha, a, {two, other.id}, fresh, reads);
        require(slots.size() == 2 && slots[0] && slots[0]->id == two &&
                slots[0]->revision == edited.revision && !slots[1], "cross-scope window");
        absent([&] { (void)pop.current(b, 1, fresh, reads); });
        fresh.commit();
        absent([&] { (void)pop.advance(b, 1, 1); });
    };
    require(store.find(other.id).value().scope_id == b, "missing beta");
    isolated();
    require(store.update_mutable_fields(other.id, patch).revision > other.revision, "beta edit");
    isolated();
    require(store.erase(other.id) && !store.find(other.id), "beta erase");
    isolated();
}

void decimal_primary_order() {
    Scratch initial, replay;
    const std::vector<Seq> ids{99, 10, 9, 100, 19, 2, 16, 15, 255, 256, 1000,
                               (Seq{1} << 63) - 1, (Seq{1} << 63), 10000000000000000000ULL,
                               18446744073709551614ULL, 1};
    const auto run = [&](const Scratch& disk, bool incremental) {
        {
            auto ctx = MdbxStorageContext::open(disk.path());
            MdbxKnowledgeUnitStore units(options(ctx));
            Population pop(ctx, "trial");
            auto cursor = ids.size();
            if(incremental) pop.bootstrap(1, {a}, [] { return std::optional<KnowledgeUnitEnvelope>{}; });
            for(const auto id : ids) units.upsert(indexed(id, a));
            if(incremental) {
                require(pop.advance(a, 1, 128) == ids.size(), "sparse journal size");
                require(pop.compact(a, 1, 128) == ids.size(), "sparse fold size");
            } else {
                pop.bootstrap(1, {a}, [&]() -> std::optional<KnowledgeUnitEnvelope> {
                    if(!cursor) return std::nullopt;
                    return indexed(ids[--cursor], a);
                });
            }
            require(units.erase(KnowledgeUnitId{100}) && pop.advance(a, 1, 1) == 1, "sparse erase");
        }
        auto ctx = MdbxStorageContext::open(disk.path());
        Population pop(ctx, "trial");
        Table proof(ctx->connection(), "trial_population_exp1");
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        const auto now = pop.current(a, 1, tx, budget);
        require(now.count == ids.size() - 1, "sparse count");
        for(const auto id : ids)
            require(pop.member(now, a, KnowledgeUnitId{id}, tx, budget).has_value() == (id != 100),
                    "sparse path after reopen");
        std::vector<KnowledgeUnitId> ordered;
        for(auto id : ids) ordered.emplace_back(id);
        for(Seq absent : {Seq{11}, Seq{98}, Seq{254}, Seq{257}, Seq{1} << 62, ~Seq{0}})
            ordered.emplace_back(absent);
        std::sort(ordered.begin(), ordered.end());
        const auto batch = pop.members(now, a, ordered, tx, budget);
        for(std::size_t j = 0; j < ordered.size(); ++j) {
            const auto one = pop.member(now, a, ordered[j], tx, budget);
            require(bool(batch.at(j)) == bool(one), "sparse membership mismatch");
            if(one) require(MdbxKnowledgeUnitStore::encode_envelope_payload(*one) ==
                            MdbxKnowledgeUnitStore::encode_envelope_payload(*batch[j]), "sparse data mismatch");
        }
        std::vector<std::pair<std::string, std::string>> nodes;
        const auto status = proof.for_each_prefix_view({}, budget, [&](auto key, auto data) {
            if(key.size && (key.data[0] == 'c' || key.data[0] == 'i'))
                nodes.emplace_back(std::string(reinterpret_cast<const char*>(key.data), key.size),
                                   std::string(reinterpret_cast<const char*>(data.data), data.size));
            return true;
        }, tx);
        require(status == mdbxc::ReadStatus::Complete && !nodes.empty(), "missing sparse nodes");
        return std::make_pair(now.root, std::move(nodes));
    };
    const auto expected = run(replay, true);
    require(run(initial, false) == expected, "initial and point reductions differ");
}

void direct_and_guarded() {
    Scratch disk;
    const auto ctx = MdbxStorageContext::open(disk.path());
    auto config = options(ctx);
    config.publication_token_guard_table_name = "trial_guards";
    const MdbxKnowledgeUnitPublicationGuard guard{"trial_guards", "resource:manual", "current"};
    Table tokens(ctx->connection(), guard.table_name);
    tokens.insert_or_assign(guard.key, guard.expected_token);
    MdbxKnowledgeUnitStore units(config);
    Population pop(ctx, "trial");
    pop.bootstrap(1, {a, b}, [] { return std::optional<KnowledgeUnitEnvelope>{}; });
    const auto now = [&](const ScopeId& scope) {
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        return pop.current(scope, 1, tx, budget);
    };
    const auto read = [&](const Stamp& approved, KnowledgeUnitId id) {
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        return pop.member(approved, a, id, tx, budget);
    };
    auto stale = guard;
    stale.expected_token = "old";
    refuse([&] { (void)units.create_or_get_unit_guarded(request(a, 1), stale); });
    refuse([&] { (void)units.create_or_get_units_guarded({request(b, 2), request(a, 3)}, stale); });
    require(!units.find(KnowledgeUnitId{1}) && !now(a).sequence && !now(b).sequence,
            "stale guard committed data or events");
    const auto first = indexed(17, a);
    units.upsert(first);
    refuse([&] { (void)now(a); });
    require(pop.advance(a, 1, 1) == 1, "missing explicit upsert");
    const auto initial = now(a);
    require(initial.count == 1 && read(initial, first.id), "missing initial member");
    const auto same = units.create_or_get_unit_guarded(request(a, 17), guard);
    require(same.id == first.id && now(a).sequence == 1, "guarded replay advanced");
    require(units.erase(first.id), "missing explicit delete");
    refuse([&] { units.upsert(first); });
    const auto fresh = units.create_or_get_unit_guarded(request(a, 17), guard);
    require(fresh.id != first.id && fresh.content_hash == first.content_hash, "reused physical ID");
    require(pop.advance(a, 1, 2) == 2, "lost re-addition");
    const auto replacement = now(a);
    require(replacement.count == 1 && replacement.sequence == 3 && replacement.root != initial.root &&
            !read(replacement, first.id) && read(replacement, fresh.id), "same-content substitution");
    refuse([&] { (void)read(initial, first.id); });
    const auto more = units.create_or_get_units_guarded({request(b, 23), request(a, 25)}, guard);
    require(more.size() == 2 && pop.advance(a, 1, 1) == 1 && now(a).count == 2,
            "guarded batch did not publish");
    refuse([&] { (void)now(b); });
    require(pop.advance(b, 1, 1) == 1 && now(b).count == 1, "other scope missing");
    // Metadata changes also affect the payload commitment without
    // necessarily advancing the retrieval-visible unit revision.
    KnowledgeUnitMutablePatch patch;
    patch.observed_at_ms = 9;
    const auto old = now(a);
    const auto changed = units.update_mutable_fields(fresh.id, patch);
    require(changed.revision == fresh.revision && pop.advance(a, 1, 1) == 1, "metadata event");
    refuse([&] { (void)read(old, fresh.id); });
    require(pop.compact(a, 1, 5) == 5 && read(now(a), fresh.id).value().observed_at_ms == 9 &&
            !read(now(a), first.id), "compaction lost same-revision replacement");

    // The fold frontier may trail replay, which may itself trail canonical.
    // Only the replayed prefix may be folded; that cannot make it current.
    patch.display_text = "revised";
    const auto revision = units.update_mutable_fields(fresh.id, patch).revision;
    patch.display_text.reset();
    for(auto time : {10, 11}) {
        patch.observed_at_ms = time;
        require(units.update_mutable_fields(fresh.id, patch).revision == revision, "revision drift");
    }
    require(pop.advance(a, 1, 1) == 1 && pop.compact(a, 1, 3) == 1 &&
            pop.compact(a, 1, 1) == 0, "fold crossed or stalled behind replay");
    refuse([&] { (void)now(a); });
    require(pop.advance(a, 1, 3) == 2, "lost suffix");
    const auto latest = now(a);
    require(pop.compact(a, 1, 1) == 1, "older event was not retired");
    const auto folded = now(a);
    require(folded.generation == latest.generation + 1 && folded.sequence == latest.sequence &&
            folded.root == latest.root && read(folded, fresh.id).value().observed_at_ms == 11,
            "older event masked latest metadata");
    refuse([&] { (void)read(latest, fresh.id); });
    require(units.erase(fresh.id) && pop.advance(a, 1, 1) == 1, "missing final tombstone");
    for(int i = 0; i != 2; ++i) {
        require(pop.compact(a, 1, 1) == 1 && !read(now(a), fresh.id), "resurrected compacted row");
    }
    require(!pop.compact(a, 1, 1) && now(a).count == 1 && now(b).count == 1, "fold tail");
}

void limits_and_backpressure() {
    Scratch disk;
    auto ctx = MdbxStorageContext::open(disk.path());
    MdbxKnowledgeUnitStore units(options(ctx));
    Population pop(ctx, "trial");
    pop.bootstrap(1, {a, b}, [] { return std::optional<KnowledgeUnitEnvelope>{}; });
    const auto now = [&](const ScopeId& scope, Seq incarnation = 1) {
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({256, 256, 3, 234, 3});
        auto cut = pop.current(scope, incarnation, tx, budget);
        require(budget.usage().probes == 3 && budget.usage().bytes == 234, "descriptor work");
        return cut;
    };
    require(!now(a).count, "initial population");
    for(bool short_bytes : {false, true}) {
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({256, 256, 3, short_bytes ? 233U : 234U, short_bytes ? 3U : 2U});
        refuse([&] { (void)pop.current(a, 1, tx, budget); });
    }
    for(Seq bad : {0, 129}) {
        refuse([&] { (void)pop.advance(a, 1, bad); });
        refuse([&] { (void)pop.compact(a, 1, bad); });
    }
    // Fill the journal through the real owning batches. A caught-up
    // overlay alone does not release journal space; compaction does.
    for(Seq first = 1; first <= 4096; first += 128) {
        std::vector<KnowledgeUnitCreateRequest> batch;
        for(Seq i = 0; i != 128; ++i) batch.push_back(request(a, first+i));
        const auto created = units.create_or_get_units(std::move(batch));
        require(created.size() == 128 && created.front().id.value() == first, "primary batch");
    }
    refuse([&] { (void)now(a); });
    for(int batch = 0; batch != 32; ++batch)
        require(pop.advance(a, 1, 128) == 128, "full delta batch");
    const auto full = now(a);
    require(full.sequence == 4096 && full.count == 4096 && !now(b).count, "at capacity");
    require(pop.compact(a, 1, 1) == 1, "failed to release journal slot");
    require(units.create_or_get_unit(request(a, 4097)).id.value() == 4097, "slot create");
    require(pop.advance(a, 1, 1) == 1 && now(a).sequence == 4097, "slot unavailable");
    const auto persisted = units.create_or_get_units({request(a, 4098), request(b, 4099)});
    require(persisted.size() == 2 && units.find(persisted[0].id) && units.find(persisted[1].id),
            "coverage pressure blocked canonical publication");
    refuse([&] { (void)now(a); });
    refuse([&] { (void)now(b); });
    refuse([&] { (void)pop.advance(a, 1, 1); });
    refuse([&] { (void)pop.compact(a, 1, 128); });
    Seq next = 0;
    pop.bootstrap(2, {a, b}, [&]() -> std::optional<KnowledgeUnitEnvelope> {
        if(++next > 4099) return std::nullopt;
        return indexed(next, next == 4099 ? b : a);
    });
    require(now(a, 2).count == 4098 && now(b, 2).count == 1, "recovery census");
    refuse([&] { (void)now(a); });

    // The covering index is optional. Its row budget must not become
    // a new canonical write limit, including in the middle of a batch.
    auto large = request(a, 4101);
    large.display_text.assign(65536, 'x');
    const auto more = units.create_or_get_units({request(b, 4100), large, request(a, 4102)});
    require(more.size() == 3 && units.find(more[1].id).value().display_text == large.display_text &&
            units.find(more.back().id), "optional row limit restricted canonical publication");
    refuse([&] { (void)now(a, 2); });
    refuse([&] { (void)now(b, 2); });
    refuse([&] { (void)pop.advance(b, 2, 1); });
    refuse([&] { pop.bootstrap(3, {a, b}, [] { return std::optional<KnowledgeUnitEnvelope>{}; }); });
    require(units.erase(more[1].id), "oversize canonical erase");
    next = 0;
    pop.bootstrap(4, {a, b}, [&]() -> std::optional<KnowledgeUnitEnvelope> {
        if(++next == 4101) ++next;
        if(next > 4102) return std::nullopt;
        return indexed(next, next == 4099 || next == 4100 ? b : a);
    });
    require(now(a, 4).count == 4099 && now(b, 4).count == 2, "oversize recovery");
}

void scale(Seq n, bool mapped) {
    Scratch disk;
    const auto begin = Clock::now();
    mdbxc::Config config;
    config.pathname = disk.path();
    config.max_dbs = kDefaultMdbxMaxDbs;
    config.writemap_mode = mapped;
    // Keep normal durability in both profiles. WRITEMAP is a separately
    // reported host option for scratch databases, not a library default.
    config.sync_durable = true;
    auto ctx = mapped ? MdbxStorageContext::attach(mdbxc::Connection::create(config))
                      : MdbxStorageContext::open(disk.path());
    MdbxKnowledgeUnitStore store(options(ctx));
    Population pop(ctx, "trial");
    for(Seq first = 1; first <= n; first += kMdbxKnowledgeUnitMaxBatchSize) {
        std::vector<KnowledgeUnitCreateRequest> inputs;
        for(auto id = first; id <= n && inputs.size() < kMdbxKnowledgeUnitMaxBatchSize; ++id)
            inputs.push_back(request(id % 5 == 0 ? b : a, id));
        const auto created = store.create_or_get_units(std::move(inputs));
        require(created.front().id.value() == first, "primary sequence");
    }
    const auto imported = elapsed(begin);
    const auto before = std::filesystem::file_size(disk.path());
    Seq i = 0;
    const auto audit = Clock::now();
    const auto m = pop.bootstrap(1, {a, b}, [&]() -> std::optional<KnowledgeUnitEnvelope> {
        if(i == n) return std::nullopt;
        ++i;
        return indexed(i, i % 5 == 0 ? b : a);
    });
    require(m.indexed == n && m.largest_batch_bytes <= 524288, "bootstrap bounds");
    const auto audited = elapsed(audit);
    const auto after = std::filesystem::file_size(disk.path());
    std::vector<double> lookup, verify, patch, overlay;
    Seq probes = 0, bytes = 0;
    for(Seq j = 0; j < 257; ++j) {
        const auto start = Clock::now();
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({256, 256, 4, 1024, 4});
        const auto scope = j % 2 == 0 ? a : b;
        const auto now = pop.current(scope, 1, tx, budget);
        require(now.count == (scope == a ? n * 4 / 5 : n / 5), "wrong scope population");
        lookup.push_back(elapsed(start));
        probes = budget.usage().probes;
        bytes = budget.usage().bytes;
        require(probes == 3 && bytes == 234, "scale descriptor cost changed");
        const Seq id = ((j * 17389) % (n / 5)) * 5 + (scope == a ? 1 : 5);
        const auto proof_start = Clock::now();
        mdbxc::ReadBudget one({256, 65536, 24, 131072, 24});
        const auto item = pop.member(now, scope, KnowledgeUnitId{id}, tx, one);
        require(item && item->primary_text == "qualified source " + std::to_string(id),
                "membership");
        verify.push_back(elapsed(proof_start));
    }
    for(Seq j = 0; j < 64; ++j) {
        const auto id = KnowledgeUnitId{n - 1 - 5 * j};
        KnowledgeUnitMutablePatch update;
        update.display_text = "changed";
        auto start = Clock::now();
        const auto updated = store.update_mutable_fields(id, update);
        patch.push_back(elapsed(start));
        require(updated.revision == 2, "wrong replacement");
        start = Clock::now();
        require(pop.advance(a, 1, 1) == 1, "lag");
        overlay.push_back(elapsed(start));
    }
    require(pop.compact(a, 1, 64) == 64, "compaction");
    auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
    mdbxc::ReadBudget checked({});
    require(pop.current(a, 1, tx, checked).sequence == 64 &&
            pop.current(b, 1, tx, checked).sequence == 0, "scope contamination");
    const auto stats = [](std::vector<double>& values) {
        std::sort(values.begin(), values.end());
        for(const auto p : {50, 95, 99}) std::cout << ',' << values[(values.size() - 1) * p / 100];
    };
    std::cout << n << ',' << imported << ',' << audited << ',' << before << ',' << after << ','
              << m.primary_rows << ',' << m.nodes << ',' << m.batches << ',' << m.largest_batch_bytes
              << ',' << probes << ',' << bytes;
    stats(lookup);
    stats(verify);
    stats(patch);
    stats(overlay);
    std::cout << std::endl;
}

} // namespace

#ifdef AGENT_MEMORY_TEST_POPULATION_FAULTS
extern int population_fault;

static int rollback(bool premature) {
    Scratch disk;
    const auto ctx = MdbxStorageContext::open(disk.path());
    MdbxKnowledgeUnitStore units(options(ctx));
    Population pop(ctx, "trial");
    Table proof(ctx->connection(), "trial_population_exp1");
    Table primary(ctx->connection(), "trial_knowledge_units");
    Table content(ctx->connection(), "trial_content_key_to_unit_id");
    Table kinds(ctx->connection(), "trial_knowledge_units_by_kind");
    const auto dump = [&](Table& table) {
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({256, 4096, 64, 65536, 64});
        std::vector<std::pair<std::string, std::string>> rows;
        const auto status = table.for_each_prefix_view({}, budget, [&](auto key, auto data) {
            rows.emplace_back(std::string(reinterpret_cast<const char*>(key.data), key.size),
                              std::string(reinterpret_cast<const char*>(data.data), data.size));
            return true;
        }, tx);
        require(status == mdbxc::ReadStatus::Complete && table.count(tx) == rows.size(), "partial dump");
        return rows;
    };
    const auto fail = [&](int phase, auto action) {
        const auto before = dump(proof), rows = dump(primary);
        const auto ids = dump(content), kinds_before = dump(kinds);
        require(before.size() == (phase == 1 ? 3U : phase <= 3 ? 21U : 39U) &&
                rows.size() == (phase == 1 ? 0U : 7U) && ids.size() == (phase == 1 ? 0U : 2U) &&
                kinds_before.size() == ids.size(), "wrong rollback fixture");
        population_fault = premature && phase == 2 ? -2 : phase;
        bool rejected = false;
        try { action(); } catch(const std::runtime_error& e) {
            if(e.what() != std::string("injected ") + std::to_string(phase)) throw;
            rejected = true;
        }
        population_fault = 0;
        require(rejected, "missed fault");
        require(before == dump(proof) && rows == dump(primary) &&
                ids == dump(content) && kinds_before == dump(kinds), "storage changed");
        std::cout << phase << ": rollback " << before.size() << " proof rows, "
                  << rows.size() << " primary rows\n";
    };
    pop.bootstrap(1, {a}, [] { return std::optional<KnowledgeUnitEnvelope>{}; });
    const auto write = [&] { return units.create_or_get_units({request(a, 1), request(a, 2)}); };
    const auto read = [&] {
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        mdbxc::ReadBudget budget({});
        return pop.current(a, 1, tx, budget);
    };
    fail(1, write);
    require(!read().count && !read().sequence && !units.find(KnowledgeUnitId{1}), "partial batch");
    const auto created = write();
    require(created.size() == 2 && created[0].id.value() == 1 && created[1].id.value() == 2,
            "consumed ID");
    const auto replay = [&] { return pop.advance(a, 1, 2); };
    fail(2, replay);
    fail(3, replay);
    refuse(read);
    require(replay() == 2, "retry replay");
    const auto fresh = read();
    const auto fold = [&] { return pop.compact(a, 1, 2); };
    fail(4, fold);
    fail(5, fold);
    require(fold() == 2 && !fold() && !replay(), "retry fold");
    const auto next = read();
    require(next.count == 2 && next.sequence == 2 && next.root == fresh.root &&
            next.generation == fresh.generation + 1, "invalid fold");
    auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
    mdbxc::ReadBudget budget({});
    for(const auto& u : created)
        require(pop.member(next, a, u.id, tx, budget).value().primary_text == u.primary_text, "payload");
    const std::vector<KnowledgeUnitId> ids{created[0].id, created[1].id};
    for(int phase : {6, 7}) {
        population_fault = phase;
        bool rejected = false;
        try { (void)pop.members(next, a, ids, tx, budget); }
        catch(const std::runtime_error& e) {
            if(std::string(e.what()) != (phase == 6 ? "member proof mismatch" : "source changed"))
                throw;
            rejected = true;
        }
        population_fault = 0;
        require(rejected, "corrupt second member accepted");
        const auto retried = pop.members(next, a, ids, tx, budget);
        require(retried.at(0) && retried.at(1) && retried.at(1)->id == ids[1], "window retry");
        std::cout << phase << ": rejected second member; clean retry passed\n";
    }
    std::cout << "retries: PASS\n";
    return 0;
}
#endif

int main(int argc, char** argv) try {
#ifdef AGENT_MEMORY_TEST_POPULATION_FAULTS
    const bool premature = argc == 2 && std::string(argv[1]) == "--premature";
    require(premature || argc == 1, "invalid rollback mode");
    return rollback(premature);
#else
    if(argc == 3) {
        crash_case(argv[1], argv[2]);
        return 0;
    }
    const std::string mode = argc == 2 ? argv[1] : "";
    const bool mapped = mode == "--scale-writemap";
    const bool scale_requested = mapped || mode == "--scale";
    const bool all = argc == 1 || scale_requested;
    require(argc <= 2 && (all || mode == "--core" || mode == "--pressure" || mode == "--source"),
            "invalid population mode");
    if(all || mode == "--core") {
        approval_origin();
        controls();
        reservation_conflict();
        pinned_overlay();
        window_proofs();
#ifdef AGENT_MEMORY_TEST_COMPACT_DIRECTORY
        population_first();
        independent_publication();
#endif
        writer_matrix();
        decimal_primary_order();
        direct_and_guarded();
        batch_predecessor();
    }
    if(all || mode == "--pressure") limits_and_backpressure();
    if(all || mode == "--source") selective_open();
    if(scale_requested) {
        if(mapped) std::cout << "# WRITEMAP, sync_durable\n";
        std::cout << "rows,create_us,audit_us,primary_size,full_size,physical,nodes,batches,"
                     "largest,probes,bytes,scope50,scope95,scope99,member50,member95,member99,"
                     "write50,write95,write99,delta50,delta95,delta99\n";
        for(Seq n : {1000, 10000, 100000, 1000000}) scale(n, mapped);
    }
    std::cout << "population proofs: PASS\n";
    return 0;
#endif
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
