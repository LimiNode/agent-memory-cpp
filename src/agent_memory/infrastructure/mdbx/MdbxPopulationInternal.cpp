#include "MdbxPopulationInternal.hpp"

#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/retrieval/OriginalProjection.hpp>

#include <algorithm>
#include <cstring>
#include <limits>
#include <map>
#include <stdexcept>
#include <utility>
#include <type_traits>

namespace agent_memory::population {
namespace {

using Tx = mdbxc::Transaction;
using Mode = mdbxc::TransactionMode;
using Status = mdbxc::ReadStatus;
using Unit = KnowledgeUnitEnvelope;
using Store = MdbxKnowledgeUnitStore;
using View = std::string_view;

constexpr Seq depth = 16;
constexpr std::size_t row_limit = 64 * 1024;
constexpr std::size_t frame_limit = 512 * 1024;
constexpr std::size_t max_records = 4096;
constexpr std::size_t domain_limit = 2'000'000;
constexpr Seq max_lag = 4096;
constexpr Seq max_batch = 128;
constexpr Seq last = std::numeric_limits<Seq>::max();
constexpr Digest blank{};
const std::string fence = "AMPW0001";
const std::string empty_node(16 * 32, '\0');

void require(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

std::string bytes(const Digest& d) {
    return {reinterpret_cast<const char*>(d.data()), d.size()};
}

std::string number(Seq n) {
    std::string s(8, '\0');
    for(std::size_t i = 0; i != 8; ++i) s[i] = static_cast<char>(n >> ((7 - i) * 8));
    return s;
}

Seq integer(View s, std::size_t pos) {
    require(pos <= s.size() && s.size() - pos >= 8, "truncated sequence");
    Seq n = 0;
    for(std::size_t i = 0; i != 8; ++i) n = (n << 8) | static_cast<unsigned char>(s[pos + i]);
    return n;
}

Digest digest(View s, std::size_t pos) {
    Digest d{};
    require(pos <= s.size() && s.size() - pos >= d.size(), "truncated hash");
    std::memcpy(d.data(), s.data() + pos, d.size());
    return d;
}

Seq successor(Seq n) {
    require(n != last, "exhausted sequence");
    return n + 1;
}

Digest scope_id(const ScopeId& scope) {
    require(!scope.empty(), "empty scope");
    return sha256("AMPW0001.scope:" + scope.value());
}

std::string domain(Seq incarnation, const Digest& scope) {
    return number(incarnation) + bytes(scope);
}

mdbxc::ReadBudget internal() {
    mdbxc::ReadLimits limits;
    limits.max_key_bytes = 256;
    limits.max_value_bytes = frame_limit;
    limits.max_records = limits.max_probes = max_records * 4;
    limits.max_bytes = 32 * 1024 * 1024;
    return mdbxc::ReadBudget(limits);
}

std::optional<std::string> get(const Table& table, const Tx& tx, const std::string& key,
                               mdbxc::ReadBudget& budget) {
    std::string out;
    auto status = table.find_bounded(key, out, budget, tx);
    if(status == Status::NotFound) return std::nullopt;
    require(status == Status::Complete, "incomplete population read");
    return out;
}

std::string must(const Table& table, const Tx& tx, const std::string& key,
                 mdbxc::ReadBudget& budget) {
    auto value = get(table, tx, key, budget);
    require(value.has_value(), "missing population evidence");
    return std::move(*value);
}

struct Root {
    Seq sequence = 0;
    Seq count = 0;
    Seq generation = 1;
    Seq compacted = 0;
    Digest hash{};
};

std::string encode(const Root& root) {
    return number(root.sequence) + number(root.count) + number(root.generation) +
           number(root.compacted) + bytes(root.hash);
}

Root root(const Table& table, const Tx& tx, const std::string& key,
          mdbxc::ReadBudget& budget) {
    const auto value = must(table, tx, key, budget);
    require(value.size() == 64, "invalid root");
    Root r{integer(value, 0), integer(value, 8), integer(value, 16), integer(value, 24),
           digest(value, 32)};
    require(r.count <= domain_limit && r.generation && r.compacted <= r.sequence &&
            (r.count == 0) == (r.hash == blank), "invalid root identity");
    return r;
}

Seq catalog(const Table& table, const Tx& tx) {
    return table.connection()->inspect_environment(tx).catalog_last_modification;
}

void pin(const Table& table, const Tx& tx, Seq incarnation, mdbxc::ReadBudget& budget) {
    const auto state = must(table, tx, fence, budget);
    require(incarnation && state.size() == 16 && integer(state, 0) == incarnation &&
            integer(state, 8) && integer(state, 8) == catalog(table, tx),
            "unknown writer or stale incarnation");
}

void stamp(Table& table, const Tx& tx, Seq incarnation) {
    const auto writer = tx.snapshot_id();
    require(writer != 0 && tx.mode() == Mode::WRITABLE, "missing writer");
    table.insert_or_assign(fence, number(incarnation) + number(writer), tx);
}

bool visible(const Unit* u) {
    return u && u->kind == KnowledgeUnitKind::Chunk &&
           u->lifecycle_state == KnowledgeUnitLifecycleState::Active;
}

Digest leaf(const std::string& base, const Unit& unit, View payload) {
    require(visible(&unit) && unit.sources.size() == 1 &&
            unit.sources.front().resource_revision && payload.size() <= row_limit,
            "unsupported discovery input");
    const auto projection = make_original_projection(unit, unit.revision);
    Sha256Accumulator h;
    h.update("AMPW0001.Original");
    h.update(base);
    h.update(number(unit.id.value()));
    h.update(number(projection.version.unit_revision_at_build));
    h.update(number(projection.version.projection_revision));
    h.update(number(projection.version.derivation_generation));
    h.update(number(projection.version.derivation_fingerprint.size()));
    h.update(projection.version.derivation_fingerprint);
    h.update(number(projection.body.size()));
    h.update(projection.body);
    h.update(payload);
    return h.finish();
}

std::string location(const std::string& base, Seq level, Seq group) {
    return base + static_cast<char>(level) + number(group);
}

Digest node_hash(const std::string& loc, View data) {
    require(data.size() == empty_node.size(), "invalid node length");
    if(data == empty_node) return blank;
    Sha256Accumulator h;
    h.update("AMPW0001.radix");
    h.update(loc);
    h.update(data);
    return h.finish();
}

// Retain just the preceding authenticated path in one read call. Its
// parent group can never be UINT64_MAX after shifting the ID by four.
struct Ancestor {
    Seq group = last;
    std::string children;
};
using ReadPath = std::array<Ancestor, depth>;

// Each stored node is a complete array of 16 child digests. Both origins
// use the same domain but never the same physical family of node rows.
template<class T>
Digest path(T& table, const Tx& tx, char family, const std::string& base, Seq id,
            Digest previous, const Digest* next, const Digest& expected,
            mdbxc::ReadBudget& budget, ReadPath* verified = nullptr) {
    Digest changed = next ? *next : previous;
    for(Seq level = 0; level < depth; ++level) {
        const auto offset = static_cast<std::size_t>(id & 15) * 32;
        id >>= 4;
        if constexpr(std::is_const_v<T>) {
            if(verified && (*verified)[level].group == id) {
                require(digest((*verified)[level].children, offset) == previous, "member proof mismatch");
                return changed;
            }
        }
        const auto loc = location(base, level, id);
        const auto key = family + loc;
        auto raw = get(table, tx, key, budget);
        std::string data = raw ? std::move(*raw) : empty_node;
        require(digest(data, offset) == previous, "member proof mismatch");
        previous = node_hash(loc, data);
        if constexpr(!std::is_const_v<T>) {
            data.replace(offset, 32, bytes(changed));
            changed = node_hash(loc, data);
            if(changed != blank) table.insert_or_assign(key, data, tx);
            else if(raw) require(table.erase(key, tx), "node removal failed");
        } else if(verified) {
            (*verified)[level] = {id, std::move(data)};
        }
    }
    require(previous == expected, "path does not authenticate");
    return changed;
}

void revise(Table& t, const Tx& tx, const std::string& base, char family, Root& r,
            Seq id, const Digest& old_hash, const Digest& next, mdbxc::ReadBudget& budget) {
    require(id && old_hash != next, "empty transition");
    r.hash = path(t, tx, family, base, id, old_hash, &next, r.hash, budget);
    if(old_hash == blank) ++r.count;
    if(next == blank) --r.count;
    require(r.count <= domain_limit, "invalid population count");
    r.sequence = successor(r.sequence);
}

} // namespace

void changed(Table& t, const Tx& tx, Seq predecessor, const Unit* before, const Unit* after) {
    auto budget = internal();
    auto state = get(t, tx, fence, budget);
    if(!state || state->size() != 16) return;
    const Seq incarnation = integer(*state, 0), prior = integer(*state, 8);
    const auto writer = tx.snapshot_id();
    // Never bridge an unknown write, even on a later cooperating mutation.
    if(!writer || !incarnation || !prior || !predecessor || (writer != prior && predecessor != prior)) return;
    const auto& u = before ? *before : *after;
    if(before && after)
        require(before->id == after->id && before->scope_id == after->scope_id, "scope migration");
    const auto base = domain(incarnation, scope_id(u.scope_id));
    if(get(t, tx, "C" + base, budget)) {
        const auto previous = visible(before) ? Store::encode_envelope_payload(*before) : std::string{};
        const auto row = visible(after) ? Store::encode_envelope_payload(*after) : std::string{};
        // A valid canonical row can exceed the optional coverage profile.
        // Invalidate before any derived writes; never truncate, silently
        // skip a member, or turn the profile into canonical backpressure.
        if(previous.size() > row_limit || row.size() > row_limit) {
            t.insert_or_assign(fence, number(incarnation), tx);
            return;
        }
        const auto old_hash = visible(before) ? leaf(base, *before, previous) : blank;
        const auto new_hash = visible(after) ? leaf(base, *after, row) : blank;
        if(old_hash != new_hash) {
            auto r = root(t, tx, "C" + base, budget);
            const auto idx = root(t, tx, "I" + base, budget);
            if(r.sequence < idx.compacted || r.sequence - idx.compacted >= max_lag ||
               (old_hash == blank && r.count == domain_limit)) {
                t.insert_or_assign(fence, number(incarnation), tx);
                return;
            }
            revise(t, tx, base, 'c', r, u.id.value(), old_hash, new_hash, budget);
            const auto event = number(u.id.value()) + bytes(old_hash) + bytes(new_hash) +
                               bytes(r.hash) + row;
            require(t.insert("J" + base + number(r.sequence), event, tx), "journal collision");
            t.insert_or_assign("C" + base, encode(r), tx);
        }
    }
    stamp(t, tx, incarnation);
}

namespace {

std::shared_ptr<mdbxc::Connection> owner(const std::shared_ptr<MdbxStorageContext>& ctx,
                                         const std::string& prefix) {
    require(ctx && ctx->connection() && !prefix.empty() && prefix.size() <= 64 &&
            prefix.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")
                == std::string::npos, "invalid owner");
    return ctx->connection();
}

using Entry = std::pair<Seq, Digest>;
using Runs = std::array<std::vector<Entry>, std::numeric_limits<Seq>::digits10 + 1>;
struct Audit {
    Runs rows;
    Root canonical;
};
using Scopes = std::map<Digest, Audit>;

View mapped(mdbxc::MappedBytes value) {
    return {reinterpret_cast<const char*>(value.data), value.size};
}

Seq decimal(View text) {
    Seq id = 0;
    require(!text.empty() && text[0] != '0', "noncanonical decimal");
    for(const char c : text) {
        require(c >= '0' && c <= '9' && id <= (last - (c - '0')) / 10, "bad primary key");
        id = id * 10 + (c - '0');
    }
    return id;
}

void audit_primary(const Table& table, const Tx& tx, Seq incarnation, Scopes& all, Metrics& m) {
    mdbxc::ReadLimits limits;
    limits.max_records = domain_limit * 3;
    limits.max_value_bytes = row_limit;
    limits.max_key_bytes = 128;
    mdbxc::ReadBudget budget(limits);
    Seq collected = 0;
    const auto status = table.for_each_prefix_view({}, budget, [&](auto k, auto v) {
        const auto key = mapped(k);
        const auto payload = mapped(v);
        ++m.primary_rows;
        if(key == "@next_id" || key == "@next_index_sequence") {
            (void)decimal(payload);
        } else if(key == "@knowledge_units_by_kind_schema_version") {
            require(payload == "1" || payload == "2", "unknown secondary schema");
        } else if(key.substr(0, 6) == "@used:") {
            require(payload == "1" && decimal(key.substr(6)), "unknown used id");
        } else {
            const auto unit = Store::decode_envelope_payload(payload);
            require(decimal(key) == unit.id.value(), "primary key mismatch");
            if(!visible(&unit)) return true;
            const auto scope = all.find(scope_id(unit.scope_id));
            if(scope == all.end()) return true;
            require(++collected <= domain_limit, "population capacity");
            // Within one decimal width, byte order is numeric order.
            auto& run = scope->second.rows.at(key.size() - 1);
            run.emplace_back(unit.id.value(), leaf(domain(incarnation, scope->first), unit, payload));
        }
        return true;
    }, tx);
    require(status == Status::Complete && table.count(tx) == m.primary_rows, "census incomplete");
}

// Each phase must immediately follow the last committed snapshot. No
// selector can be used until the final transaction extends the fence.
class Stage {
    const std::shared_ptr<mdbxc::Connection>& connection;
    Table& table;
    Metrics& metrics;
    std::vector<std::pair<std::string, std::string>> pending;
    Seq charged = 0;
public:
    Seq snapshot;
    Stage(const std::shared_ptr<mdbxc::Connection>& c, Table& t, Metrics& m, Seq s)
        : connection(c), table(t), metrics(m), snapshot(s) {}

    void finish() {
        if(pending.empty()) return;
        auto tx = connection->transaction(Mode::WRITABLE);
        require(catalog(table, tx) == snapshot, "stage conflict");
        for(const auto& row : pending)
            require(table.insert(row.first, row.second, tx), "index duplicate");
        snapshot = tx.snapshot_id();
        tx.commit();
        ++metrics.batches;
        metrics.largest_batch_bytes = std::max(metrics.largest_batch_bytes, charged);
        charged = 0;
        pending.clear();
    }

    void put(std::string key, std::string value) {
        const auto charge = key.size() + value.size();
        require(charge <= frame_limit, "oversize staged row");
        if(charged + charge > frame_limit || pending.size() == max_records) finish();
        pending.emplace_back(std::move(key), std::move(value));
        charged += charge;
    }
};

Root construct(Stage& stage, char family, const std::string& base,
               Runs& rows, Metrics& metrics) {
    Root r;
    for(const auto& run : rows) r.count += run.size();
    if(!r.count) return r;
    for(Seq level = 0; level < depth; ++level) {
        std::string data = empty_node;
        Seq previous = 0;
        Entry* parent = nullptr;
        const auto flush = [&] {
            const auto loc = location(base, level, parent->first);
            stage.put(family + loc, data);
            ++metrics.nodes;
            parent->second = node_hash(loc, data);
            data = empty_node;
        };
        // Pack parents into consumed slots. A group can span runs (9
        // and 10); shrinking a suffix retains its parent's slot.
        for(auto& run : rows) {
            std::size_t out = 0;
            for(const auto& row : run) {
                require(!parent || row.first > previous, "unordered or duplicate ordinal");
                previous = row.first;
                const Seq group = previous >> 4;
                if(!parent || group != parent->first) {
                    if(parent) flush();
                    parent = &run[out++];
                    parent->first = group;
                }
                data.replace(static_cast<std::size_t>(previous & 15) * 32, 32, bytes(row.second));
            }
            run.resize(out);
        }
        flush();
        r.hash = parent->second;
    }
    rows = {};
    return r;
}

} // namespace

Population::Population(std::shared_ptr<MdbxStorageContext> ctx, const std::string& prefix)
    : connection(owner(ctx, prefix)), table_prefix(std::make_shared<const std::string>(prefix)),
      primary(connection, prefix + "_knowledge_units"),
      proof(connection, prefix + "_population_exp1") {}

Metrics Population::bootstrap(Seq incarnation, const std::vector<ScopeId>& scopes,
                              const Next& next) {
    require(incarnation && !scopes.empty() && scopes.size() <= 64, "invalid bootstrap");
    Metrics m;
    Scopes audited;
    for(const auto& scope : scopes) {
        const auto id = scope_id(scope);
        require(audited.try_emplace(id).second, "duplicate scope");
    }
    auto read = connection->transaction(Mode::READ_ONLY);
    auto budget = internal();
    const auto old = get(proof, read, fence, budget);
    if(old) require(incarnation > integer(*old, 0), "reused incarnation");
    audit_primary(primary, read, incarnation, audited, m);
    Stage stage(connection, proof, m, catalog(proof, read));
    read.commit();
    // Persist the high-water mark before invoking an arbitrary producer.
    // An eight-byte fence is deliberately unreadable, even across a crash.
    {
        auto reserve = connection->transaction(Mode::WRITABLE);
        require(catalog(proof, reserve) == stage.snapshot, "changed before reservation");
        proof.insert_or_assign(fence, number(incarnation), reserve);
        stage.snapshot = reserve.snapshot_id();
        reserve.commit();
    }
    while(auto unit = next()) {
        require(visible(&*unit) && audited.count(scope_id(unit->scope_id)) &&
                ++m.indexed <= domain_limit, "invalid index input");
        const auto k = "B" + domain(incarnation, scope_id(unit->scope_id)) + number(unit->id.value());
        auto value = Store::encode_envelope_payload(*unit);
        require(value.size() <= row_limit, "index row too large");
        stage.put(k, std::move(value));
    }
    stage.finish();
    // Reduce and release primary runs before the first index read. Pending
    // node writes cannot affect the committed B rows being verified.
    for(auto& [scope, audit] : audited) {
        audit.canonical = construct(stage, 'c', domain(incarnation, scope), audit.rows, m);
    }
    // Read back committed, decoded index bytes. Reject wrong key/version,
    // omission, extra rows and index input that never reached storage.
    auto verify = connection->transaction(Mode::READ_ONLY);
    require(catalog(proof, verify) == stage.snapshot, "changed staged index");
    mdbxc::ReadLimits limits;
    limits.max_records = domain_limit + 1;
    limits.max_value_bytes = row_limit;
    limits.max_key_bytes = 128;
    mdbxc::ReadBudget index_budget(limits);
    const auto prefix = "B" + number(incarnation);
    Seq seen = 0;
    const auto status = proof.for_each_range_view(prefix, prefix + std::string(41, '\xff'),
        index_budget, [&](auto k, auto v) {
            const auto payload = mapped(v);
            const auto unit = Store::decode_envelope_payload(payload);
            const auto scope = audited.find(scope_id(unit.scope_id));
            require(visible(&unit) && scope != audited.end() &&
                    mapped(k) == prefix + bytes(scope->first) + number(unit.id.value()),
                    "index key or payload mismatch");
            // The committed index suffix is already fixed-width big-endian.
            scope->second.rows.front().emplace_back(unit.id.value(),
                leaf(domain(incarnation, scope->first), unit, payload));
            ++seen;
            return true;
        }, verify);
    require(status == Status::Complete && seen == m.indexed, "index census incomplete");
    verify.commit();

    for(auto& [scope, audit] : audited) {
        const auto base = domain(incarnation, scope);
        const auto& left = audit.canonical;
        const auto right = construct(stage, 'i', base, audit.rows, m);
        require(left.count == right.count && left.hash == right.hash, "coverage differs");
        stage.put("C" + base, encode(left));
        stage.put("I" + base, encode(right));
    }
    stage.finish();
    auto activate = connection->transaction(Mode::WRITABLE);
    require(catalog(proof, activate) == stage.snapshot, "bootstrap publication conflict");
    stamp(proof, activate, incarnation);
    activate.commit();
    return m;
}

Stamp Population::current(const ScopeId& scope, Seq incarnation,
                          const Tx& tx, mdbxc::ReadBudget& budget) const {
    require(tx.mode() == Mode::READ_ONLY && connection->owns_active_transaction(tx), "wrong reader");
    pin(proof, tx, incarnation, budget);
    const auto id = scope_id(scope);
    const auto base = domain(incarnation, id);
    const auto left = root(proof, tx, "C" + base, budget);
    const auto right = root(proof, tx, "I" + base, budget);
    require(left.count == right.count && left.sequence == right.sequence &&
            left.hash == right.hash, "index not current");
    return {incarnation, left.sequence, left.count, right.generation, left.hash, id, table_prefix};
}

namespace {

std::optional<std::string> effective(const Table& table, const Tx& tx, const std::string& base,
                                     Seq id, mdbxc::ReadBudget& budget) {
    auto entry = get(table, tx, "D" + base + number(id), budget);
    if(!entry) return get(table, tx, "B" + base + number(id), budget);
    require(entry->size() >= 8, "truncated overlay");
    if(entry->size() == 8) return std::nullopt;
    return entry->substr(8);
}

Digest payload_hash(const std::string& base, Seq id, const std::optional<std::string>& payload,
                    std::optional<Unit>* result = nullptr) {
    if(!payload) return blank;
    auto unit = Store::decode_envelope_payload(*payload);
    require(unit.id.value() == id && scope_id(unit.scope_id) == digest(base, 8), "wrong index row");
    const auto hash = leaf(base, unit, *payload);
    if(result) *result = std::move(unit);
    return hash;
}

std::optional<Unit> read_member(const Table& proof, const Table& primary, const Tx& tx,
        const std::string& base, const Digest& root, Seq id, mdbxc::ReadBudget& budget,
        ReadPath* verified = nullptr) {
    std::optional<Unit> result;
    const auto payload = effective(proof, tx, base, id, budget);
    const auto hash = payload_hash(base, id, payload, &result);
    path(proof, tx, 'i', base, id, hash, nullptr, root, budget, verified);
    if(payload)
        require(must(primary, tx, std::to_string(id), budget) == *payload, "source changed");
    return result;
}

} // namespace

static bool same(const Stamp& now, const Stamp& approved) {
    return now.origin == approved.origin && now.incarnation == approved.incarnation &&
           now.sequence == approved.sequence && now.root == approved.root &&
           now.scope == approved.scope && now.generation == approved.generation &&
           now.count == approved.count;
}

std::optional<Unit> Population::member(const Stamp& approved, const ScopeId& scope,
        KnowledgeUnitId id, const Tx& tx, mdbxc::ReadBudget& budget) const {
    require(!id.empty() && approved.origin == table_prefix && approved.scope == scope_id(scope),
            "misdirected scope approval");
    const auto now = current(scope, approved.incarnation, tx, budget);
    require(same(now, approved), "stale scope approval");
    return read_member(proof, primary, tx, domain(now.incarnation, now.scope), now.root, id.value(), budget);
}

std::vector<std::optional<Unit>> Population::members(const Stamp& approved, const ScopeId& scope,
        const std::vector<KnowledgeUnitId>& ids, const Tx& tx, mdbxc::ReadBudget& budget) const {
    require(approved.origin == table_prefix && approved.scope == scope_id(scope),
            "misdirected scope approval");
    require(!ids.empty() && ids.size() <= 256, "invalid member window");
    Seq prior = 0;
    for(auto id : ids) {
        require(id.value() > prior, "expected ascending member ids");
        prior = id.value();
    }
    const auto now = current(scope, approved.incarnation, tx, budget);
    require(same(now, approved), "stale scope approval");
    const auto base = domain(now.incarnation, now.scope);
    ReadPath verified{};
    std::vector<std::optional<Unit>> result;
    result.reserve(ids.size());
    for(auto id : ids)
        result.push_back(read_member(proof, primary, tx, base, now.root, id.value(), budget, &verified));
    return result;
}

bool single_original(const KnowledgeUnitEnvelope& member) noexcept {
    return visible(&member) && !member.derived_from && member.sources.size() == 1 &&
           member.sources.front().resource_revision &&
           member.sources.front().resource_revision->generation != 0 &&
           member.sources.front().text_origin == SourceTextOrigin::OriginalText;
}

std::string Population::open_original(Stamp approved, ScopeId scope,
        KnowledgeUnitId id, Seq revision, MdbxAuthoritativeArticleHydrationOptions source,
        const std::function<bool(const ScopeId&, KnowledgeUnitId, Seq)>& allowed,
        mdbxc::ReadBudget& budget) const {
    require(approved.origin == table_prefix && approved.scope == scope_id(scope) && source.context &&
            source.context->connection() == connection &&
            source.table_prefix == *table_prefix && revision && !id.empty() &&
            source.expected_manifest_schema_version == 1 &&
            source.expected_manifest_schema_id ==
                "agent_memory.m0_resource_importer.raw_chunks_original@" + *table_prefix &&
            source.max_range_bytes && source.max_range_bytes <= row_limit &&
            source.max_verified_cas_bytes && source.max_verified_cas_bytes <= 64U * 1024U * 1024U &&
            allowed &&
            allowed(scope, id, revision), "unapproved source");
    MdbxAuthoritativeArticleHydrationRequest request;
    {
        auto tx = connection->transaction(Mode::READ_ONLY);
        auto u = member(approved, scope, id, tx, budget);
        require(u && u->revision == revision, "unverified candidate");
        require(single_original(*u), "not a single original");
        request.scope_id = scope;
        request.candidate = {id, revision, ProjectionKind::Original, 0.0F};
        request.source_range = u->sources.front().excerpt;
        request.claimed_resource_revision = u->sources.front().resource_revision;
        request.max_bytes = source.max_range_bytes;
    }
    auto result = MdbxAuthoritativeArticleHydrator(std::move(source)).hydrate(request);
    require(result.status == AuthoritativeArticleHydrationStatus::Hydrated &&
            allowed(scope, id, revision), "unavailable exact source");
    // The hydrator checks the selected revision, not absence of changes to
    // other members. Bracket its two observations with the scope fence.
    auto finish = connection->transaction(Mode::READ_ONLY);
    require(same(current(scope, approved.incarnation, finish, budget), approved),
            "discovery changed during exact open");
    return std::move(result.bytes);
}

Seq Population::advance(const ScopeId& scope, Seq incarnation, Seq maximum) {
    require(maximum && maximum <= max_batch, "invalid advance limit");
    auto tx = connection->transaction(Mode::WRITABLE);
    auto budget = internal();
    pin(proof, tx, incarnation, budget);
    const auto base = domain(incarnation, scope_id(scope));
    const auto canonical = root(proof, tx, "C" + base, budget);
    auto r = root(proof, tx, "I" + base, budget);
    require(canonical.sequence >= r.sequence, "future coverage");
    const auto n = std::min(maximum, canonical.sequence - r.sequence);
    if(!n) return 0;
    for(Seq i = 0; i != n; ++i) {
        const auto seq = successor(r.sequence);
        const auto event = must(proof, tx, "J" + base + number(seq), budget);
        const auto id = integer(event, 0);
        const auto previous = payload_hash(base, id, effective(proof, tx, base, id, budget));
        require(event.size() >= 104 && event.size() <= 104 + row_limit &&
                previous == digest(event, 8), "missing predecessor");
        proof.insert_or_assign("D" + base + number(id), number(seq) + event.substr(104), tx);
        const auto actual = payload_hash(base, id, effective(proof, tx, base, id, budget));
        require(actual == digest(event, 40), "delta membership mismatch");
        revise(proof, tx, base, 'i', r, id, previous, actual, budget);
        require(r.hash == digest(event, 72), "forked sequence");
    }
    if(r.sequence == canonical.sequence)
        require(r.hash == canonical.hash && r.count == canonical.count, "missing coverage");
    r.generation = successor(r.generation);
    proof.insert_or_assign("I" + base, encode(r), tx);
    stamp(proof, tx, incarnation);
    tx.commit();
    return n;
}

Seq Population::compact(const ScopeId& scope, Seq incarnation, Seq maximum) {
    require(maximum && maximum <= max_batch, "invalid compaction limit");
    auto tx = connection->transaction(Mode::WRITABLE);
    auto budget = internal();
    pin(proof, tx, incarnation, budget);
    const auto base = domain(incarnation, scope_id(scope));
    auto r = root(proof, tx, "I" + base, budget);
    const auto n = std::min(maximum, r.sequence - r.compacted);
    if(!n) return 0;
    for(Seq i = 0; i != n; ++i) {
        const auto key = "J" + base + number(++r.compacted);
        const auto event = must(proof, tx, key, budget);
        const auto id = integer(event, 0);
        const auto suffix = base + number(id);
        const auto delta = must(proof, tx, "D" + suffix, budget);
        const auto newest = integer(delta, 0);
        require(newest >= r.compacted && newest <= r.sequence, "invalid overlay version");
        if(newest == r.compacted) {
            require(delta.substr(8) == event.substr(104), "compact payload mismatch");
            if(delta.size() == 8) proof.erase("B" + suffix, tx);
            else proof.insert_or_assign("B" + suffix, delta.substr(8), tx);
            require(proof.erase("D" + suffix, tx), "missing overlay");
            const auto payload = effective(proof, tx, base, id, budget);
            require(payload_hash(base, id, payload) == digest(event, 40), "compact coverage");
        }
        require(proof.erase(key, tx), "lost journal");
    }
    r.generation = successor(r.generation);
    proof.insert_or_assign("I" + base, encode(r), tx);
    stamp(proof, tx, incarnation);
    tx.commit();
    return n;
}

} // namespace agent_memory::population
