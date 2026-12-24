#include "MdbxCompactDirectoryInternal.hpp"
#include "MdbxKnowledgeUnitStore.hpp"
#include "MdbxOriginalBindingInternal.hpp"

#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/retrieval/ProjectionAwareLexicalRetriever.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

namespace agent_memory::compact_directory {
namespace {

constexpr Id fanout = 8;
constexpr Id ref_width = 36;
constexpr Id max_bytes = 512 * 1024;
constexpr Id max_blocks = 4096;
constexpr Id max_rows = 1u << 24;
const std::string active = "selector";
using Mode = mdbxc::TransactionMode;
using Status = mdbxc::ReadStatus;

void check(bool valid, const char* message) {
    if(!valid) throw std::runtime_error(message);
}

void append(std::string& out, Id n) {
    for(int s = 24; s >= 0; s -= 8) out.push_back(static_cast<char>(n >> s));
}

void append(std::string& out, const Digest& digest) {
    out.append(reinterpret_cast<const char*>(digest.data()), digest.size());
}

void append(std::string& out, const Ref& ref) {
    append(out, ref.epoch);
    append(out, ref.digest);
}

Ref child(std::string_view node, Id slot, Id latest) {
    check(slot < node.size() / ref_width, "missing child");
    const auto* data = reinterpret_cast<const unsigned char*>(node.data()) + slot * ref_width;
    Ref ref{};
    for(Id i = 0; i < 4; ++i) ref.epoch = (ref.epoch << 8) | data[i];
    check(ref.epoch && ref.epoch <= latest, "invalid block epoch");
    std::copy_n(data + 4, ref.digest.size(), ref.digest.begin());
    return ref;
}

Digest digest(std::string_view key, std::string_view bytes) {
    Sha256Accumulator sha;
    sha.update(key);
    sha.update(bytes);
    return sha.finish();
}

Digest identify(const Layout& s) {
    check(s.capacity && s.capacity <= max_rows && s.retained && s.retained <= 65536 &&
          s.index != Digest{} && s.incarnation != Digest{} &&
          (s.layers.size() == 1 || s.layers.size() == 2), "invalid index layout");
    check(s.layers.size() == 1 || s.layers[0].representation != s.layers[1].representation,
          "duplicate compact representation");
    std::string bytes = "AMCD0001";
    append(bytes, s.index);
    append(bytes, s.incarnation);
    append(bytes, s.capacity);
    append(bytes, s.retained);
    for(const auto& l : s.layers) {
        check(l.representation != Digest{} && l.width && l.width <= 4096 &&
              l.group && l.group <= 64, "invalid layer geometry");
        append(bytes, l.representation);
        append(bytes, l.width);
        append(bytes, l.group);
    }
    return sha256(bytes);
}

std::string db_name(std::string prefix) {
    check(!prefix.empty() && prefix.size() <= 64 &&
          prefix.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")
              == std::string::npos, "invalid compact prefix");
    return prefix + "_compact_directory_exp1";
}

std::shared_ptr<mdbxc::Connection> owner(const std::shared_ptr<MdbxStorageContext>& ctx) {
    check(ctx && ctx->connection(), "missing compact connection");
    return ctx->connection();
}

mdbxc::ReadBudget internal_budget(std::size_t records) {
    mdbxc::ReadLimits limits;
    limits.max_key_bytes = 64;
    limits.max_value_bytes = max_bytes;
    limits.max_probes = limits.max_records = records;
    return mdbxc::ReadBudget(limits);
}

void successor(std::uint64_t before, std::uint64_t after) {
    check(before && after > before, "invalid snapshot order");
    if(after - before != 1)
        throw CommitGap("intervening commit " + std::to_string(before) +
                        " -> " + std::to_string(after));
}

// Named-table versions only witness an interval within the same opening.
// In particular, never accept zero, a missing DBI, or a flags mismatch.
std::uint64_t version(const mdbxc::Connection& db, const std::string& name,
                      const mdbxc::Transaction& tx) {
    const auto info = db.inspect_table(name, tx);
    check(info.status == mdbxc::TableStatus::FlagsMatch && info.entries &&
          info.last_modification && info.last_modification <= tx.snapshot_id(),
          "unavailable publication input");
    return info.last_modification;
}

std::string_view view(mdbxc::MappedBytes value) {
    return {reinterpret_cast<const char*>(value.data), value.size};
}

using KeyValues = mdbxc::KeyValueTable<std::string, std::string>;

std::array<std::uint64_t, 3> input_versions(const mdbxc::Connection& db,
                                          const std::string& prefix,
                                          const mdbxc::Transaction& tx) {
    return {version(db, prefix + "_knowledge_units", tx),
            version(db, prefix + "_unit_projections", tx),
            version(db, prefix + "_resource_manifests", tx)};
}

template<class Decode>
auto point(const KeyValues& table, const std::string& key, const mdbxc::Transaction& read,
           mdbxc::ReadBudget& budget, Sha256Accumulator& hash, Decode decode) {
    using Result = decltype(decode(std::string_view{}));
    std::optional<Result> row;
    const auto status = table.with_value_view(key, budget, [&](auto value) {
        check(value.size && value.size <= max_bytes, "invalid source extent");
        std::string length;
        append(length, static_cast<Id>(value.size));
        hash.update(length);
        hash.update(view(value));
        row = decode(view(value));
    }, read);
    check(status == Status::Complete && row.has_value(), "incomplete source read");
    return std::move(*row);
}

// M0 splits a body into consecutive byte ranges. This source order is
// independent of both compact slots and the storage order of manifest rows.
struct Part {
    std::string resource;
    TextRange range;
    Id ordinal;
    std::size_t references;
};

void check_parts(std::vector<Part>& parts) {
    std::sort(parts.begin(), parts.end(), [](const Part& a, const Part& b) {
        return a.resource == b.resource ? a.range.offset < b.range.offset : a.resource < b.resource;
    });
    for(std::size_t start = 0; start < parts.size();) {
        std::uint64_t offset = 0;
        auto end = start;
        while(end < parts.size() && parts[end].resource == parts[start].resource) {
            const auto& item = parts[end];
            check(item.ordinal == end - start && item.range.offset == offset &&
                  item.range.length <= (std::numeric_limits<std::uint64_t>::max)() - offset,
                  "invalid resource ordinal");
            offset += item.range.length;
            ++end;
        }
        check(parts[start].references == 2 * (end - start), "unexpected resource references");
        start = end;
    }
}

void original(const KeyValues& units, const KeyValues& projections, const KeyValues& manifests,
              const mdbxc::Transaction& read, const ScopeId& scope, KnowledgeUnitId id,
              const ProjectionAwareLexicalRetrieverOptions& policy,
              mdbxc::ReadBudget& budget, Sha256Accumulator& hash,
              std::optional<ResourceManifest>& previous, std::vector<Part>& parts) {
    const auto unit = point(units, std::to_string(id.value()), read, budget, hash,
                            MdbxKnowledgeUnitStore::decode_envelope_payload);
    check(unit.id == id && unit.scope_id == scope && unit.sources.size() == 1 &&
          unit.sources.front().reference_mode == SourceReferenceMode::RevisionBoundQuote &&
          is_valid_source_ref_summary(unit.sources.front()), "unsupported chunk source");
    const auto lookup = mdbx_detail::original_key(unit);
    const auto project = [&](const ScopeId&, const KnowledgeUnitId&, ProjectionKind) {
        return std::vector<SearchProjection>{point(projections, lookup, read, budget, hash,
            [&](auto bytes) { return mdbx_detail::decode_projection_row(lookup, bytes); })};
    };
    const auto manifest = [&](const ResourceId& resource) {
        return point(manifests, resource.value(), read, budget, hash,
            [&](auto bytes) {
                // This one-entry reuse is private to one read transaction.
                // Charge and hash every point just as before. The same DBI
                // and key in this snapshot identify the same validated row.
                if(!previous || previous->revision.resource_id != resource)
                    previous = mdbx_detail::decode_manifest_row(resource, bytes);
                return *previous;
            });
    };
    check(has_current_original_projection_with_readers(unit, project, manifest, policy),
          "unpublished or stale original");
    const auto& source = unit.sources.front();
    check(previous && previous->revision.resource_id == source.resource_id, "missing source manifest");
    const auto& records = previous->records;
    const auto key = "knowledge_unit:" + std::to_string(id.value());
    std::size_t references = 0;
    std::optional<Id> ordinal;
    for(const auto& record : records) {
        if(record.kind != DerivedRecordKind::Custom) continue;
        ++references;
        if(record.key == key) ordinal = record.ordinal;
    }
    check(ordinal && source.excerpt.length && source.excerpt.length == unit.primary_text.size(),
          "invalid resource excerpt");
    if(references == 2)
        check(!*ordinal && !source.excerpt.offset, "invalid resource ordinal");
    else
        parts.push_back({source.resource_id.value(), source.excerpt, *ordinal, references});
}

std::uint64_t decimal(std::string_view text) {
    std::uint64_t value = 0;
    check(!text.empty() && text.front() != '0', "invalid source metadata");
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    check(parsed.ec == std::errc{} && parsed.ptr == end && value, "invalid source number");
    return value;
}

} // namespace

ChunkInputs ChunkInputs::inspect(const std::shared_ptr<MdbxStorageContext>& context,
        const std::string& prefix, const KeyValues& units, const KeyValues& projections,
        const KeyValues& manifests,
        const ScopeId& scope, const std::vector<KnowledgeUnitId>& order,
        const Digest& recipe, const Digest& model, mdbxc::ReadBudget& budget) {
    const auto db = owner(context);
    const auto directory = db_name(prefix);
    check(units.connection() == db && units.dbi_name() == prefix + "_knowledge_units" &&
          projections.connection() == db && projections.dbi_name() == prefix + "_unit_projections" &&
          manifests.connection() == db && manifests.dbi_name() == prefix + "_resource_manifests" &&
          !scope.empty() && scope.value().size() <= 4096 && !order.empty() &&
          order.size() <= max_rows && recipe != Digest{} && model != Digest{},
          "incomplete chunk inputs");

    // Hash the full permutation independently of the canonical table order.
    // SHA preimages are framed and portable, never native sizeof(Id) arrays.
    std::string header = "AMCD.Original.Chunk.v1";
    append(header, static_cast<Id>(prefix.size()));
    header += prefix;
    append(header, static_cast<Id>(scope.value().size()));
    header += scope.value();
    append(header, recipe);
    append(header, model);
    append(header, static_cast<Id>(order.size()));
    Sha256Accumulator hash;
    hash.update(header);
    std::string word;
    for(auto id : order) {
        check(!id.empty(), "missing ordinal owner");
        word.clear();
        append(word, static_cast<Id>(id.value() >> 32));
        append(word, static_cast<Id>(id.value()));
        hash.update(word);
    }
    auto sorted = order;
    std::sort(sorted.begin(), sorted.end());
    check(std::adjacent_find(sorted.begin(), sorted.end()) == sorted.end(),
          "duplicate ordinal owner");

    ChunkInputs evidence;
    evidence.opening = context;
    evidence.prefix = prefix;
    evidence.directory = directory;
    evidence.size = static_cast<Id>(order.size());
    auto read = db->transaction(Mode::READ_ONLY);
    evidence.modifications = input_versions(*db, prefix, read);
    std::size_t visited = 0, matched = 0;
    bool schema = false;
    const auto status = units.for_each_prefix_view({}, budget, [&](auto k, auto v) {
        const auto key = view(k);
        const auto bytes = view(v);
        ++visited;
        if(key == "@next_id" || key == "@next_index_sequence") {
            (void)decimal(bytes);
        } else if(key == "@knowledge_units_by_kind_schema_version") {
            check(bytes == "2", "unknown secondary schema");
            schema = true;
        } else if(key.substr(0, 6) == "@used:") {
            check(bytes == "1" && decimal(key.substr(6)), "unknown used id");
        } else {
            check(bytes.size() <= max_bytes, "source outside compact profile");
            const auto unit = MdbxKnowledgeUnitStore::decode_envelope_payload(bytes);
            check(decimal(key) == unit.id.value(), "wrong source key");
            if(unit.scope_id != scope || unit.kind != KnowledgeUnitKind::Chunk ||
               unit.lifecycle_state != KnowledgeUnitLifecycleState::Active) return true;
            check(unit.sources.size() == 1 && unit.sources.front().resource_revision &&
                  unit.sources.front().resource_revision->generation &&
                  std::binary_search(sorted.begin(), sorted.end(), unit.id),
                  "unbound chunk or missing ordinal");
            ++matched;
        }
        return true;
    }, read);
    check(status == Status::Complete && visited == units.count(read) && matched == order.size(),
          "incomplete chunk census");
    check(schema, "missing source schema");
    // Managed views forbid nested reads from a callback. Resolve the exact
    // rows in slot order after finishing the census, still on this snapshot.
    ProjectionAwareLexicalRetrieverOptions policy;
    policy.expected_manifest_schema_id = "agent_memory.m0_resource_importer.raw_chunks_original@" + prefix;
    std::optional<ResourceManifest> previous;
    std::vector<Part> parts;
    for(auto id : order)
        original(units, projections, manifests, read, scope, id, policy, budget, hash, previous, parts);
    check_parts(parts);
    evidence.index = hash.finish();
    read.commit();
    return evidence;
}

Directory::Directory(std::shared_ptr<MdbxStorageContext> context, std::string prefix, Layout layout)
    : opening(context), connection(owner(context)), shape(std::move(layout)), identity(identify(shape)),
      name(db_name(std::move(prefix))), table(connection, name) {}

Id Directory::count(Id layer, Id level) const {
    const auto group = shape.layers.at(layer).group;
    Id n = (shape.capacity + group - 1) / group;
    for(Id i = 0; i < level; ++i) n = (n + fanout - 1) / fanout;
    return n;
}

Id Directory::height(Id layer) const {
    Id level = 0;
    while(count(layer, level) != 1) ++level;
    return level;
}

Id Directory::width(Id layer, Id level, Id index) const {
    const auto& spec = shape.layers.at(layer);
    check(index < count(layer, level), "block outside geometry");
    if(level) return ref_width * std::min(fanout, count(layer, level - 1) - index * fanout);
    return spec.width * std::min(spec.group, shape.capacity - index * spec.group);
}

std::string Directory::key(Id layer, Id level, Id index, Id epoch) const {
    std::string result;
    result.reserve(52);
    append(result, identity);
    append(result, layer);
    append(result, epoch);
    // Postorder places an interior node just after the last of its children.
    const Id end = std::min(count(layer, 0), (index + 1) << (3 * level));
    append(result, end);
    append(result, level);
    append(result, index);
    return result;
}

std::string Directory::selector(const Seal& seal) const {
    check(seal.layout == identity && seal.generation && seal.generation <= shape.retained &&
          seal.roots.size() == shape.layers.size(), "wrong seal");
    std::string out;
    append(out, identity);
    append(out, seal.generation);
    append(out, static_cast<Id>(seal.publication >> 32));
    append(out, static_cast<Id>(seal.publication));
    for(const auto& ref : seal.roots) {
        check(ref.epoch && ref.epoch <= seal.generation, "wrong layer epoch");
        append(out, ref);
    }
    return out;
}

void Directory::pin(const mdbxc::Transaction& txn, const Seal& seal, mdbxc::ReadBudget& budget) const {
    const auto expected = selector(seal);
    bool same = false;
    const auto status = table.with_value_view(active, budget, [&](mdbxc::MappedBytes value) {
        same = std::string_view(reinterpret_cast<const char*>(value.data), value.size) == expected;
    }, txn);
    check(status == Status::Complete && same && seal.publication, "selector mismatch");
}

std::string Directory::block(const mdbxc::Transaction& txn, Id layer, Id level, Id index,
    const Ref& ref, mdbxc::ReadBudget& budget, Work& w) const {
    const auto k = key(layer, level, index, ref.epoch);
    const auto expected = width(layer, level, index);
    std::string out;
    const auto status = table.with_value_view(k, budget, [&](mdbxc::MappedBytes value) {
        check(value.size == expected, "wrong block extent");
        std::string_view bytes(reinterpret_cast<const char*>(value.data), value.size);
        check(digest(k, bytes) == ref.digest, "block digest mismatch");
        out.assign(bytes);
    }, txn);
    check(status == Status::Complete, "incomplete block read");
    w.values += out.size();
    ++w.reads;
    return out;
}

Seal Directory::stage(const Rows& source, Work& w) {
    Seal result{identity, 1, {}, 0};
    std::vector<std::pair<std::string, std::string>> pending;
    Id bytes = 0;
    bool started = false;
    const auto finish = [&] {
        if(pending.empty()) return;
        auto tx = connection->transaction(Mode::WRITABLE);
        if(!started) check(table.empty(tx), "stage requires fresh namespace");
        for(const auto& item : pending)
            check(table.insert(item.first, item.second, tx), "duplicate immutable block");
        tx.commit();
        started = true;
        w.writes += pending.size();
        ++w.batches;
        w.largest_batch = std::max(w.largest_batch, std::size_t(bytes));
        pending.clear();
        bytes = 0;
    };
    const auto build = [&](const auto& self, Id layer, Id level, Id index) -> Ref {
        const auto size = width(layer, level, index);
        std::string data;
        data.reserve(size);
        if(level) {
            for(Id i = 0; i < size / ref_width; ++i)
                append(data, self(self, layer, level - 1, index * fanout + i));
        } else {
            const auto& spec = shape.layers[layer];
            for(Id i = 0; i < size / spec.width; ++i) {
                auto row = source(layer, index * spec.group + i);
                check(row.size() == spec.width, "wrong initial row");
                data.append(row);
            }
        }
        const auto k = key(layer, level, index, 1);
        const auto charge = size + k.size();
        check(charge <= max_bytes && data.size() == size, "staging extent");
        if(pending.size() == max_blocks || bytes + charge > max_bytes) finish();
        const auto hash = digest(k, data);
        pending.emplace_back(k, std::move(data));
        bytes += static_cast<Id>(charge);
        return {1, hash};
    };
    for(Id l = 0; l < shape.layers.size(); ++l) {
        result.roots.push_back(build(build, l, height(l), 0));
        finish();
    }
    return result;
}

Certificate Directory::certify(Seal staged, const Rows& authoritative, Work& w) const {
    (void)selector(staged);
    check(staged.generation == 1 && !staged.publication, "invalid initial seal");
    auto tx = connection->transaction(Mode::READ_ONLY);
    std::size_t expected = 0;
    for(Id l = 0; l < shape.layers.size(); ++l)
        for(Id i = 0; i <= height(l); ++i) expected += count(l, i);
    check(table.count(tx) == expected, "unaccounted staged rows");
    auto budget = internal_budget(expected);
    const auto visit = [&](const auto& self, Id layer, Id level, Id index, const Ref& ref) -> void {
        const auto data = block(tx, layer, level, index, ref, budget, w);
        if(level) {
            for(Id i = 0; i < data.size() / ref_width; ++i)
                self(self, layer, level - 1, index * fanout + i, child(data, i, 1));
        } else {
            const auto& spec = shape.layers[layer];
            for(Id i = 0; i < data.size() / spec.width; ++i) {
                const auto row = authoritative(layer, index * spec.group + i);
                check(row.size() == spec.width && !data.compare(i * spec.width, spec.width, row),
                      "independent row mismatch");
            }
        }
    };
    for(Id l = 0; l < shape.layers.size(); ++l) visit(visit, l, height(l), 0, staged.roots[l]);
    Certificate proof;
    proof.opening = connection;
    proof.snapshot = tx.snapshot_id();
    proof.seal = std::move(staged);
    proof.name = name;
    tx.commit();
    return proof;
}

Seal Directory::activate(const Certificate& proof) {
    check(proof.opening.lock() == connection && proof.name == name, "foreign certificate");
    auto tx = connection->transaction(Mode::WRITABLE);
    auto next = proof.seal;
    next.publication = tx.snapshot_id();
    successor(proof.snapshot, next.publication);
    check(table.insert(active, selector(next), tx), "already published");
    tx.commit();
    return next;
}


void Directory::walk(const mdbxc::Transaction& read, const Seal& approved,
                     mdbxc::ReadBudget& budget, Work& w) const {
    const auto visit = [&](const auto& self, Id layer, Id level, Id index, const Ref& ref) -> void {
        const auto data = block(read, layer, level, index, ref, budget, w);
        if(level) {
            for(Id i = 0; i < data.size() / ref_width; ++i)
                self(self, layer, level - 1, index * fanout + i, child(data, i, ref.epoch));
        }
    };
    for(Id l = 0; l < shape.layers.size(); ++l) visit(visit, l, height(l), 0, approved.roots[l]);
}

void Directory::check_inputs(const ChunkInputs& inputs, const mdbxc::Transaction& tx) const {
    check(inputs.opening.lock() == opening && inputs.index == shape.index &&
          inputs.size == shape.capacity && inputs.directory == name, "foreign source binding");
    check(input_versions(*connection, inputs.prefix, tx) == inputs.modifications, "changed source tables");
}

Renewal Directory::prepare_refresh(Seal approved, const ChunkInputs& inputs,
                                    mdbxc::ReadBudget& budget, Work& w) const {
    auto read = connection->transaction(Mode::READ_ONLY);
    check_inputs(inputs, read);
    pin(read, approved, budget);
    Renewal proof;
    proof.snapshot = read.snapshot_id();
    check(proof.snapshot >= approved.publication, "stale database");
    proof.directory_version = version(*connection, name, read);
    proof.source_versions = inputs.modifications;
    proof.directory = name;
    proof.opening = opening;
    walk(read, approved, budget, w);
    proof.previous = std::move(approved);
    read.commit();
    return proof;
}

Seal Directory::publish_refresh(const Renewal& proof, const ChunkInputs& current, Work& w,
                                PublicationTime* time) {
    check(proof.opening.lock() == opening && proof.directory == name &&
          proof.source_versions == current.modifications && proof.previous.layout == identity,
          "stale or foreign renewal");
    auto next = proof.previous;
    auto budget = internal_budget(1);
    using Clock = std::chrono::steady_clock;
    const auto start = time ? Clock::now() : Clock::time_point{};
    auto tx = connection->transaction(Mode::WRITABLE);
    const auto acquired = time ? Clock::now() : Clock::time_point{};
    // Both inspections MUST precede the first mutation in the same writer.
    // A changed table is not a retry signal: re-check the full contract.
    check_inputs(current, tx);
    check(version(*connection, name, tx) == proof.directory_version, "changed directory");
    pin(tx, proof.previous, budget);
    next.publication = tx.snapshot_id();
    check(next.publication > proof.snapshot, "invalid snapshot order");
    table.insert_or_assign(active, selector(next), tx);
    tx.commit();
    if(time) {
        using Nanos = std::chrono::nanoseconds;
        time->hold_ns = std::chrono::duration_cast<Nanos>(Clock::now() - acquired).count();
        time->wait_ns = std::chrono::duration_cast<Nanos>(acquired - start).count();
    }
    ++w.writes;
    return next;
}

Seal Directory::revalidate(const Seal& approved, Work& w) {
    auto read = connection->transaction(Mode::READ_ONLY);
    auto budget = internal_budget(std::numeric_limits<std::size_t>::max());
    pin(read, approved, budget);
    const auto snapshot = read.snapshot_id();
    check(snapshot >= approved.publication, "stale database");
    walk(read, approved, budget, w);
    read.commit();
    auto tx = connection->transaction(Mode::WRITABLE);
    Seal next = approved;
    next.publication = tx.snapshot_id();
    successor(snapshot, next.publication);
    auto current = internal_budget(1);
    pin(tx, approved, current);
    table.insert_or_assign(active, selector(next), tx);
    tx.commit();
    ++w.writes;
    return next;
}

Seal Directory::replace(const Seal& approved, Id ordinal,
                        const std::vector<std::string_view>& rows, Work& w) {
    check(ordinal < shape.capacity && rows.size() == shape.layers.size() &&
          approved.generation < shape.retained, "invalid mutation or retention limit");
    auto tx = connection->transaction(Mode::WRITABLE);
    std::size_t probes = 1;
    for(Id layer = 0; layer < rows.size(); ++layer) probes += height(layer) + 1;
    auto budget = internal_budget(probes);
    pin(tx, approved, budget);
    Seal next = approved;
    ++next.generation;
    next.publication = tx.snapshot_id();
    successor(approved.publication, next.publication);
    for(Id layer = 0; layer < rows.size(); ++layer) {
        const auto row = rows[layer];
        const auto& spec = shape.layers[layer];
        check(row.size() == spec.width, "wrong replacement width");
        const Id leaf = ordinal / spec.group;
        const auto revise = [&](const auto& self, Id level, Id index, const Ref& ref) -> Ref {
            auto data = block(tx, layer, level, index, ref, budget, w);
            if(level == 0) {
                const auto offset = (ordinal % spec.group) * spec.width;
                if(data.compare(offset, spec.width, row) == 0) return ref;
                data.replace(offset, spec.width, row);
            } else {
                const Id sub = leaf >> (3 * (level - 1));
                const Id slot = sub % fanout;
                std::string replacement;
                const auto changed = self(self, level - 1, sub, child(data, slot, ref.epoch));
                if(changed.epoch != next.generation) return ref;
                append(replacement, changed);
                data.replace(slot * ref_width, ref_width, replacement);
            }
            const auto k = key(layer, level, index, next.generation);
            check(table.insert(k, data, tx), "existing immutable block");
            ++w.writes;
            return {next.generation, digest(k, data)};
        };
        next.roots[layer] = revise(revise, height(layer), 0, approved.roots[layer]);
    }
    if(std::none_of(next.roots.begin(), next.roots.end(),
          [&](const Ref& ref) { return ref.epoch == next.generation; })) return approved;
    table.insert_or_assign(active, selector(next), tx);
    ++w.writes;
    tx.commit();
    return next;
}

std::string Directory::read(const mdbxc::Transaction& txn, const Seal& approved, Id layer,
    const std::vector<Id>& ordinals, mdbxc::ReadBudget& budget, Work& w, Cache* cache) const {
    const auto& spec = shape.layers.at(layer);
    check(txn.mode() == Mode::READ_ONLY && connection->owns_active_transaction(txn) &&
          !ordinals.empty() && ordinals.size() <= 65536 && ordinals.back() < shape.capacity &&
          std::adjacent_find(ordinals.begin(), ordinals.end(), std::greater_equal<Id>{}) ==
              ordinals.end(), "invalid compact read");
    pin(txn, approved, budget);
    if(cache) {
        const auto approved_bytes = selector(approved);
        if(cache->root != approved_bytes) {
            cache->pages.clear();
            cache->used = 0;
            cache->root = approved_bytes;
        }
    }
    // Ordinals alone do not fund output. Grow only from admitted leaves.
    std::string output;
    const auto visit = [&](const auto& self, Id level, Id index, const Ref& ref,
                           std::size_t first, std::size_t last) -> void {
        if(!level) {
            const auto leaf = block(txn, layer, level, index, ref, budget, w);
            for(auto i = first; i < last; ++i)
                output.append(leaf, (ordinals[i] % spec.group) * spec.width, spec.width);
            return;
        }
        const auto cache_key = (std::uint64_t(layer) << 48) | (std::uint64_t(level) << 32) | index;
        std::string scratch;
        std::string_view data;
        if(cache) {
            auto pos = cache->pages.find(cache_key);
            if(pos != cache->pages.end()) {
                data = pos->second;
                ++w.hits;
            }
        }
        if(data.empty()) {
            scratch = block(txn, layer, level, index, ref, budget, w);
            data = scratch;
            if(cache && scratch.size() <= cache->limit - cache->used) {
                cache->pages.emplace(cache_key, scratch);
                cache->used += scratch.size();
            }
        }
        const auto sub = [&](std::size_t i) {
            return (ordinals[i] / spec.group) >> (3 * (level - 1));
        };
        while(first < last) {
            const Id child_index = sub(first);
            auto end = first + 1;
            while(end < last && sub(end) == child_index) ++end;
            self(self, level - 1, child_index, child(data, child_index % fanout, ref.epoch),
                 first, end);
            first = end;
        }
    };
    visit(visit, height(layer), 0, approved.roots[layer], 0, ordinals.size());
    return output;
}

} // namespace agent_memory::compact_directory
