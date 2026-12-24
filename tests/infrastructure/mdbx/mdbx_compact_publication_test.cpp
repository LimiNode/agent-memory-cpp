#include <agent_memory/infrastructure/mdbx/MdbxCompactDirectoryInternal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitStore.hpp>
#include <agent_memory/domain/Sha256.hpp>

#include <agent_memory/infrastructure/mdbx/MdbxProjectionStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceManifestStorage.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxRawMarkdownProductIngestion.hpp>
#include <agent_memory/retrieval/OriginalProjection.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <future>
#include <iostream>
#include <limits>
#include <optional>
#include <thread>
#include <utility>

namespace {
using namespace agent_memory;
using namespace agent_memory::compact_directory;
using Kv = mdbxc::KeyValueTable<std::string, std::string>;
using Mode = mdbxc::TransactionMode;
using Clock = std::chrono::steady_clock;
using Context = std::shared_ptr<MdbxStorageContext>;
const std::string prefix = "example", primary = prefix + "_knowledge_units";
const std::string catalog = prefix + "_compact_directory_exp1";
const ScopeId scope{"articles"};
const auto recipe = sha256("Original.Chunk.pooled.1");
const auto model = sha256("frozen-codebook-v1");

void require(bool condition, const char* why) {
    if(!condition) throw std::runtime_error(why);
}

template<class Fn>
void refuse(std::string_view expected, Fn test) {
    try {
        test();
    } catch(const std::runtime_error& error) {
        if(std::string_view(error.what()) == expected) return;
        throw;
    }
    throw std::runtime_error("accepted: " + std::string(expected));
}

struct Scratch {
    std::filesystem::path dir;
    Scratch() {
        dir = std::filesystem::temp_directory_path() / ("compact_publish_" +
            std::to_string(Clock::now().time_since_epoch().count()));
        require(std::filesystem::create_directory(dir), "unique scratch");
    }
    std::string path() const { return (dir / "live.db").string(); }
    ~Scratch() {
        std::error_code ec;
        for(auto leaf : {"live.db", "live.db-lck", "restored.db", "restored.db-lck"})
            std::filesystem::remove(dir / leaf, ec);
        std::filesystem::remove(dir, ec);
    }
};

KnowledgeUnitCreateRequest request(Id i, ScopeId owner = scope) {
    KnowledgeUnitCreateRequest item;
    item.kind = KnowledgeUnitKind::Chunk;
    item.scope_id = std::move(owner);
    item.primary_text = "Document " + std::to_string(i);
    item.display_text = item.primary_text;
    item.content_hash_recipe_version = 2;
    SourceRefSummary source;
    source.resource_id = ResourceId{"resource:" + std::to_string(i)};
    ResourceBodyDigest body;
    body.bytes = sha256(item.primary_text);
    source.resource_revision = ResourceRevisionRef{source.resource_id, 1, body};
    source.uri = "https://example.test/" + std::to_string(i);
    source.excerpt = TextRange{0, item.primary_text.size()};
    source.confidence = 1.0;
    source.preview = item.primary_text;
    source.quote_hash = compute_quote_hash(source.preview);
    item.sources.push_back(source);
    item.created_at_ms = item.observed_at_ms = 100;
    item.priority_weight = 0.5;
    item.content_hash = compute_chunk_content_hash(
        item.scope_id, item.primary_text, item.sources, item.content_hash_recipe_version);
    return item;
}

MdbxKnowledgeUnitStoreOptions options(Context context) {
    MdbxKnowledgeUnitStoreOptions out;
    out.context = std::move(context);
    out.table_prefix = prefix;
    return out;
}

using Order = std::vector<KnowledgeUnitId>;

Order populate(MdbxKnowledgeUnitStore& store, Id n) {
    Order ids;
    for(Id i = 0; i < n;) {
        std::vector<KnowledgeUnitCreateRequest> batch;
        while(i < n && batch.size() != kMdbxKnowledgeUnitMaxBatchSize)
            batch.push_back(request(i++));
        for(auto& row : store.create_or_get_units(std::move(batch))) ids.push_back(row.id);
    }
    std::reverse(ids.begin(), ids.end());
    return ids;
}

void build_originals(const Context& ctx, MdbxKnowledgeUnitStore& store, const Order& ids) {
    MdbxProjectionStoreOptions po;
    po.context = ctx;
    po.table_prefix = prefix;
    MdbxProjectionStore projections(po);
    MdbxResourceManifestStorageOptions mo;
    mo.context = ctx;
    mo.table_prefix = prefix;
    MdbxResourceManifestStorage manifests(mo);
    for(auto id : ids) {
        const auto unit = store.find(id).value();
        projections.put(make_original_projection(unit, unit.revision));
        const auto& revision = *unit.sources.front().resource_revision;
        ResourceManifest record;
        record.revision = {revision.resource_id, revision.generation, 1, 1,
                           revision.body_digest, SourceTextOrigin::OriginalText, std::nullopt};
        record.schema = {"agent_memory.m0_resource_importer.raw_chunks_original@" + prefix, 1};
        const auto number = std::to_string(id.value());
        record.records = {{DerivedRecordKind::Custom, {}, "knowledge_unit:" + number, 0},
                          {DerivedRecordKind::Custom, {}, "original_projection:" + number, 0}};
        manifests.upsert_manifest(std::move(record));
    }
}

Layout layout(const ChunkInputs& inputs, Id n) {
    return {inputs.index_id(), sha256("instance-one"), n, 8,
        {{sha256("coarse-96"), 96, 2}, {sha256("side-64"), 64, 4}}};
}

ChunkInputs inspect(const Context& ctx, Kv& units, const Order& ids,
                    Digest embedded = recipe, Digest encoded = model) {
    mdbxc::ReadBudget budget({});
    Kv projections(ctx->connection(), prefix + "_unit_projections");
    Kv manifests(ctx->connection(), prefix + "_resource_manifests");
    return ChunkInputs::inspect(ctx, prefix, units, projections, manifests,
                                scope, ids, embedded, encoded, budget);
}

Seal start(Directory& directory, const Order& ids, Work& w) {
    const auto row = [&](Id layer, Id ordinal) {
        return std::string(layer ? 64 : 96, static_cast<char>(ids.at(ordinal).value() % 251));
    };
    const auto staged = directory.stage(row, w);
    const auto source = [&](Id layer, Id ordinal) {
        const auto id = ids.size() - ordinal;
        require(ids.at(ordinal).value() == id, "unexpected physical order");
        return std::string(layer ? 64 : 96, static_cast<char>(id % 251));
    };
    return directory.activate(directory.certify(staged, source, w));
}

Renewal prepare(Directory& dir, const Seal& seal, const ChunkInputs& inputs) {
    Work w;
    mdbxc::ReadBudget budget({});
    return dir.prepare_refresh(seal, inputs, budget, w);
}

std::uint64_t stamp(const Context& ctx, const std::string& name) {
    const auto& db = ctx->connection();
    auto tx = db->transaction(Mode::READ_ONLY);
    const auto info = db->inspect_table(name, tx);
    require(info.status == mdbxc::TableStatus::FlagsMatch && info.last_modification,
            "missing version");
    tx.commit();
    return info.last_modification;
}

void controls() {
    Scratch disk;
    Order ids;
    Seal seal{};
    std::optional<Renewal> before_close;
    std::uint64_t source_version = 0, tree_version = 0;
    constexpr Id n = 67;
    {
        auto ctx = MdbxStorageContext::open(disk.path());
        MdbxKnowledgeUnitStore store(options(ctx));
        ids = populate(store, n);
        build_originals(ctx, store, ids);
        Kv units(ctx->connection(), primary);
        auto inputs = inspect(ctx, units, ids);
        auto shape = layout(inputs, n);
        Directory dir(ctx, prefix, shape);
        Kv raw(ctx->connection(), catalog);
        Kv marker(ctx->connection(), "neighbor");
        Work built;
        seal = start(dir, ids, built);
        const auto initial_reads = built.reads;
        require(initial_reads == built.writes, "unverified initial block");
        auto reordered = ids;
        std::swap(reordered.front(), reordered.back());
        const auto mapping = inspect(ctx, units, reordered);
        const auto encoding = inspect(ctx, units, ids, sha256("changed"));
        const auto changed_model = inspect(ctx, units, ids, recipe, sha256("different model"));
        refuse("foreign source binding", [&]{ (void)prepare(dir, seal, mapping); });
        refuse("foreign source binding", [&]{ (void)prepare(dir, seal, encoding); });
        refuse("incomplete chunk inputs", [&]{ (void)inspect(ctx, units, ids, {}); });
        refuse("incomplete chunk inputs", [&]{ (void)inspect(ctx, marker, ids); });
        auto missing = ids;
        missing.pop_back();
        refuse("unbound chunk or missing ordinal", [&]{ (void)inspect(ctx, units, missing); });
        missing.push_back(missing.back());
        refuse("duplicate ordinal owner", [&]{ (void)inspect(ctx, units, missing); });

        Work w;
        mdbxc::ReadLimits short_limits;
        short_limits.max_records = initial_reads;
        mdbxc::ReadBudget short_budget(short_limits);
        refuse("incomplete block read", [&]{
            (void)dir.prepare_refresh(seal, inputs, short_budget, w);
        });
        require(short_budget.exhausted() && w.writes == 0, "walk budget reset");
        auto stale_layout = shape;
        stale_layout.incarnation = sha256("wrong instance");
        Directory foreign(ctx, prefix, stale_layout);
        refuse("wrong seal", [&]{ (void)prepare(foreign, seal, inputs); });

        const auto first = prepare(dir, seal, inputs);
        const auto rival = prepare(dir, seal, inputs);
        const auto before = stamp(ctx, primary);
        {
            auto abort = ctx->connection()->transaction(Mode::WRITABLE);
            units.insert_or_assign("1", "undo", abort);
            raw.insert_or_assign("selector", "undo", abort);
            abort.rollback();
        }
        require(stamp(ctx, primary) == before && stamp(ctx, catalog) == seal.publication,
                "aborted writer advanced version");
        marker.insert_or_assign("other", "independent");
        refuse("foreign source binding", [&]{ (void)dir.publish_refresh(first, changed_model, w); });
        refuse("foreign source binding", [&]{ (void)dir.publish_refresh(first, mapping, w); });
        refuse("foreign source binding", [&]{ (void)dir.publish_refresh(first, encoding, w); });
        seal = dir.publish_refresh(first, inputs, w);
        require(seal.publication == stamp(ctx, catalog), "publication committed a different version");
        refuse("changed directory", [&]{ (void)dir.publish_refresh(rival, inputs, w); });
        auto old = seal;
        --old.publication;
        refuse("selector mismatch", [&]{ (void)prepare(dir, old, inputs); });
        auto stale = prepare(dir, seal, inputs);
        const auto original = units.at("1");
        units.insert_or_assign("1", "damaged");
        units.insert_or_assign("1", original);
        require(stamp(ctx, primary) > before, "restored bytes did not change version");
        refuse("changed source tables", [&]{ (void)dir.publish_refresh(stale, inputs, w); });
        const auto rebound = inspect(ctx, units, ids);
        require(rebound.index_id() == inputs.index_id(), "changed exact image");
        refuse("stale or foreign renewal", [&]{ (void)dir.publish_refresh(stale, rebound, w); });

        inputs = rebound;
        stale = prepare(dir, seal, inputs);
        (void)store.create_or_get_unit(request(n, ScopeId{"other"}));
        refuse("changed source tables", [&]{ (void)dir.publish_refresh(stale, inputs, w); });
        inputs = inspect(ctx, units, ids);
        require(inputs.index_id() == shape.index, "unrelated scope changed image");
        stale = prepare(dir, seal, inputs);
        raw.insert_or_assign("unrelated", "side");
        refuse("changed directory", [&]{ (void)dir.publish_refresh(stale, inputs, w); });
        raw.erase("unrelated");
        const auto schema = units.at("@knowledge_units_by_kind_schema_version");
        units.erase("@knowledge_units_by_kind_schema_version");
        refuse("missing source schema", [&]{ (void)inspect(ctx, units, ids); });
        units.insert_or_assign("@knowledge_units_by_kind_schema_version", "other");
        refuse("unknown secondary schema", [&]{ (void)inspect(ctx, units, ids); });
        units.insert_or_assign("@knowledge_units_by_kind_schema_version", schema);
        inputs = inspect(ctx, units, ids);

        // Neither the projection table nor the resource manifest is the KU
        // table. Changing just one must invalidate the complete preparation.
        MdbxProjectionStoreOptions po;
        po.context = ctx;
        po.table_prefix = prefix;
        MdbxProjectionStore projections(po);
        MdbxResourceManifestStorageOptions mo;
        mo.context = ctx;
        mo.table_prefix = prefix;
        MdbxResourceManifestStorage manifests(mo);
        const auto member = store.find(ids.front()).value();
        const auto resource = member.sources.front().resource_id;
        const auto manifest = manifests.find_manifest(resource).value();
        stale = prepare(dir, seal, inputs);
        require(manifests.erase_manifest(resource), "manifest not removed");
        refuse("changed source tables", [&]{ (void)dir.publish_refresh(stale, inputs, w); });
        refuse("incomplete source read", [&]{ (void)inspect(ctx, units, ids); });
        auto wrong = manifest;
        wrong.schema.schema_version++;
        manifests.upsert_manifest(wrong);
        refuse("unpublished or stale original", [&]{ (void)inspect(ctx, units, ids); });
        manifests.upsert_manifest(manifest);
        refuse("changed source tables", [&]{ (void)dir.publish_refresh(stale, inputs, w); });
        inputs = inspect(ctx, units, ids);
        stale = prepare(dir, seal, inputs);
        require(projections.delete_revision(scope, member.id, ProjectionKind::Original, 1),
                "projection not removed");
        refuse("changed source tables", [&]{ (void)dir.publish_refresh(stale, inputs, w); });
        refuse("incomplete source read", [&]{ (void)inspect(ctx, units, ids); });
        projections.put(make_original_projection(member, 1));
        refuse("changed source tables", [&]{ (void)dir.publish_refresh(stale, inputs, w); });
        inputs = inspect(ctx, units, ids);

        // A damaged block away from the first leaf must be detected too.
        std::string leaf, bytes;
        mdbxc::ReadBudget scan({});
        auto read = ctx->connection()->transaction(Mode::READ_ONLY);
        require(raw.for_each_prefix_view({}, scan, [&](auto k, auto v) {
            if(v.size == 192) {
                leaf.assign(reinterpret_cast<const char*>(k.data), k.size);
                bytes.assign(reinterpret_cast<const char*>(v.data), v.size);
            }
            return true;
        }, read) == mdbxc::ReadStatus::Complete && !leaf.empty(), "missing leaf");
        read.commit();
        stale = prepare(dir, seal, inputs);
        raw.insert_or_assign(leaf, std::string(bytes.size(), 'x'));
        refuse("changed directory", [&]{ (void)dir.publish_refresh(stale, inputs, w); });
        refuse("block digest mismatch", [&]{ (void)prepare(dir, seal, inputs); });
        raw.insert_or_assign(leaf, bytes);
        refuse("changed directory", [&]{ (void)dir.publish_refresh(stale, inputs, w); });
        before_close = prepare(dir, seal, inputs);
        source_version = stamp(ctx, primary);
        tree_version = stamp(ctx, catalog);
    }
    const auto restored = disk.dir / "restored.db";
    require(std::filesystem::copy_file(disk.path(), restored), "closed restore");
    for(const auto& path : {disk.path(), restored.string()}) {
        auto ctx = MdbxStorageContext::open(path);
        MdbxKnowledgeUnitStore store(options(ctx));
        Kv units(ctx->connection(), primary);
        require(stamp(ctx, primary) == source_version && stamp(ctx, catalog) == tree_version,
                "unexpected table change at reopen");
        auto inputs = inspect(ctx, units, ids);
        Directory dir(ctx, prefix, layout(inputs, n));
        Work w;
        refuse("stale or foreign renewal", [&]{ (void)dir.publish_refresh(*before_close, inputs, w); });
        const auto reopened = prepare(dir, seal, inputs);
        const auto selected = dir.publish_refresh(reopened, inputs, w);
        const auto stale = prepare(dir, selected, inputs);
        KnowledgeUnitMutablePatch patch;
        patch.display_text = "Revised source";
        const auto revision = store.update_mutable_fields(ids.front(), patch);
        require(revision.revision > 1, "source not revised");
        refuse("changed source tables", [&]{ (void)dir.publish_refresh(stale, inputs, w); });
        refuse("changed source tables", [&]{ (void)prepare(dir, selected, inputs); });
        refuse("incomplete source read", [&]{ (void)inspect(ctx, units, ids); });
        require(stamp(ctx, catalog) == selected.publication, "partial publication");
    }
}

void importer_control(const std::filesystem::path& dir) {
    require(dir.is_absolute() && std::filesystem::create_directory(dir), "fresh directory required");
    auto ctx = MdbxStorageContext::open((dir / "import.db").string());
    RawMarkdownProductIngestionOptions config;
    config.table_prefix = prefix;
    config.context = ctx;
    config.raw_cas_root = dir / "cas";
    MdbxRawMarkdownProductIngestion ingest(config);
    const auto publish = [&](Id i, std::uint64_t time) {
        const auto key = std::to_string(i);
        const auto outcome = ingest.import(ObservedResource{scope, ResourceId{"resource:" + key},
            "https://example.test/" + key + ".md",
            "# Article " + key + "\n\nEdition " + std::to_string(time) + " is ready.\n" +
                (i == 2 ? std::string(2200, 'x') : std::string{}),
            SourceTextOrigin::OriginalText, std::nullopt, time}, time);
        require(outcome.status == RawMarkdownProductImportStatus::Published,
                "original not published");
    };
    for(Id i = 1; i <= 3; ++i) publish(i, 1);
    MdbxKnowledgeUnitStore store(options(ctx));
    auto ids = store.scan_by_scope(scope);
    require(ids.size() == 5, "missing imported chunk");
    std::sort(ids.rbegin(), ids.rend());
    Kv units(ctx->connection(), primary);
    const auto inputs = inspect(ctx, units, ids);
    Directory directory(ctx, prefix, layout(inputs, 5));
    Work w;
    auto seal = start(directory, ids, w);
    const auto checked = prepare(directory, seal, inputs);
    seal = directory.publish_refresh(checked, inputs, w);
    const auto stale = prepare(directory, seal, inputs);
    publish(3, 2);
    refuse("changed source tables", [&]{ (void)directory.publish_refresh(stale, inputs, w); });
    require(stamp(ctx, catalog) == seal.publication, "importer advanced directory");
    std::cout << "raw importer and source update: PASS\n";
}

std::uint64_t nanos(Clock::time_point start) {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
}

// Both callers finish their reader before the same start signal. Only the
// writer that still sees the predecessor may commit; the loser must re-prepare.
void race_publishers(Id rounds) {
    require(rounds && rounds <= 4096, "race size");
    Scratch disk;
    auto ctx = MdbxStorageContext::open(disk.path());
    MdbxKnowledgeUnitStore store(options(ctx));
    auto ids = populate(store, 48);
    build_originals(ctx, store, ids);
    Kv units(ctx->connection(), primary);
    auto inputs = inspect(ctx, units, ids);
    Directory a(ctx, prefix, layout(inputs, 48)), b(ctx, prefix, layout(inputs, 48));
    Work w;
    auto seal = start(a, ids, w);
    Id left = 0, right = 0, streak = 0, longest = 0, second_started = 0;
    bool last = false;
    for(Id i = 0; i < rounds; ++i) {
        const auto first = prepare(a, seal, inputs), second = prepare(b, seal, inputs);
        std::promise<void> start_signal;
        const auto signal = start_signal.get_future().share();
        std::atomic<int> ready{0};
        auto compete = [&](Directory& dir, const Renewal& renewal) -> std::optional<Seal> {
            Work changes;
            ++ready;
            signal.wait();
            try {
                auto selected = dir.publish_refresh(renewal, inputs, changes);
                require(changes.writes == 1, "publisher committed more than once");
                return selected;
            } catch(const std::runtime_error& error) {
                if(std::string_view(error.what()) != "changed directory" || changes.writes) throw;
                return {};
            }
        };
        const auto flipped = i % 2 != 0;
        auto x = std::async(std::launch::async, [&]{
            return flipped ? compete(b, second) : compete(a, first);
        });
        std::future<std::optional<Seal>> y;
        try {
            y = std::async(std::launch::async, [&]{
                return flipped ? compete(a, first) : compete(b, second);
            });
        } catch(...) {
            start_signal.set_value();
            throw;
        }
        while(ready != 2) std::this_thread::yield();
        start_signal.set_value();
        const auto l = x.get(), r = y.get();
        require(bool(l) != bool(r), "not exactly one publisher");
        const auto won = l ? *l : *r;
        require(won.publication > seal.publication && stamp(ctx, catalog) == won.publication,
                "unexpected race publication");
        seal = won;
        if(r) ++second_started;
        const auto a_won = bool(l) != flipped;
        if(a_won) ++left;
        else ++right;
        streak = i && last == a_won ? streak + 1 : 1;
        last = a_won;
        longest = std::max(longest, streak);
    }
    (void)prepare(b, seal, inputs);
    std::cout << "two publishers: " << rounds << " rounds left=" << left << " right=" << right
              << " longest=" << longest << " second_started=" << second_started << '\n';
}

// At fixed total corpus size, isolate repeated admission of shared manifests.
// Use real KU, projection and manifest codecs, not a bypassing test decoder.
void grouped(Id total, Id per, Id rounds) {
    require(total && total <= 4096 && per && per <= 512 && !(total % per)
            && rounds && rounds <= 32, "grouped census options");
    Scratch disk;
    auto ctx = MdbxStorageContext::open(disk.path());
    MdbxKnowledgeUnitStore store(options(ctx));
    MdbxProjectionStoreOptions po;
    po.context = ctx;
    po.table_prefix = prefix;
    MdbxProjectionStore projections(po);
    MdbxResourceManifestStorageOptions mo;
    mo.context = ctx;
    mo.table_prefix = prefix;
    MdbxResourceManifestStorage manifests(mo);
    Order ids;
    for(Id base = 0; base < total; base += per) {
        const auto uri = "https://example.test/shared/" + std::to_string(base);
        const ResourceId resource{"group:" + std::to_string(base)};
        std::string body;
        std::vector<KnowledgeUnitCreateRequest> group;
        for(Id j = 0; j < per; ++j) {
            auto item = request(base + j);
            auto& src = item.sources.front();
            src.resource_id = resource;
            src.uri = uri;
            src.excerpt = TextRange{body.size(), item.primary_text.size()};
            body += item.primary_text;
            group.push_back(std::move(item));
        }
        ResourceBodyDigest digest;
        digest.bytes = sha256(body);
        ResourceManifest record;
        record.revision = {resource, 1, 1, 1, digest, SourceTextOrigin::OriginalText, std::nullopt};
        record.schema = {"agent_memory.m0_resource_importer.raw_chunks_original@" + prefix, 1};
        for(auto& item : group) {
            item.sources.front().resource_revision = ResourceRevisionRef{resource, 1, digest};
            item.content_hash = compute_chunk_content_hash(
                item.scope_id, item.primary_text, item.sources, item.content_hash_recipe_version);
        }
        Id ordinal = 0;
        for(std::size_t offset = 0; offset < group.size(); offset += kMdbxKnowledgeUnitMaxBatchSize) {
            std::vector<KnowledgeUnitCreateRequest> batch(group.begin() + offset,
                group.begin() + std::min(group.size(), offset + kMdbxKnowledgeUnitMaxBatchSize));
            for(auto& row : store.create_or_get_units(std::move(batch))) {
                ids.push_back(row.id);
                auto unit = store.find(row.id).value();
                projections.put(make_original_projection(unit, unit.revision));
                const auto n = std::to_string(row.id.value());
                record.records.push_back({DerivedRecordKind::Custom, {}, "knowledge_unit:" + n, ordinal});
                record.records.push_back({DerivedRecordKind::Custom, {}, "original_projection:" + n, ordinal});
                ++ordinal;
            }
        }
        manifests.upsert_manifest(std::move(record));
    }
    std::reverse(ids.begin(), ids.end());
    Kv units(ctx->connection(), primary);
    Kv origins(ctx->connection(), prefix + "_unit_projections");
    Kv resources(ctx->connection(), prefix + "_resource_manifests");
    std::cout << "total,per,round,census_ns,records,bytes\n";
    Digest first{};
    for(Id i = 0; i < rounds; ++i) {
        mdbxc::ReadBudget budget({});
        const auto started = Clock::now();
        auto inputs = ChunkInputs::inspect(ctx, prefix, units, origins, resources,
                                           scope, ids, recipe, model, budget);
        const auto elapsed = nanos(started);
        if(i) require(inputs.index_id() == first, "unstable census");
        else first = inputs.index_id();
        std::cout << total << ',' << per << ',' << i << ',' << elapsed << ','
                  << budget.usage().records << ',' << budget.usage().bytes << '\n';
    }
    if(per > 1) {
        // A pair can agree internally while naming the wrong byte range.
        const auto valid = manifests.find_manifest(ResourceId{"group:0"}).value();
        auto broken = valid;
        broken.records[2].ordinal = broken.records[3].ordinal = 0;
        manifests.upsert_manifest(broken);
        refuse("invalid resource ordinal", [&]{ (void)inspect(ctx, units, ids); });
        broken.records[0].ordinal = broken.records[1].ordinal = 1;
        manifests.upsert_manifest(broken);
        refuse("invalid resource ordinal", [&]{ (void)inspect(ctx, units, ids); });
        broken = valid;
        broken.records.push_back({DerivedRecordKind::Custom, {}, "knowledge_unit:999999", per});
        manifests.upsert_manifest(broken);
        refuse("unexpected resource references", [&]{ (void)inspect(ctx, units, ids); });
        // Reverse traversal: the missing binding belongs to the last unit
        // of a run. Reuse of decoded bytes cannot authorize sibling chunks.
        broken = valid;
        broken.records.erase(broken.records.begin());
        manifests.upsert_manifest(std::move(broken));
        refuse("unpublished or stale original", [&]{ (void)inspect(ctx, units, ids); });
    }
}

void writers(Id n, Id rounds) {
    require(n >= 4 && n <= 32768 && rounds && rounds <= 2048, "writer screen limits");
    Scratch disk;
    auto ctx = MdbxStorageContext::open(disk.path());
    MdbxKnowledgeUnitStore store(options(ctx));
    auto ids = populate(store, n);
    build_originals(ctx, store, ids);
    Kv units(ctx->connection(), primary);
    Kv marker(ctx->connection(), "neighbor");
    const auto admission = Clock::now();
    auto inputs = inspect(ctx, units, ids);
    const auto inspected = nanos(admission);
    Directory dir(ctx, prefix, layout(inputs, n));
    Work first;
    auto seal = start(dir, ids, first);
    std::cout << "# rows=" << n << " rounds=" << rounds << " census_ns=" << inspected
              << " blocks=" << first.reads << '\n';
    std::cout << "phase,id,wait_ns,hold_ns,total_ns,visits,bytes,neighbors\n";
    struct Row {
        PublicationTime times;
        std::uint64_t total;
        std::size_t visits, bytes, neighbors;
    };
    std::uint64_t sequence = 0;
    const auto ordinary = [&]() {
        const auto start = Clock::now();
        auto tx = ctx->connection()->transaction(Mode::WRITABLE);
        const auto acquired = Clock::now();
        marker.insert_or_assign("marker", std::to_string(++sequence), tx);
        tx.commit();
        const auto held = nanos(acquired);
        return Row{{static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(acquired - start).count()),
            held}, nanos(start), 0, 0, 0};
    };
    auto report = [](const char* phase, const std::vector<Row>& rows) {
        for(std::size_t i = 0; i < rows.size(); ++i) {
            const auto& r = rows[i];
            std::cout << phase << ',' << i << ',' << r.times.wait_ns << ',' << r.times.hold_ns
                      << ',' << r.total << ',' << r.visits << ',' << r.bytes << ','
                      << r.neighbors << '\n';
        }
    };
    std::vector<Row> alone, baseline, refresh;
    for(Id i = 0; i < rounds; ++i) alone.push_back(ordinary());
    const auto turn = [&](std::atomic<std::size_t>& completed) {
        const auto others = completed.load();
        Work w;
        mdbxc::ReadBudget budget({});
        PublicationTime time;
        const auto start = Clock::now();
        const auto renewed = dir.prepare_refresh(seal, inputs, budget, w);
        seal = dir.publish_refresh(renewed, inputs, w, &time);
        const auto elapsed = nanos(start);
        require(w.reads == first.reads && w.writes == 1, "incomplete renewal");
        return Row{time, elapsed, budget.usage().records, budget.usage().bytes,
                   completed.load() - others};
    };
    std::atomic<std::size_t> completed{0};
    for(Id i = 0; i < rounds; ++i) baseline.push_back(turn(completed));

    std::atomic<bool> stop{false};
    std::promise<void> ready;
    auto started = ready.get_future();
    auto other = std::async(std::launch::async, [&] {
        std::vector<Row> rows;
        try {
            do {
                const auto row = ordinary();
                if(rows.size() < 200000) rows.push_back(row);
                if(++completed == 1) ready.set_value();
            } while(!stop.load());
        } catch(...) {
            if(!completed.load()) ready.set_exception(std::current_exception());
            throw;
        }
        return rows;
    });
    try {
        started.get();
        for(Id i = 0; i < rounds; ++i) refresh.push_back(turn(completed));
    } catch(...) {
        stop = true;
        other.wait();
        throw;
    }
    stop = true;
    const auto neighbor = other.get();
    report("neighbor_only", alone);
    report("refresh_only", baseline);
    report("refresh_shared", refresh);
    report("neighbor_shared", neighbor);
    std::cout << "# neighbor_commits=" << completed.load() << " sampled=" << neighbor.size()
              << " last_publication=" << seal.publication << '\n';
    require(completed.load() > 1, "insufficient writer overlap");
}

} // namespace

int main(int argc, char** argv) try {
    if(argc == 3 && std::string_view(argv[1]) == "--race") {
        const auto n = std::stoull(argv[2]);
        require(n <= 4096, "race size");
        race_publishers(static_cast<Id>(n));
        return 0;
    }
    if(argc == 5 && std::string_view(argv[1]) == "--grouped") {
        const auto n = std::stoull(argv[2]), width = std::stoull(argv[3]), rounds = std::stoull(argv[4]);
        require(n <= 4096 && width <= 512 && rounds <= 32, "grouped census options");
        grouped(static_cast<Id>(n), static_cast<Id>(width), static_cast<Id>(rounds));
        return 0;
    }
    if(argc == 3 && std::string_view(argv[1]) == "--import") {
        importer_control(argv[2]);
        return 0;
    }
    if(argc == 4 && std::string_view(argv[1]) == "--writers") {
        const auto n = std::stoull(argv[2]), rounds = std::stoull(argv[3]);
        require(n <= 32768 && rounds <= 2048, "writer screen limits");
        writers(static_cast<Id>(n), static_cast<Id>(rounds));
        return 0;
    }
    require(argc == 1, "expected --writers rows rounds");
    controls();
    race_publishers(8);
    grouped(8, 4, 2);
    std::cout << "compact publication controls: PASS\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr << "compact publication: " << e.what() << '\n';
    return 1;
}
