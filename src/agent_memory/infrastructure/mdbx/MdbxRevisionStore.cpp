#include "MdbxRevisionStore.hpp"
#include "MdbxTablePreflightInternal.hpp"

#include "../../storage/RevisionEncodingInternal.hpp"

#include <mdbx_containers/KeyValueTable.hpp>

#include <algorithm>
#include <cstring>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <type_traits>

namespace agent_memory::revision {
namespace {

using detail::Backend;
using detail::Delta;
using detail::Header;
using detail::Slot;
using detail::State;
using detail::trace;
using detail::validate_slot;

// One native-integer table per explicit attachment. Key zero is a fenced
// profile header. Dense local IDs grow up, immutable group receipts down.
constexpr std::string_view legacy_magic = "AMRK0001H";
constexpr std::string_view header_magic = "AMRK0002H";
constexpr std::string_view symbol_magic = "AMRK0004H";
constexpr std::string_view descriptor_magic = "AMRK0004D";
constexpr std::uint64_t symbol_base = std::uint64_t{1} << 63;
constexpr std::uint32_t symbols_per_block = 128;

std::uint32_t blocks(std::uint32_t count) {
    return count / symbols_per_block + (count % symbols_per_block != 0);
}
constexpr std::string_view receipt_magic = "AMRK0002G";
constexpr std::string_view row_magic = "AMRK0001R";
using detail::encoding::Writer;
using detail::encoding::require;
using detail::encoding::row_limit;

std::string encode(const Header& h, std::optional<std::uint32_t> symbols = {}) {
    Writer out{std::string(symbols ? symbol_magic : (h.groups ? header_magic : legacy_magic))};
    out.text(h.cut.space.instance);
    out.text(h.cut.space.scope.value());
    out.number(h.cut.sequence);
    out.number(h.high);
    out.number(h.policy);
    out.tag(h.quarantined);
    if (h.groups) out.number(h.receipt_count);
    if (symbols) {
        require(h.groups && h.high < symbol_base && h.receipt_count < symbol_base - *symbols);
        out.number(*symbols, 4);
    }
    out.size(h.coverage.size());
    for (const auto& topic : h.coverage) {
        out.text(topic.first);
        out.number(topic.second);
    }
    require(out.bytes.size() <= row_limit);
    return std::move(out.bytes);
}

std::string descriptors(std::uint32_t block, std::uint32_t count, const RevisionSymbols& vocabulary) {
    const auto first = block * symbols_per_block;
    require(first < count && count <= vocabulary.manifest().size());
    const auto limit = std::min(first + symbols_per_block, count);
    Writer out{std::string(descriptor_magic)};
    out.number(first + 1, 4);
    out.number(limit - first, 4);
    for (auto i = first; i < limit; ++i) {
        const auto& entry = vocabulary.manifest()[i];
        out.tag(entry.kind);
        out.text(entry.name);
        out.number(entry.version, 4);
        out.text(entry.definition);
    }
    return std::move(out.bytes);
}

std::string encode(const Slot& slot, const RevisionSymbols* vocabulary) {
    Writer out{std::string(row_magic), vocabulary};
    out.number(slot.head.version.id.value());
    out.number(slot.operation);
    out.record(slot.head);
    out.size(slot.past.size());
    for (const auto& t : slot.past) {
        out.tag(t.details.has_value());
        if (t.details) {
            out.record(*t.details);
        } else {
            out.number(t.version.revision.value());
            out.number(t.since.sequence);
            out.number(static_cast<std::uint64_t>(t.recorded_at.value_or(0)));
            out.tag(t.action);
            out.number(t.reason, 4);
        }
    }
    require(out.bytes.size() <= row_limit);
    return std::move(out.bytes);
}

class Reader final {
public:
    Reader(std::string_view bytes, std::string_view magic, const RevisionSymbols* symbols = nullptr,
           std::uint32_t published = 0) : m_tail(bytes), m_symbols(symbols), m_published(published) {
        require(bytes.size() <= row_limit && take(magic.size()) == magic);
    }

    std::string_view take(std::size_t n) {
        require(n <= m_tail.size());
        auto part = m_tail.substr(0, n);
        m_tail.remove_prefix(n);
        return part;
    }

    std::uint64_t number(unsigned width = 8) {
        std::uint64_t n = 0;
        for (char b : take(width)) n = (n << 8) | static_cast<unsigned char>(b);
        return n;
    }

    std::uint32_t uint32_field() { return static_cast<std::uint32_t>(number(4)); }

    Tick tick() {
        const auto n = number();
        if (n <= static_cast<std::uint64_t>(std::numeric_limits<Tick>::max())) return static_cast<Tick>(n);
        return -1 - static_cast<Tick>(~n);
    }

    template<class T> T tag(T last) {
        const auto n = number(1);
        require(n <= static_cast<std::uint8_t>(last));
        return static_cast<T>(n);
    }

    bool flag() { return tag(true); }

    std::string text() { return std::string(take(uint32_field())); }

    std::string symbol(std::optional<SymbolKind> kind) {
        const auto n = uint32_field();
        if (!(n & detail::encoding::reference_bit)) return std::string(take(n));
        const auto ordinal = n ^ detail::encoding::reference_bit;
        require(m_symbols && ordinal && ordinal <= m_published);
        const auto& entry = m_symbols->manifest().at(ordinal - 1);
        if (kind) {
            require(entry.kind == *kind);
            return entry.name;
        }
        require(entry.kind == SymbolKind::Axis || entry.kind == SymbolKind::Predicate);
        return std::string(entry.kind == SymbolKind::Axis ? detail::axis_prefix : detail::predicate_prefix)
            + entry.name;
    }

    ExternalObjectRef key() {
        auto frame = take(uint32_field());
        return deserialize_external_object_ref_bytes({
            reinterpret_cast<const std::uint8_t*>(frame.data()), frame.size()});
    }

    ActorRef actor() { return {text(), ActorId{number()}}; }

    Target target(const Space& space) {
        switch (number(1)) {
        case 0: return EntryRef{{text(), ConversationId{number()}}, EntryId{number()}, EventRevision{number()}};
        case 1: return ExternalRecord{key(), number()};
        case 2: return Account{key()};
        case 3: return actor();
        case 4: return Entity{key()};
        case 5: return UnitVersion{ScopeId{text()}, KnowledgeUnitId{number()}, number()};
        case 6: return Version{space, RecordId{number()}, RecordRevision{number()}};
        default: throw std::runtime_error("Unknown revision target");
        }
    }

    Endpoint endpoint() { return {tag(Bound::Unknown), tick()}; }

    Content content(const Space& space, bool marker) {
        Content c;
        c.kind = tag(Kind::Projection);
        c.target = target(space);
        c.role = tag(Role::Participant);
        c.property = symbol(std::nullopt);
        c.context = symbol(SymbolKind::Context);
        if (marker) return c;
        c.cardinality = tag(Cardinality::Exclusive);
        if (flag()) c.object = target(space);
        if (flag()) c.account = Account{key()};
        if (flag()) c.observed_at = tick();
        c.valid = {endpoint(), endpoint(), flag(), tag(Precision::Year)};
        c.text = detail::encoding::category_field(c) ? symbol(SymbolKind::Category) : text();
        c.embedding_recipe = symbol(SymbolKind::EmbeddingRecipe);
        const auto dimensions = uint32_field();
        require(dimensions <= 4096);
        for (auto i = dimensions; i; --i) {
            const auto bits = uint32_field();
            float f;
            std::memcpy(&f, &bits, sizeof(f));
            c.embedding.push_back(f);
        }
        if (flag()) c.artifact = ArtifactId{text()};
        c.preserve_source = flag();
        c.access = symbol(SymbolKind::AccessLabel);
        c.topic = symbol(SymbolKind::Topic);
        const auto count = uint32_field();
        require(count <= 64);
        for (auto i = count; i; --i) {
            const auto terms = uint32_field();
            require(terms > 0 && terms <= 64);
            Proof proof;
            for (auto j = terms; j; --j) {
                proof.push_back({space, RecordId{number()}, RecordRevision{number()}});
            }
            c.alternatives.push_back(std::move(proof));
        }
        if (flag()) c.coverage = Coverage{space, symbol(SymbolKind::Topic), number()};
        return c;
    }

    Record record(const Space& space, RecordId id) {
        Record r;
        r.version = {space, id, RecordRevision{number()}};
        r.since = {space, number()};
        r.decision = tag(Decision::Refuted);
        r.use = tag(Use::Pending);
        r.retention = tag(Retention::RevisionOnly);
        r.action = tag(Action::PruneProof);
        r.policy = number();
        if (r.use < Use::Erased && r.action != Action::PruneProof) r.audit = {actor(), tick(), uint32_field()};
        r.content = content(space, r.use >= Use::Erased);
        if (r.content.coverage) r.coverage_end = number();
        if (r.use == Use::Pending) {
            r.content.access = symbol(SymbolKind::AccessLabel);
            r.content.cardinality = tag(Cardinality::Exclusive);
        }
        return r;
    }

    void end() const { require(m_tail.empty()); }

private:
    std::string_view m_tail;
    const RevisionSymbols* m_symbols;
    std::uint32_t m_published;
};

Header decode_header(const std::string& bytes, const Space& space,
                     std::optional<std::uint32_t>& symbols) {
    const bool legacy = std::string_view(bytes).substr(0, legacy_magic.size()) == legacy_magic;
    Reader in(bytes, symbols ? symbol_magic : (legacy ? legacy_magic : header_magic));
    Header h;
    h.groups = !legacy;
    h.cut.space = {in.text(), ScopeId{in.text()}};
    require(h.cut.space == space);
    h.cut.sequence = in.number();
    h.high = in.number();
    h.policy = in.number();
    h.quarantined = in.flag();
    if (h.groups) h.receipt_count = in.number();
    if (symbols) {
        *symbols = in.uint32_field();
        require(h.high < symbol_base && h.receipt_count < symbol_base - *symbols);
    }
    for (auto i = in.uint32_field(); i; --i) {
        auto topic = in.text();
        require(h.coverage.emplace(std::move(topic), in.number()).second);
    }
    in.end();
    require(h.high < std::numeric_limits<std::uint64_t>::max() - h.receipt_count &&
        h.receipt_count <= h.cut.sequence && (h.groups || h.high <= h.cut.sequence) && h.policy);
    return h;
}

std::uint64_t receipt_key(std::uint64_t ordinal) {
    return std::numeric_limits<std::uint64_t>::max() - (ordinal - 1);
}

std::string encode_receipt(std::uint64_t number, std::uint64_t cut, const detail::GroupReceipt& receipt) {
    Writer out{std::string(receipt_magic)};
    out.number(number);
    out.number(cut);
    out.number(receipt.operation);
    out.number(receipt.creates);
    out.bytes.append(reinterpret_cast<const char*>(receipt.request.data()), receipt.request.size());
    return std::move(out.bytes);
}

void read_receipt(const std::string& bytes, std::uint64_t number, State& state) {
    Reader in(bytes, receipt_magic);
    require(in.number() == number);
    const auto cut = in.number();
    require(state.receipts.empty() || state.receipts.rbegin()->first < cut);
    detail::GroupReceipt receipt{in.number(), in.number(), {}};
    const auto digest = in.take(receipt.request.size());
    std::memcpy(receipt.request.data(), digest.data(), digest.size());
    in.end();
    state.receipts.emplace(cut, receipt);
}

bool same_header(const Header& x, const Header& y) {
    return x.policy == y.policy && x.high == y.high && x.quarantined == y.quarantined
        && x.coverage == y.coverage && x.groups == y.groups && x.receipt_count == y.receipt_count;
}

Slot decode_row(const std::string& bytes, const Header& h, RecordId id,
                const RevisionSymbols* vocabulary, std::uint32_t published) {
    Reader in(bytes, row_magic, vocabulary, published);
    require(id.value() == in.number());
    Slot slot;
    slot.operation = in.number();
    const auto& space = h.cut.space;
    slot.head = in.record(space, id);
    for (auto i = in.uint32_field(); i; --i) {
        if (in.flag()) {
            slot.past.push_back(trace(in.record(space, id), true));
        } else {
            Transition t;
            t.version = {space, id, RecordRevision{in.number()}};
            t.since = {space, in.number()};
            const auto time = in.tick();
            t.action = in.tag(Action::PruneProof);
            if (t.action == Action::PruneProof) require(time == 0);
            else t.recorded_at = time;
            t.reason = in.uint32_field();
            slot.past.push_back(std::move(t));
        }
    }
    in.end();
    return slot;
}

template<class Table, class = void>
struct TransactionalSetup : std::false_type {};

template<class Table>
struct TransactionalSetup<Table, std::void_t<decltype(&Table::create_only),
                                             decltype(&Table::open_existing)>> : std::true_type {};

template<class Table, class Connection>
std::unique_ptr<Table> attach(const std::shared_ptr<Connection>& connection, const std::string& name,
                              const Space& space, OpenMode mode, std::optional<std::uint32_t> symbols) {
    Header initial;
    initial.cut.space = space;
    if constexpr (TransactionalSetup<Table>::value) {
        if (mode != OpenMode::OpenExisting) {
            auto writer = connection->transaction(mdbxc::TransactionMode::WRITABLE);
            const auto info = connection->template inspect_table_for<std::uint64_t>(name, writer);
            using Status = decltype(info.status);
            if (info.status == Status::Missing)
                Table::create_only(connection, name, writer, {{std::uint64_t{0}, encode(initial, symbols)}});
            else require(mode != OpenMode::CreateNew && info.status == Status::FlagsMatch);
            writer.commit();
        }
        auto reader = connection->transaction(mdbxc::TransactionMode::READ_ONLY);
        auto table = std::unique_ptr<Table>(new Table(Table::open_existing(connection, name, reader)));
        reader.commit();
        return table;
    } else {
        // Only the pinned two-transaction bootstrap needs local serialization.
        // Foreign processes must not perform DDL during this small gap.
        static std::mutex setup;
        std::lock_guard<std::mutex> held(setup);
        auto reader = connection->transaction(mdbxc::TransactionMode::READ_ONLY);
        bool present = false;
        mdbx_detail::check_db_flags(name, mdbxc::get_mdbx_flags<std::uint64_t>(), reader, &present);
        reader.commit();
        if (present) {
            require(mode != OpenMode::CreateNew);
            return std::unique_ptr<Table>(new Table(connection, name, {}));
        }
        require(mode != OpenMode::OpenExisting);
        auto table = std::make_unique<Table>(connection, name);
        auto txn = connection->transaction(mdbxc::TransactionMode::WRITABLE);
        require(table->empty(txn) && table->insert(0, encode(initial, symbols), txn));
        txn.commit();
        return table;
    }
}

class Durable final : public Backend {
    using Table = mdbxc::KeyValueTable<std::uint64_t, std::string>;
public:
    Durable(std::shared_ptr<MdbxStorageContext> context, const Space& space,
            const std::string& prefix, OpenOptions options) : m_context(std::move(context)) {
        if (!m_context || !is_valid_conversation_namespace(prefix) || space.instance.empty()
            || space.scope.empty() || space.instance.size() > 256 || space.scope.value().size() > 256
            || options.mode > OpenMode::CreateNew || options.recovery > RecoveryMode::Restored
            || (options.recovery == RecoveryMode::Restored && options.mode != OpenMode::OpenExisting)) {
            throw std::invalid_argument("Invalid revision attachment");
        }
        auto connection = m_context->connection();
        m_symbols = std::move(options.symbols);
        if (m_symbols) m_published = 0;
        m_table = attach<Table>(connection, prefix + "_revision_r1", space, options.mode, m_published);
        if (options.recovery == RecoveryMode::Restored) {
            auto txn = connection->transaction(mdbxc::TransactionMode::WRITABLE);
            auto h = header(space, txn, m_published);
            if (!h.quarantined) {
                require(h.cut.sequence != std::numeric_limits<std::uint64_t>::max());
                ++h.cut.sequence;
                h.quarantined = true;
                m_table->insert_or_assign(0, encode(h, m_published), txn);
            }
            txn.commit();
        }
    }

    void refresh(State& state) override {
        auto txn = m_context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        auto published = m_published;
        auto h = header(state.header.cut.space, txn, published);
        if (m_loaded && h.cut == state.header.cut) {
            require(same_header(h, state.header) && m_published == published);
            return;
        }
        State fresh;
        fresh.header = std::move(h);
        std::string bytes;
        for (std::uint64_t i = 1; i <= fresh.header.high; ++i) {
            require(m_table->try_get(i, bytes, txn));
            const RecordId id{i};
            fresh.rows.emplace(id, decode_row(bytes, fresh.header, id, m_symbols.get(), published.value_or(0)));
        }
        for (std::uint64_t i = 1; i <= fresh.header.receipt_count; ++i) {
            require(m_table->try_get(receipt_key(i), bytes, txn));
            read_receipt(bytes, i, fresh);
        }
        fresh.validate();
        fresh.rebuild();
        state = std::move(fresh);
        m_published = published;
        m_loaded = true;
    }

    bool commit(const Header& expected, const Delta& delta) override {
        auto txn = m_context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
        auto published = m_published;
        const auto current = header(expected.cut.space, txn, published);
        if (!(current.cut == expected.cut)) return false;
        require(same_header(current, expected) && published == m_published);
        if (published && !delta.rows.empty() && *published < m_symbols->manifest().size()) {
            const auto count = static_cast<std::uint32_t>(m_symbols->manifest().size());
            for (auto block = *published / symbols_per_block; block < blocks(count); ++block) {
                const auto key = symbol_base + block + 1;
                auto bytes = descriptors(block, count, *m_symbols);
                if (block < blocks(*published)) {
                    // Extension may only complete the final partial block.
                    std::string previous;
                    require(m_table->try_get(key, previous, txn)
                        && previous == descriptors(block, *published, *m_symbols));
                    m_table->insert_or_assign(key, bytes, txn);
                } else require(m_table->insert(key, bytes, txn));
            }
            published = count;
        }
        // A restore validates the source-space cleanup before atomically
        // qualifying every relative row with the replacement instance.
        std::optional<Header> source;
        if (!(expected.cut.space == delta.header.cut.space)) {
            require(current.quarantined && !delta.header.quarantined
                && expected.cut.space.scope == delta.header.cut.space.scope);
            source = delta.header;
            source->cut.space = expected.cut.space;
        }
        for (const auto& change : delta.rows) {
            validate_slot(change.second, source ? *source : delta.header, change.first);
            auto bytes = encode(change.second, m_symbols.get());
            const auto key = change.first.value();
            if (key > current.high) require(m_table->insert(key, bytes, txn));
            else m_table->insert_or_assign(key, bytes, txn);
        }
        require(delta.receipts.size() <= 1 && delta.header.receipt_count == current.receipt_count + delta.receipts.size()
            && delta.header.high < std::numeric_limits<std::uint64_t>::max() - delta.header.receipt_count);
        for (const auto& [cut, receipt] : delta.receipts) {
            const auto number = delta.header.receipt_count;
            require(current.groups && cut == delta.header.cut.sequence &&
                m_table->insert(receipt_key(number), encode_receipt(number, cut, receipt), txn));
        }
        m_table->insert_or_assign(0, encode(delta.header, published), txn);
        txn.commit();
        m_published = published;
        return true;
    }

private:
    Header header(const Space& space, const mdbxc::Transaction& txn,
                  std::optional<std::uint32_t>& published) const {
        std::string bytes;
        require(m_table->try_get(0, bytes, txn));
        auto h = decode_header(bytes, space, published);
        require(m_table->count(txn) == h.high + 1 + h.receipt_count + blocks(published.value_or(0)));
        if (published) {
            // Same append-only owner as revision slots. Validate the entire
            // committed prefix at open and only extensions on later cuts.
            const auto& entries = m_symbols->manifest();
            require(*published <= entries.size() && *published >= *m_published);
            if (!m_loaded || *published != *m_published) {
                const auto first = m_loaded ? *m_published / symbols_per_block : 0U;
                for (auto block = first; block < blocks(*published); ++block)
                    require(m_table->try_get(symbol_base + block + 1, bytes, txn)
                        && bytes == descriptors(block, *published, *m_symbols));
            }
        }
        return h;
    }

    std::shared_ptr<MdbxStorageContext> m_context;
    std::unique_ptr<Table> m_table;
    std::shared_ptr<const RevisionSymbols> m_symbols;
    std::optional<std::uint32_t> m_published;
    bool m_loaded = false;
};

} // namespace

std::unique_ptr<RevisionStore> MdbxRevisionStore::open(
        std::shared_ptr<MdbxStorageContext> context, Space space, std::string prefix, OpenOptions options) {
    auto backend = std::make_unique<Durable>(std::move(context), space, prefix, options);
    return std::unique_ptr<RevisionStore>(new RevisionStore(
        std::move(space), std::move(backend), options.recovery == RecoveryMode::Restored));
}

} // namespace agent_memory::revision
