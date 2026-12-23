#include "MdbxRevisionStore.hpp"
#include "MdbxTablePreflightInternal.hpp"

#include "../../storage/RevisionInternal.hpp"

#include <mdbx_containers/KeyValueTable.hpp>

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string_view>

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
// profile header. Nonzero keys are dense, never reused local RecordIds.
// Wire tags are local to AMRK0001 and never change AMXR or Chunk v2.
constexpr std::string_view header_magic = "AMRK0001H";
constexpr std::string_view row_magic = "AMRK0001R";
constexpr std::size_t row_limit = 64U * 1024U * 1024U;

void require(bool ok) {
    if (!ok) throw std::runtime_error("Invalid or incompatible revision profile");
}

struct Writer {
    std::string bytes;

    void number(std::uint64_t n, unsigned width = 8) {
        while (width) {
            --width;
            bytes.push_back(static_cast<char>((n >> (8 * width)) & 255U));
        }
    }

    template<class T> void tag(T value) { number(static_cast<std::uint8_t>(value), 1); }

    void size(std::size_t n) {
        require(n <= row_limit);
        number(n, 4);
    }

    void text(std::string_view s) {
        size(s.size());
        bytes.append(s);
        require(bytes.size() <= row_limit);
    }

    void key(const ExternalObjectRef& ref) {
        const auto frame = serialize_external_object_ref_bytes(ref);
        size(frame.size());
        bytes.append(reinterpret_cast<const char*>(frame.data()), frame.size());
    }

    void actor(const ActorRef& a) {
        text(a.allocation_namespace);
        number(a.id.value());
    }

    void target(const Target& t) {
        tag(t.index());
        std::visit([&](const auto& x) {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, EntryRef>) {
                text(x.conversation.allocation_namespace);
                number(x.conversation.id.value());
                number(x.entry.value());
                number(x.revision.value());
            } else if constexpr (std::is_same_v<T, UnitVersion>) {
                text(x.scope.value());
                number(x.id.value());
                number(x.revision);
            } else if constexpr (std::is_same_v<T, ActorRef>) {
                actor(x);
            } else {
                key(x.key);
                if constexpr (std::is_same_v<T, ExternalRecord>) number(x.revision);
            }
        }, t);
    }

    void endpoint(Endpoint e) {
        tag(e.bound);
        number(static_cast<std::uint64_t>(e.tick));
    }

    void content(const Content& c, bool marker) {
        tag(c.kind);
        target(c.target);
        tag(c.role);
        text(c.property);
        text(c.context);
        if (marker) return;
        tag(c.cardinality);
        tag(c.object.has_value());
        if (c.object) target(*c.object);
        tag(c.account.has_value());
        if (c.account) key(c.account->key);
        tag(c.observed_at.has_value());
        if (c.observed_at) number(static_cast<std::uint64_t>(*c.observed_at));
        endpoint(c.valid.start);
        endpoint(c.valid.end);
        tag(c.valid.point);
        tag(c.valid.precision);
        text(c.text);
        text(c.embedding_recipe);
        size(c.embedding.size());
        for (auto v : c.embedding) {
            static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
            std::uint32_t bits;
            std::memcpy(&bits, &v, sizeof(bits));
            number(bits, 4);
        }
        tag(c.artifact.has_value());
        if (c.artifact) text(c.artifact->value());
        tag(c.preserve_source);
        text(c.access);
        text(c.topic);
        size(c.alternatives.size());
        for (const auto& group : c.alternatives) {
            size(group.size());
            for (const auto& dependency : group) {
                number(dependency.id.value());
                number(dependency.revision.value());
            }
        }
        tag(c.coverage.has_value());
        if (c.coverage) {
            text(c.coverage->topic);
            number(c.coverage->sequence);
        }
    }

    void record(const Record& r) {
        number(r.version.revision.value());
        number(r.since.sequence);
        tag(r.decision);
        tag(r.use);
        tag(r.retention);
        tag(r.action);
        number(r.policy);
        if (r.content.coverage) require(!r.coverage_end || r.coverage_end > r.content.coverage->sequence);
        if (r.use < Use::Erased && r.action != Action::PruneProof) {
            actor(r.audit.actor);
            number(static_cast<std::uint64_t>(r.audit.recorded_at.value()));
            number(r.audit.reason, 4);
        }
        content(r.content, r.use >= Use::Erased);
        if (r.content.coverage) number(r.coverage_end);
        if (r.use == Use::Pending) {
            text(r.content.access);
            tag(r.content.cardinality);
        }
        require(bytes.size() <= row_limit);
    }
};

std::string encode(const Header& h) {
    Writer out{std::string(header_magic)};
    out.text(h.cut.space.instance);
    out.text(h.cut.space.scope.value());
    out.number(h.cut.sequence);
    out.number(h.high);
    out.number(h.policy);
    out.tag(h.quarantined);
    out.size(h.coverage.size());
    for (const auto& topic : h.coverage) {
        out.text(topic.first);
        out.number(topic.second);
    }
    require(out.bytes.size() <= row_limit);
    return std::move(out.bytes);
}

std::string encode(const Slot& slot) {
    Writer out{std::string(row_magic)};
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
    Reader(std::string_view bytes, std::string_view magic) : m_tail(bytes) {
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

    ExternalObjectRef key() {
        auto frame = take(uint32_field());
        return deserialize_external_object_ref_bytes({
            reinterpret_cast<const std::uint8_t*>(frame.data()), frame.size()});
    }

    ActorRef actor() { return {text(), ActorId{number()}}; }

    Target target() {
        switch (number(1)) {
        case 0: return EntryRef{{text(), ConversationId{number()}}, EntryId{number()}, EventRevision{number()}};
        case 1: return ExternalRecord{key(), number()};
        case 2: return Account{key()};
        case 3: return actor();
        case 4: return Entity{key()};
        case 5: return UnitVersion{ScopeId{text()}, KnowledgeUnitId{number()}, number()};
        default: throw std::runtime_error("Unknown revision target");
        }
    }

    Endpoint endpoint() { return {tag(Bound::Unknown), tick()}; }

    Content content(const Space& space, bool marker) {
        Content c;
        c.kind = tag(Kind::Projection);
        c.target = target();
        c.role = tag(Role::Participant);
        c.property = text();
        c.context = text();
        if (marker) return c;
        c.cardinality = tag(Cardinality::Exclusive);
        if (flag()) c.object = target();
        if (flag()) c.account = Account{key()};
        if (flag()) c.observed_at = tick();
        c.valid = {endpoint(), endpoint(), flag(), tag(Precision::Year)};
        c.text = text();
        c.embedding_recipe = text();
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
        c.access = text();
        c.topic = text();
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
        if (flag()) c.coverage = Coverage{space, text(), number()};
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
            r.content.access = text();
            r.content.cardinality = tag(Cardinality::Exclusive);
        }
        return r;
    }

    void end() const { require(m_tail.empty()); }

private:
    std::string_view m_tail;
};

Header decode_header(const std::string& bytes, const Space& space) {
    Reader in(bytes, header_magic);
    Header h;
    h.cut.space = {in.text(), ScopeId{in.text()}};
    require(h.cut.space == space);
    h.cut.sequence = in.number();
    h.high = in.number();
    h.policy = in.number();
    h.quarantined = in.flag();
    for (auto i = in.uint32_field(); i; --i) {
        auto topic = in.text();
        require(h.coverage.emplace(std::move(topic), in.number()).second);
    }
    in.end();
    require(h.high < std::numeric_limits<std::uint64_t>::max() && h.high <= h.cut.sequence && h.policy);
    return h;
}

Slot decode_row(const std::string& bytes, const Header& h, RecordId id) {
    Reader in(bytes, row_magic);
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

class Durable final : public Backend {
    using Table = mdbxc::KeyValueTable<std::uint64_t, std::string>;
public:
    Durable(std::shared_ptr<MdbxStorageContext> context, const Space& space,
            const std::string& prefix, Open mode) : m_context(std::move(context)) {
        if (!m_context || !is_valid_conversation_namespace(prefix) || space.instance.empty()
            || space.scope.empty() || space.instance.size() > 256 || space.scope.value().size() > 256
            || (mode != Open::Create && mode != Open::Existing && mode != Open::Restored)) {
            throw std::invalid_argument("Invalid revision attachment");
        }
        auto connection = m_context->connection();
        const auto name = prefix + "_revision_r1";
        // Preflight before a creating constructor can reconfigure an empty
        // foreign DBI. The host excludes concurrent namespace creation.
        {
            auto txn = connection->transaction(mdbxc::TransactionMode::READ_ONLY);
            mdbx_detail::check_db_flags(name, mdbxc::get_mdbx_flags<std::uint64_t>(), txn);
            txn.commit();
        }
        if (mode == Open::Create) {
            m_table = std::make_unique<Table>(connection, name);
            auto txn = connection->transaction(mdbxc::TransactionMode::WRITABLE);
            require(m_table->empty(txn));
            Header h;
            h.cut.space = space;
            require(m_table->insert(0, encode(h), txn));
            txn.commit();
        } else {
            // Explicit empty extra flags: existing only. The key template
            // supplies the physical ordering, including on the pinned version.
            m_table.reset(new Table(connection, name, {}));
            if (mode == Open::Restored) {
                auto txn = connection->transaction(mdbxc::TransactionMode::WRITABLE);
                auto h = header(space, txn);
                if (!h.quarantined) {
                    require(h.cut.sequence != std::numeric_limits<std::uint64_t>::max());
                    ++h.cut.sequence;
                    h.quarantined = true;
                    m_table->insert_or_assign(0, encode(h), txn);
                }
                txn.commit();
            }
        }
    }

    void refresh(State& state) override {
        auto txn = m_context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        auto h = header(state.header.cut.space, txn);
        if (m_loaded && h.cut == state.header.cut) {
            require(h.policy == state.header.policy && h.high == state.header.high
                && h.quarantined == state.header.quarantined && h.coverage == state.header.coverage);
            return;
        }
        State fresh;
        fresh.header = std::move(h);
        std::string bytes;
        for (std::uint64_t i = 1; i <= fresh.header.high; ++i) {
            require(m_table->try_get(i, bytes, txn));
            const RecordId id{i};
            fresh.rows.emplace(id, decode_row(bytes, fresh.header, id));
        }
        fresh.validate();
        fresh.rebuild();
        state = std::move(fresh);
        m_loaded = true;
    }

    bool commit(const Header& expected, const Delta& delta) override {
        auto txn = m_context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
        const auto current = header(expected.cut.space, txn);
        if (!(current.cut == expected.cut)) return false;
        require(current.high == expected.high && current.policy == expected.policy
            && current.quarantined == expected.quarantined && current.coverage == expected.coverage);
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
            auto bytes = encode(change.second);
            const auto key = change.first.value();
            if (key > current.high) require(m_table->insert(key, bytes, txn));
            else m_table->insert_or_assign(key, bytes, txn);
        }
        m_table->insert_or_assign(0, encode(delta.header), txn);
        txn.commit();
        return true;
    }

private:
    Header header(const Space& space, const mdbxc::Transaction& txn) const {
        std::string bytes;
        require(m_table->try_get(0, bytes, txn));
        auto h = decode_header(bytes, space);
        require(m_table->count(txn) == h.high + 1);
        return h;
    }

    std::shared_ptr<MdbxStorageContext> m_context;
    std::unique_ptr<Table> m_table;
    bool m_loaded = false;
};

} // namespace

std::unique_ptr<RevisionStore> MdbxRevisionStore::open(
        std::shared_ptr<MdbxStorageContext> context, Space space, std::string prefix, Open mode) {
    auto backend = std::make_unique<Durable>(std::move(context), space, prefix, mode);
    return std::unique_ptr<RevisionStore>(new RevisionStore(
        std::move(space), std::move(backend), mode == Open::Restored));
}

} // namespace agent_memory::revision
