// Included only by the separately built projection qualification executable.
// Reuses the authored stream, comparator and unchanged in-memory oracle above.
// This is an experimental companion DBI, never an adopted storage profile.
namespace projection_experiment {
constexpr std::size_t kMaxRecord = 64 * kMiB;
constexpr std::uint64_t kMaxEntries = 65536;
constexpr const char* kTable = "qualification_current_v1";
using Buffer = am::ByteBuffer;
using Snapshot = cd::CurrentCheckpointState;
am::ByteView bytes(const Buffer& value) { return {value.data(), value.size()}; }
MDBX_val raw(am::ByteView value) { return {const_cast<std::uint8_t*>(value.data), value.size}; }
void checked(int code) { require(code == MDBX_SUCCESS, mdbx_strerror(code)); }
struct Writer final {
    Buffer data;
    void number(std::uint64_t value) {
        require(data.size() <= kMaxRecord - 8, "projection record exceeds byte cap");
        for(int shift = 56; shift >= 0; shift -= 8) data.push_back(static_cast<std::uint8_t>(value >> shift));
    }
    void text(const std::string& value) {
        require(value.size() <= 4096, "projection identity exceeds cap");
        number(value.size()); data.insert(data.end(), value.begin(), value.end());
    }
    void ref(const am::EntryRef& value, const am::ConversationRef& owner = conversation()) {
        require(value.conversation == owner || !value.entry.value(), "foreign projection ref");
        number(value.entry.value()); number(value.revision.value());
    }
    void optional_ref(const std::optional<am::EntryRef>& value, const am::ConversationRef& owner = conversation()) {
        number(value ? 1 : 0); if(value) ref(*value, owner);
    }
};
struct Reader final {
    am::ByteView data;
    std::size_t at = 0;
    explicit Reader(am::ByteView value) : data(value) { require(data.size <= kMaxRecord, "oversized projection"); }
    std::uint64_t number() {
        require(at <= data.size && data.size - at >= 8, "truncated projection");
        std::uint64_t result = 0;
        for(unsigned i = 0; i < 8; ++i) result = (result << 8) | data.data[at++];
        return result;
    }
    std::string text() {
        const auto size = number();
        require(size <= 4096 && size <= data.size - at, "invalid projection text length");
        std::string result(reinterpret_cast<const char*>(data.data + at), static_cast<std::size_t>(size));
        at += static_cast<std::size_t>(size); return result;
    }
    am::EntryRef ref(const am::ConversationRef& owner = conversation()) {
        const auto entry = number(), revision = number();
        require(entry <= kMaxEntries && (entry || !revision), "invalid projection entry ref");
        return entry ? am::EntryRef{owner, am::EntryId{entry}, am::EventRevision{revision}} : am::EntryRef{};
    }
    std::optional<am::EntryRef> optional_ref(const am::ConversationRef& owner = conversation()) {
        const auto present = number(); require(present <= 1, "invalid optional tag");
        return present ? std::optional<am::EntryRef>{ref(owner)} : std::nullopt;
    }
    void end() const { require(at == data.size, "trailing projection bytes"); }
};
Buffer key(std::uint64_t kind, std::uint64_t id, std::uint64_t generation) {
    Writer out; out.number(kind); out.number(id); out.number(generation); return std::move(out.data);
}
cd::Digest projection_digest(const cd::Profile& profile, am::ByteView k, am::ByteView body) {
    am::Sha256Accumulator hash;
    hash.update("qualification-current-v1/fold1"); hash.update(cd::kSchemaMarker);
    Writer identity; identity.text(profile.allocation_namespace);
    identity.data.insert(identity.data.end(), profile.incarnation.begin(), profile.incarnation.end());
    identity.number(k.size); identity.data.insert(identity.data.end(), k.data, k.data + k.size);
    identity.number(body.size);
    hash.update({reinterpret_cast<const char*>(identity.data.data()), identity.data.size()});
    if(body.size) hash.update({reinterpret_cast<const char*>(body.data), body.size});
    return hash.finish();
}
Buffer wrap_projection(const cd::Profile& profile, const Buffer& k, const Buffer& body) {
    require(body.size() <= kMaxRecord - 48, "projection body exceeds cap");
    Writer out; out.number(1); out.number(body.size()); out.data.insert(out.data.end(), body.begin(), body.end());
    const auto digest = projection_digest(profile, bytes(k), bytes(body));
    out.data.insert(out.data.end(), digest.begin(), digest.end()); return std::move(out.data);
}
void encode_header(Writer& out, const Snapshot& state, unsigned interval) {
    out.text("qualification-current-v1/fold1"); out.text(cd::kSchemaMarker);
    out.text(state.conversation.allocation_namespace); out.number(state.conversation.id.value());
    out.text(state.scope.value()); out.text(state.policy_binding);
    out.number(interval); out.number(state.frontier); out.number(state.next_entry);
}
Snapshot decode_header(Reader& in, const cd::Profile& profile, unsigned interval) {
    require(in.text() == "qualification-current-v1/fold1" && in.text() == cd::kSchemaMarker &&
        in.text() == conversation().allocation_namespace && in.number() == conversation().id.value() &&
        in.text() == access().scope.value() && in.text() == access().policy_binding && in.number() == interval,
        "projection identity/version mismatch");
    Snapshot result; result.incarnation = profile.incarnation; result.conversation = conversation();
    result.scope = access().scope; result.policy_binding = access().policy_binding;
    result.frontier = in.number(); result.next_entry = in.number();
    require(result.frontier && result.frontier <= profile.generation && result.next_entry &&
        result.next_entry <= kMaxEntries + 1, "invalid projection frontier/count");
    return result;
}
Buffer encode_occurrence(const cd::CurrentOccurrenceState& state) {
    Writer out; out.number(state.root); out.number(static_cast<unsigned>(state.type));
    out.optional_ref(state.content_ref); out.ref(state.selected); return std::move(out.data);
}
cd::CurrentOccurrenceState decode_occurrence(Reader& in) {
    cd::CurrentOccurrenceState result; result.root = in.number(); const auto type = in.number();
    require(result.root <= kMaxEntries && type <= 6, "invalid occurrence root/type");
    result.type = static_cast<int>(type); result.content_ref = in.optional_ref(); result.selected = in.ref();
    return result;
}
Buffer encode_root(const cd::CurrentRootState& root, const am::ConversationRef& owner = conversation()) {
    Writer out; out.ref(root.view.origin, owner); out.ref(root.view.state, owner);
    out.optional_ref(root.view.content_ref, owner);
    out.number(static_cast<unsigned>(root.view.status)); out.number(root.view.is_snapshot_origin ? 1 : 0);
    out.number(root.root_bytes); out.number(root.state_bytes); out.number(root.content_bytes); return std::move(out.data);
}
cd::CurrentRootState decode_root(Reader& in, const am::ConversationRef& owner = conversation()) {
    cd::CurrentRootState result; result.view.origin = in.ref(owner); result.view.state = in.ref(owner);
    result.view.content_ref = in.optional_ref(owner); const auto status = in.number(), snapshot = in.number();
    require(status <= 2 && snapshot <= 1 && result.view.origin.entry.value(), "invalid materialized root");
    result.view.status = static_cast<am::ConversationMessageState>(status); result.view.is_snapshot_origin = snapshot != 0;
    result.root_bytes = in.number(); result.state_bytes = in.number(); result.content_bytes = in.number();
    require(result.root_bytes <= kMaxRecord && result.state_bytes <= kMaxRecord && result.content_bytes <= kMaxRecord,
        "invalid root byte charge");
    return result;
}
Buffer encode_snapshot(const Snapshot& state, unsigned interval) {
    Writer out; encode_header(out, state, interval); out.number(state.occurrences.size());
    for(const auto& item : state.occurrences) {
        out.number(item.first); const auto body = encode_occurrence(item.second);
        out.data.insert(out.data.end(), body.begin(), body.end());
    }
    out.number(state.roots.size());
    for(const auto& item : state.roots) {
        out.number(item.first); const auto body = encode_root(item.second);
        out.data.insert(out.data.end(), body.begin(), body.end());
    }
    require(out.data.size() <= kMaxRecord, "snapshot exceeds record cap"); return std::move(out.data);
}
Snapshot decode_snapshot(am::ByteView body, const cd::Profile& profile, unsigned interval) {
    Reader in(body); auto result = decode_header(in, profile, interval); const auto count = in.number();
    require(count == result.next_entry - 1 && count <= kMaxEntries, "invalid snapshot occurrence count");
    for(std::uint64_t id = 1; id <= count; ++id) {
        require(in.number() == id, "noncanonical snapshot occurrence order");
        result.occurrences.emplace(id, decode_occurrence(in));
    }
    const auto roots = in.number(); require(roots <= count, "invalid snapshot root count");
    std::uint64_t previous = 0;
    for(std::uint64_t index = 0; index < roots; ++index) {
        const auto id = in.number(); require(id > previous && id <= count, "noncanonical root order");
        auto root = decode_root(in); require(root.view.origin.entry.value() == id, "root key mismatch");
        result.roots.emplace(id, std::move(root)); previous = id;
    }
    in.end(); return result;
}
struct Cursor final {
    MDBX_cursor* value = nullptr;
    Cursor(MDBX_txn* txn, MDBX_dbi dbi) { checked(mdbx_cursor_open(txn, dbi, &value)); }
    ~Cursor() { mdbx_cursor_close(value); }
};
struct Metrics final { std::uint64_t rows = 0, bytes = 0, put_rows = 0, put_bytes = 0; };
class Projection final {
public:
    std::shared_ptr<am::MdbxStorageContext> context;
    std::unique_ptr<cd::MdbxConversationDurable> sink;
    cd::CurrentProjectionExperiment experiment;
    Metrics metrics;
    unsigned interval;
    MDBX_dbi dbi = 0, metadata = 0;
    bool fail_before_commit = false;
    bool crash_before_commit = false;
    static Projection* publisher;
    Projection(const std::string& path, unsigned checkpoint_interval, bool initialize, bool publish = false)
        : interval(checkpoint_interval) {
        require(interval == 0 || interval == 128 || interval == 1024, "unsupported checkpoint interval");
        mdbxc::Config config;
        config.pathname = path; config.no_subdir = true; config.relative_to_exe = false;
        config.max_dbs = 96; config.size_upper = 256 * kMiB; config.growth_step = kMiB;
        config.sync_durable = true; config.writemap_mode = false;
        context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
        MDBX_envinfo info{};
        checked(mdbx_env_info_ex(context->connection()->env_handle(), nullptr, &info, sizeof(info)));
        cd::DurableOptions options(context, conversation().allocation_namespace,
            {4, 65536, 1024, 256 * kMiB, 65536, 256 * kMiB}, {info.mi_geo.upper, info.mi_geo.grow});
        options.allow_initialize = initialize; options.other_profile_peak_dbis = 1;
        options.max_live_bytes = options.max_read_raw_bytes = 256 * kMiB;
        cd::QualificationHooks hooks; hooks.projection_experiment = &experiment; hooks.after_current_read = observe_read;
        if(publish) { publisher = this; hooks.publish_projection = publish_callback; }
        sink = std::make_unique<cd::MdbxConversationDurable>(std::move(options), hooks);
        auto txn = context->connection()->transaction(initialize ? mdbxc::TransactionMode::WRITABLE :
            mdbxc::TransactionMode::READ_ONLY);
        checked(mdbx_dbi_open(txn.handle(), "agent_memory_conversation_meta_v1", MDBX_DB_DEFAULTS, &metadata));
        checked(mdbx_dbi_open(txn.handle(), kTable, initialize ? MDBX_CREATE : MDBX_DB_DEFAULTS, &dbi));
        txn.commit();
    }
    ~Projection() { if(publisher == this) publisher = nullptr; }
    cd::Profile profile(MDBX_txn* txn) {
        const auto k = cd::encode_profile_key(); auto input = raw(bytes(k)); MDBX_val value{};
        checked(mdbx_get(txn, metadata, &input, &value));
        return cd::decode_profile_value({static_cast<const std::uint8_t*>(value.iov_base), value.iov_len});
    }
    void put(MDBX_txn* txn, const cd::Profile& profile, const Buffer& k, const Buffer& body) {
        const auto wrapped = wrap_projection(profile, k, body);
        auto input = raw(bytes(k)), output = raw(bytes(wrapped)); checked(mdbx_put(txn, dbi, &input, &output, MDBX_UPSERT));
        ++metrics.put_rows; metrics.put_bytes += k.size() + wrapped.size();
    }
    am::ByteView unwrap(const cd::Profile& profile, const MDBX_val& k, const MDBX_val& value) {
        ++metrics.rows; metrics.bytes += k.iov_len + value.iov_len;
        require(metrics.bytes <= 256 * kMiB && metrics.rows <= 262144, "projection read budget exceeded");
        Reader in({static_cast<const std::uint8_t*>(value.iov_base), value.iov_len});
        require(in.number() == 1, "unsupported projection wrapper"); const auto size = in.number();
        require(in.data.size >= 48 && size == in.data.size - 48, "invalid projection framing");
        const am::ByteView body{in.data.data + 16, static_cast<std::size_t>(size)};
        const auto expected = projection_digest(profile, {static_cast<const std::uint8_t*>(k.iov_base), k.iov_len}, body);
        require(std::equal(expected.begin(), expected.end(), in.data.data + 16 + size), "projection integrity mismatch");
        return body;
    }
    std::optional<am::ByteView> get(MDBX_txn* txn, const cd::Profile& profile, const Buffer& k) {
        auto input = raw(bytes(k)); MDBX_val value{}; const auto code = mdbx_get(txn, dbi, &input, &value);
        if(code == MDBX_NOTFOUND) return std::nullopt;
        checked(code); return unwrap(profile, input, value);
    }
    std::optional<std::pair<std::uint64_t, am::ByteView>> selected(MDBX_txn* txn, const cd::Profile& profile,
        std::uint64_t kind, std::uint64_t id, std::uint64_t frontier) {
        Cursor cursor(txn, dbi); const auto wanted = key(kind, id, frontier);
        auto k = raw(bytes(wanted)); MDBX_val value{};
        auto code = mdbx_cursor_get(cursor.value, &k, &value, MDBX_SET_RANGE);
        if(code == MDBX_NOTFOUND) code = mdbx_cursor_get(cursor.value, &k, &value, MDBX_LAST);
        else if(code == MDBX_SUCCESS && (k.iov_len != wanted.size() ||
            !std::equal(wanted.begin(), wanted.end(), static_cast<const std::uint8_t*>(k.iov_base))))
            code = mdbx_cursor_get(cursor.value, &k, &value, MDBX_PREV);
        if(code == MDBX_NOTFOUND) return std::nullopt;
        checked(code);
        Reader in({static_cast<const std::uint8_t*>(k.iov_base), k.iov_len});
        const auto actual_kind = in.number(), actual_id = in.number(), generation = in.number(); in.end();
        if(actual_kind != kind || actual_id != id || generation > frontier) return std::nullopt;
        return std::pair<std::uint64_t, am::ByteView>{generation, unwrap(profile, k, value)};
    }
    Snapshot header(MDBX_txn* txn, const cd::Profile& profile, std::uint64_t frontier) {
        const auto row = selected(txn, profile, 4, 0, frontier);
        require(row.has_value(), "projection frontier unavailable; use bounded full-fold fallback");
        Reader in(row->second); auto state = decode_header(in, profile, interval); in.end();
        require(state.frontier == row->first, "projection generation/key mismatch"); return state;
    }
    Snapshot load(MDBX_txn* txn, const cd::Profile& profile, std::uint64_t frontier,
        bool roots_only = false, std::uint64_t seek = 0, std::size_t page = 32) {
        if(interval) {
            const auto row = selected(txn, profile, 1, 0, frontier);
            require(row.has_value(), "checkpoint unavailable");
            auto state = decode_snapshot(row->second, profile, interval);
            require(state.frontier == row->first, "checkpoint generation/key mismatch"); return state;
        }
        auto state = header(txn, profile, frontier);
        require(state.frontier == frontier, "materialized frontier requires bounded fallback");
        if(!roots_only) for(std::uint64_t id = 1; id < state.next_entry; ++id) {
            const auto row = selected(txn, profile, 2, id, frontier); require(row.has_value(), "membership row missing");
            Reader in(row->second); state.occurrences.emplace(id, decode_occurrence(in)); in.end();
        }
        // Distinct root IDs are discovered by seek, not by scanning occurrence IDs.
        Cursor cursor(txn, dbi); auto wanted = key(3, seek + 1, 0); auto k = raw(bytes(wanted)); MDBX_val value{};
        auto code = mdbx_cursor_get(cursor.value, &k, &value, MDBX_SET_RANGE);
        while(code == MDBX_SUCCESS) {
            Reader key_reader({static_cast<const std::uint8_t*>(k.iov_base), k.iov_len});
            const auto kind = key_reader.number(), id = key_reader.number();
            static_cast<void>(key_reader.number()); key_reader.end();
            if(kind != 3) break;
            const auto row = selected(txn, profile, 3, id, frontier);
            if(row) {
                Reader in(row->second); auto root = decode_root(in); in.end();
                require(root.view.origin.entry.value() == id, "materialized root/key mismatch");
                state.roots.emplace(id, std::move(root));
                if(roots_only && state.roots.size() >= page + 1) break;
            }
            wanted = key(3, id + 1, 0); k = raw(bytes(wanted));
            code = mdbx_cursor_get(cursor.value, &k, &value, MDBX_SET_RANGE);
        }
        if(code != MDBX_NOTFOUND) checked(code); return state;
    }
    Snapshot capture(MDBX_txn* txn, std::uint64_t frontier, const Snapshot* resume = nullptr) {
        Snapshot state; experiment = {}; experiment.transaction = txn; experiment.capture = &state;
        experiment.capture_only = true; experiment.resume = resume; experiment.strict_prefix = false;
        const auto result = sink->read_current_at(access(), conversation(), limits(32, true), frontier);
        experiment = {}; require(result.status == am::ConversationReadStatus::Complete, "projection construction refused");
        return state;
    }
    void save(MDBX_txn* txn, const cd::Profile& profile, const Snapshot& state, const Snapshot* previous = nullptr) {
        if(interval) put(txn, profile, key(1, 0, state.frontier), encode_snapshot(state, interval));
        else {
            for(const auto& item : state.occurrences) {
                const auto body = encode_occurrence(item.second);
                const auto prior = previous ? previous->occurrences.find(item.first) : state.occurrences.end();
                if(!previous || prior == previous->occurrences.end() || encode_occurrence(prior->second) != body)
                    put(txn, profile, key(2, item.first, state.frontier), body);
            }
            for(const auto& item : state.roots) {
                const auto body = encode_root(item.second);
                const auto prior = previous ? previous->roots.find(item.first) : state.roots.end();
                if(!previous || prior == previous->roots.end() || encode_root(prior->second) != body)
                    put(txn, profile, key(3, item.first, state.frontier), body);
            }
        }
        Writer out; encode_header(out, state, interval); put(txn, profile, key(4, 0, state.frontier), out.data);
    }
    static void publish_callback(MDBX_txn* txn, const cd::Profile& profile, const am::ConversationRef& ref, bool correction) {
        require(publisher && ref == conversation(), "projection publication context mismatch");
        publisher->publish(txn, profile, correction);
    }
    void publish(MDBX_txn* txn, const cd::Profile& profile, bool correction) {
        metrics.rows = metrics.bytes = 0;
        if(interval && !correction && profile.generation > 1 && profile.generation % interval != 0) {
            auto state = header(txn, profile, profile.generation - 1);
            require(state.frontier == profile.generation - 1, "stale checkpoint publication");
            state.frontier = profile.generation;
            // This qualification environment contains exactly one conversation.
            state.next_entry = profile.entry_count + 1;
            Writer out; encode_header(out, state, interval); put(txn, profile, key(4, 0, state.frontier), out.data);
            if(crash_before_commit) std::_Exit(41);
            if(fail_before_commit) throw std::runtime_error("injected atomic projection rollback");
            return;
        }
        std::optional<Snapshot> previous;
        if(profile.generation > 1) {
            auto published = header(txn, profile, profile.generation - 1);
            require(published.frontier == profile.generation - 1, "stale projection cannot publish");
            previous = load(txn, profile, profile.generation - 1);
        }
        auto state = capture(txn, profile.generation, correction || !previous ? nullptr : &*previous);
        if(!interval || correction || profile.generation == 1 || profile.generation % interval == 0)
            save(txn, profile, state, previous ? &*previous : nullptr);
        else { Writer out; encode_header(out, state, interval); put(txn, profile, key(4, 0, state.frontier), out.data); }
        if(crash_before_commit) std::_Exit(41);
        if(fail_before_commit) throw std::runtime_error("injected atomic projection rollback");
    }
    am::ConversationReadResult read(std::uint64_t frontier, std::uint64_t seek, bool strict, std::size_t page = 32) {
        metrics = {}; auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto p = profile(txn.handle()); if(!frontier) frontier = p.generation;
        const auto published = header(txn.handle(), p, p.generation);
        require(published.frontier == p.generation, "external writer left stale projection");
        std::optional<Snapshot> state;
        try { state = load(txn.handle(), p, frontier, !interval && !strict, seek, page); }
        catch(const std::runtime_error& error) {
            // Only a historically unavailable frontier may use the conformant
            // fallback. Corrupt/missing projection rows never silently succeed.
            const std::string message = error.what();
            if(message != "projection frontier unavailable; use bounded full-fold fallback" &&
                message != "materialized frontier requires bounded fallback") throw;
        }
        experiment = {}; experiment.transaction = txn.handle(); experiment.resume = state ? &*state : nullptr;
        experiment.strict_prefix = strict; experiment.materialized_page = state && !interval && !strict;
        const auto result = sink->read_current_at(access(), conversation(), limits(page, true), frontier, seek);
        experiment = {}; return result;
    }
    void scrub() {
        // Full stored-row integrity/framing sweep, including witness/provenance.
        // Not a replacement for replay/semantic validation of an adversarial writer.
        auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto p = profile(txn.handle());
        const char* names[] = {"agent_memory_conversation_meta_v1", "agent_memory_conversation_events_v1",
            "agent_memory_conversation_sources_v1"};
        for(unsigned table = 0; table < 3; ++table) {
            MDBX_dbi canonical{}; checked(mdbx_dbi_open(txn.handle(), names[table], MDBX_DB_DEFAULTS, &canonical));
            Cursor cursor(txn.handle(), canonical); MDBX_val k{}, value{};
            auto code = mdbx_cursor_get(cursor.value, &k, &value, MDBX_FIRST);
            while(code == MDBX_SUCCESS) {
                const auto body = cd::unwrap_value(p, static_cast<cd::TableKind>(table + 1),
                    {static_cast<const std::uint8_t*>(k.iov_base), k.iov_len},
                    {static_cast<const std::uint8_t*>(value.iov_base), value.iov_len});
                if(table == 1) {
                    require(k.iov_len >= 2, "invalid canonical key");
                    if(static_cast<const std::uint8_t*>(k.iov_base)[1] == 1) {
                        const auto row = cd::decode_revision_row(body);
                        static_cast<void>(am::deserialize_conversation_envelope(bytes(row.frame)));
                    } else static_cast<void>(cd::decode_generation_row(body));
                } else if(table == 2) {
                    const auto source = cd::decode_source_row(body);
                    cd::validate_logical_source_key(bytes(source.key));
                    static_cast<void>(cd::decode_witness(bytes(source.witness)));
                }
                code = mdbx_cursor_get(cursor.value, &k, &value, MDBX_NEXT);
            }
            require(code == MDBX_NOTFOUND, "scrub cursor failed");
        }
    }
    std::uint64_t live_pages() {
        auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        std::uint64_t total = 0;
        for(const auto* name : {"agent_memory_conversation_meta_v1", "agent_memory_conversation_events_v1",
            "agent_memory_conversation_sources_v1", kTable}) {
            MDBX_dbi table{}; checked(mdbx_dbi_open(txn.handle(), name, MDBX_DB_DEFAULTS, &table));
            MDBX_stat stat{}; checked(mdbx_dbi_stat(txn.handle(), table, &stat, sizeof(stat)));
            total += (stat.ms_branch_pages + stat.ms_leaf_pages + stat.ms_overflow_pages) * stat.ms_psize;
        }
        return total;
    }
};
Projection* Projection::publisher = nullptr;
void prepare(const std::string& path, unsigned interval, bool report = true) {
    Projection store(path, interval, true); const auto start = Clock::now(); const auto writes = written_bytes();
    auto txn = store.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    const auto profile = store.profile(txn.handle());
    require(!store.get(txn.handle(), profile, key(0, 0, 0)), "refuse to overwrite existing experiment");
    store.put(txn.handle(), profile, key(0, 0, 0), Buffer{'Q', 'C', 1});
    if(interval) {
        // The legacy fixture has one stream. Validate the dense ledger before
        // reusing a suffix: an older EntryId can change at any Correction frontier.
        constexpr std::uint64_t max_ledger_rows = 262144;
        require(profile.conversation_count == 1 && profile.generation &&
            profile.generation <= max_ledger_rows && profile.generation - 1 == profile.revision_count,
            "legacy checkpoint preparation requires one bounded conversation ledger");
        MDBX_dbi events{};
        checked(mdbx_dbi_open(txn.handle(), "agent_memory_conversation_events_v1", MDBX_DB_DEFAULTS, &events));
        const auto prefix = cd::value_digest_prefix(profile, cd::TableKind::Events);
        Snapshot state;
        std::uint64_t next_entry = 1;
        for(std::uint64_t generation = 1; generation <= profile.generation; ++generation) {
            const auto encoded = cd::generation_key_bytes(generation);
            const am::ByteView ledger_key{encoded.data(), encoded.size()};
            auto input = raw(ledger_key);
            MDBX_val value{};
            checked(mdbx_get(txn.handle(), events, &input, &value));
            const am::ByteView ledger_value{static_cast<const std::uint8_t*>(value.iov_base), value.iov_len};
            const auto row = cd::decode_generation_row(cd::unwrap_value(profile, cd::TableKind::Events,
                ledger_key, ledger_value, cd::kMaxGenerationValueBytes, nullptr, &prefix));
            require(row.conversation == conversation() &&
                ((generation == 1) == (row.kind == cd::GenerationKind::Create)), "invalid checkpoint ledger stream");
            const bool is_correction = row.kind == cd::GenerationKind::Correction;
            if(row.kind == cd::GenerationKind::Import) {
                require(row.entry && row.entry->first.value() == next_entry && row.entry->second.value() == 1,
                    "invalid checkpoint ledger admission");
                ++next_entry;
            } else if(is_correction) {
                require(row.entry && row.entry->first.value() < next_entry && row.entry->second.value() > 1,
                    "invalid checkpoint ledger correction");
            }
            if(generation != 1 && !is_correction && generation % interval != 0) continue;

            // Persist each Correction frontier itself, not just the next scheduled
            // anchor, so a pin between them cannot reuse the pre-correction state.
            state = store.capture(txn.handle(), generation, generation == 1 || is_correction ? nullptr : &state);
            require(state.next_entry == next_entry, "checkpoint disagrees with ledger admission count");
            if(is_correction) {
                const auto occurrence = state.occurrences.find(row.entry->first.value());
                require(occurrence != state.occurrences.end() && occurrence->second.selected.revision == row.entry->second,
                    "checkpoint disagrees with ledger correction revision");
            }
            store.save(txn.handle(), profile, state);
        }
        require(next_entry == profile.entry_count + 1, "checkpoint ledger count disagrees with profile");
        // A final publication marker is not an extra checkpoint at the endpoint.
        Writer out; state.frontier = profile.generation; state.next_entry = next_entry;
        encode_header(out, state, interval);
        store.put(txn.handle(), profile, key(4, 0, profile.generation), out.data);
    } else store.save(txn.handle(), profile, store.capture(txn.handle(), profile.generation));
    MDBX_stat stat{}; checked(mdbx_dbi_stat(txn.handle(), store.dbi, &stat, sizeof(stat))); txn.commit();
    if(!report) return;
    const auto elapsed = elapsed_ms(start);
    std::cout << "{\"mode\":\"projection-prepare\",\"interval\":" << interval << ",\"generation\":" << profile.generation
        << ",\"build_ms\":" << elapsed << ",\"put_rows\":" << store.metrics.put_rows
        << ",\"put_logical_bytes\":" << store.metrics.put_bytes << ",\"process_write_bytes\":" << written_bytes() - writes
        << ",\"derived_live_page_bytes\":" << (stat.ms_branch_pages + stat.ms_leaf_pages + stat.ms_overflow_pages) * stat.ms_psize
        << ",\"peak_rss_bytes\":" << peak_rss() << "}\n";
}
void query(const std::string& path, unsigned interval, bool strict, std::size_t repeats, bool paginate) {
    const auto open_start = Clock::now(); Projection store(path, interval, false); const auto open_ms = elapsed_ms(open_start);
    std::vector<double> samples; std::uint64_t rows = 0, decodes = 0, projection_rows = 0, projection_bytes = 0, messages = 0;
    g_allocations = g_allocated_bytes = 0; g_count_allocations = true;
    for(std::size_t repeat = 0; repeat < repeats; ++repeat) {
        std::uint64_t seek = 0; const auto start = Clock::now();
        do {
            g_read_work = {}; auto result = store.read(0, seek, strict);
            require(result.status == am::ConversationReadStatus::Complete || result.status == am::ConversationReadStatus::Partial,
                "projection query refused");
            rows += g_read_work.physical_rows; decodes += g_read_work.frame_decodes;
            projection_rows += store.metrics.rows; projection_bytes += store.metrics.bytes;
            messages += result.messages.size();
            if(!paginate || !result.continuation) break;
            require(!result.messages.empty(), "projection pagination made no progress");
            seek = result.messages.back().origin.entry.value();
        } while(true);
        samples.push_back(elapsed_ms(start));
    }
    g_count_allocations = false;
    std::cout << "{\"mode\":\"projection-query\",\"interval\":" << interval << ",\"strict\":" << strict
        << ",\"paginate\":" << paginate << ",\"open_ms\":" << open_ms << ",\"first_ms\":" << samples.front()
        << ",\"max_ms\":" << *std::max_element(samples.begin(), samples.end())
        << ",\"canonical_rows\":" << rows << ",\"frame_decodes\":" << decodes
        << ",\"projection_rows\":" << projection_rows << ",\"projection_bytes\":" << projection_bytes
        << ",\"messages\":" << messages << ",\"allocations\":" << g_allocations
        << ",\"allocated_bytes\":" << g_allocated_bytes << ",\"peak_rss_bytes\":" << peak_rss() << ",\"samples_ms\":[";
    for(std::size_t i = 0; i < samples.size(); ++i) { if(i) std::cout << ','; std::cout << samples[i]; }
    std::cout << "],"; latency("latency", samples); std::cout << "}\n";
}
void write_probe(const std::string& path, unsigned interval, std::size_t count, bool publish) {
    // Run only on a disposable copy. The same source IDs and root corrections
    // are used in each baseline/candidate arm; no oracle or reads inside timers.
    Projection store(path, interval, false, publish); std::vector<double> admissions, corrections;
    const auto write_start = written_bytes(); const auto live_before = store.live_pages();
    const am::EntryRef root{conversation(), am::EntryId{std::uint64_t{1}}, am::EventRevision{std::uint64_t{1}}};
    for(std::size_t i = 0; i < count; ++i) {
        auto input = observation(1000000 + i, "synchronous-write-probe");
        const auto start = Clock::now(); const auto result = store.sink->import_observation(access(), input);
        admissions.push_back(elapsed_ms(start)); require(result.status == am::ConversationWriteStatus::Applied, "write probe admission");
    }
    const auto admission_writes = written_bytes() - write_start;
    const auto correction_start = written_bytes();
    am::EventRevision previous = root.revision;
    for(std::size_t i = 0; i < count; ++i) {
        auto row = store.sink->read_exact(access(), {conversation(), root.entry, previous});
        require(row.records.size() == 1, "write probe read origin");
        auto envelope = std::move(row.records.front().envelope);
        envelope.metadata.ref.revision = am::EventRevision{previous.value() + 1};
        auto& payload = std::get<am::ConversationPayload>(envelope.payload);
        if(auto* value = std::get_if<am::ConversationMessageCreated>(&payload)) value->content.text = "correction-" + std::to_string(i);
        else std::get<am::ConversationSnapshotObserved>(payload).content.text = "correction-" + std::to_string(i);
        const auto start = Clock::now(); const auto result = store.sink->correct(access(), envelope, previous, "screen-correction");
        corrections.push_back(elapsed_ms(start)); require(result.status == am::ConversationWriteStatus::Applied, "write probe correction");
        previous = result.ref->revision;
    }
    std::cout << "{\"mode\":\"projection-write\",\"interval\":" << interval << ",\"publish\":" << publish
        << ",\"admission_process_write_bytes\":" << admission_writes
        << ",\"correction_process_write_bytes\":" << written_bytes() - correction_start
        << ",\"projection_put_rows\":" << store.metrics.put_rows << ",\"projection_put_bytes\":" << store.metrics.put_bytes
        << ",\"live_before_bytes\":" << live_before << ",\"live_after_bytes\":" << store.live_pages()
        << ",\"admission_samples_ms\":[";
    for(std::size_t i = 0; i < admissions.size(); ++i) { if(i) std::cout << ','; std::cout << admissions[i]; }
    std::cout << "],\"correction_samples_ms\":[";
    for(std::size_t i = 0; i < corrections.size(); ++i) { if(i) std::cout << ','; std::cout << corrections[i]; }
    std::cout << "],"; latency("admission", admissions); std::cout << ','; latency("correction", corrections); std::cout << "}\n";
}
#if defined(_WIN32)
void memory_probe(const std::string& path, unsigned interval, bool strict) {
    Projection store(path, interval, false); am::qualification::WorkingSetMonitor monitor(path);
    const auto baseline = monitor.baseline(); monitor.begin(1);
    for(unsigned repeat = 0; repeat < 3; ++repeat) {
        const auto result = store.read(0, 0, strict);
        require(result.status == am::ConversationReadStatus::Complete || result.status == am::ConversationReadStatus::Partial,
            "projection memory read refused");
    }
    const auto checkpoint = monitor.end(); const auto& samples = monitor.phase(1);
    const auto additional = samples.peak_non_database_bytes > baseline.non_database_bytes() ?
        samples.peak_non_database_bytes - baseline.non_database_bytes() : 0;
    std::cout << "{\"mode\":\"projection-memory\",\"incremental_non_database_bytes\":" << additional
        << ",\"baseline_non_database_bytes\":" << baseline.non_database_bytes()
        << ",\"samples\":" << samples.samples << ",\"max_sample_gap_ns\":" << samples.max_sample_gap_nanoseconds
        << ",\"database_resident_checkpoint_bytes\":" << checkpoint
        << ",\"sampling_is_not_unsampled_peak_proof\":true}\n";
}
#endif
void status(const std::string& path, unsigned interval) {
    Projection store(path, interval, false); const auto current = store.read(0, 0, true); store.scrub();
    std::cout << "{\"mode\":\"projection-status\",\"generation\":" << current.commit_generation
        << ",\"messages\":" << current.messages.size() << ",\"scrub_passed\":true,\"live_bytes\":" << store.live_pages() << "}\n";
}
void crash(const std::string& path, unsigned interval, bool after) {
    Projection store(path, interval, false, !after);
    store.crash_before_commit = !after;
    if(after) {
        // A separate writer with the same publisher and a post-commit hook.
        MDBX_envinfo info{}; checked(mdbx_env_info_ex(store.context->connection()->env_handle(), nullptr, &info, sizeof(info)));
        cd::DurableOptions options(store.context, conversation().allocation_namespace,
            {4, 65536, 1024, 256 * kMiB, 65536, 256 * kMiB}, {info.mi_geo.upper, info.mi_geo.grow});
        options.other_profile_peak_dbis = 1; options.max_live_bytes = options.max_read_raw_bytes = 256 * kMiB;
        cd::QualificationHooks hooks; Projection::publisher = &store; hooks.publish_projection = Projection::publish_callback;
        hooks.after_commit = []() noexcept { std::_Exit(42); };
        cd::MdbxConversationDurable writer(std::move(options), hooks);
        static_cast<void>(writer.import_observation(access(), observation(999999, "crash-after-commit")));
    } else static_cast<void>(store.sink->import_observation(access(), observation(999999, "crash-before-commit")));
    throw std::runtime_error("crash hook was not reached");
}
void verify(const std::string& path, unsigned interval, std::size_t roots, const std::string& regime) {
    am::InMemoryConversationImportSink oracle(oracle_options());
    require(oracle.create_conversation(access(), conversation()).status == am::ConversationWriteStatus::Applied, "oracle create");
    const auto final_generation = authored_event_count(roots, regime) + 1;
    std::map<std::uint64_t, std::vector<am::ConversationReadResult>> snapshots;
    for(const auto fraction : {1U, 2U, 3U, 4U}) snapshots.emplace(std::max<std::uint64_t>(1, final_generation * fraction / 4),
        std::vector<am::ConversationReadResult>{});
    const auto capture = [&](std::uint64_t generation) {
        if(snapshots.count(generation)) snapshots[generation] = read_oracle_pages(oracle.history(), limits(32, true));
    };
    capture(1); AuthoredReplay replay;
    replay.run(roots, regime, [&](auto input) {
        const auto result = oracle.import_observation(access(), input);
        require(result.status == am::ConversationWriteStatus::Applied, "oracle replay"); capture(result.commit_generation);
        return *result.ref;
    });
    Projection store(path, interval, false); std::size_t pages = 0;
    for(const bool strict : {true, false}) for(const auto& snapshot : snapshots) {
        std::uint64_t seek = 0;
        for(const auto& expected : snapshot.second) {
            const auto actual = store.read(snapshot.first, seek, strict);
            require_current_page_equal(actual, expected, "projection/oracle page mismatch"); ++pages;
            if(!actual.messages.empty()) seek = actual.messages.back().origin.entry.value();
        }
    }
    std::cout << "{\"mode\":\"projection-verify\",\"verified\":true,\"outside_timing\":true,\"pages_checked\":"
        << pages << ",\"roots\":" << roots << ",\"regime\":\"" << regime << "\"}\n";
}
void controls(const std::string& path, unsigned interval) {
    require(!std::filesystem::exists(path), "controls require fresh environment");
    std::vector<std::pair<std::uint64_t, std::vector<am::ConversationReadResult>>> snapshots;
    std::vector<am::EntryRef> refs;
    std::uint64_t generation = 1;
    {
        Projection store(path, interval, true, true);
        am::InMemoryConversationImportSink oracle(oracle_options());
        const auto created = store.sink->create_conversation(access(), conversation());
        if(created.status != am::ConversationWriteStatus::Applied)
            throw std::runtime_error("control create status " + std::to_string(static_cast<unsigned>(created.status)));
        require(
            oracle.create_conversation(access(), conversation()).status == am::ConversationWriteStatus::Applied, "control create");
        const auto capture = [&] { snapshots.emplace_back(generation, read_oracle_pages(oracle.history(), limits(32, true))); };
        const auto admit = [&](am::ConversationSourceObservation input) {
            const auto actual = store.sink->import_observation(access(), input), expected = oracle.import_observation(access(), input);
            require(actual.status == am::ConversationWriteStatus::Applied && actual.ref == expected.ref &&
                actual.commit_generation == expected.commit_generation, "coordinated control admission");
            generation = actual.commit_generation; capture(); return *actual.ref;
        };
        for(unsigned id = 1; id <= 4; ++id) refs.push_back(admit(observation(id, "root-" + std::to_string(id))));
        auto input = observation(5, ""); input.payload = am::ConversationEdited{refs[0], {"retained-exact", {}}};
        const auto edited = admit(input);
        input = observation(6, ""); input.payload = am::ConversationTombstoned{edited}; const auto deleted = admit(input);
        input = observation(7, ""); input.payload = am::ConversationRestored{deleted, edited}; const auto restored = admit(input);
        input = observation(8, ""); input.payload = am::ConversationTombstoned{restored}; const auto deleted_twice = admit(input);
        input = observation(9, ""); input.payload = am::ConversationRestored{deleted_twice, restored}; admit(input);
        input = observation(10, ""); input.payload = am::ConversationTombstoned{refs[1]}; const auto dead = admit(input);
        input = observation(11, ""); input.payload = am::ConversationEdited{dead, {"no-implicit-restore", {}}}; admit(input);
        input = observation(12, ""); input.payload = am::ConversationEdited{refs[2], {"sibling-a", {}}}; admit(input);
        input = observation(13, ""); input.payload = am::ConversationEdited{refs[2], {"sibling-b", {}}}; admit(input);
        auto row = store.sink->read_exact(access(), refs[0]);
        auto corrected = std::move(row.records.front().envelope);
        corrected.metadata.ref.revision = am::EventRevision{std::uint64_t{2}};
        std::get<am::ConversationMessageCreated>(std::get<am::ConversationPayload>(corrected.payload)).content.text = "corrected-origin";
        const auto a = store.sink->correct(access(), corrected, refs[0].revision, "experiment-correction");
        const auto b = oracle.correct(access(), corrected, refs[0].revision, "experiment-correction");
        require(a.status == am::ConversationWriteStatus::Applied && a.ref == b.ref && a.commit_generation == b.commit_generation,
            "correction oracle mismatch"); generation = a.commit_generation; capture();
        // A failure after derived publication rolls back canonical history,
        // mapping, generation and all experimental rows in the same transaction.
        store.fail_before_commit = true;
        bool rejected = false;
        try { static_cast<void>(store.sink->import_observation(access(), observation(14, "must-rollback"))); }
        catch(const std::runtime_error&) { rejected = true; }
        require(rejected, "rollback injection did not execute"); store.fail_before_commit = false;
        require_current_page_equal(store.read(0, 0, false), snapshots.back().second.front(), "rollback published a partial state");
        static_cast<void>(admit(observation(14, "valid-after-rollback")));
        // Writer transactions serialize publication. No caller-owned map is
        // concurrently used by a reader; each read has its own projection instance.
        am::ConversationWriteResult concurrent_a, concurrent_b;
        std::thread first([&] { concurrent_a = store.sink->import_observation(access(), observation(15, "concurrent-a")); });
        std::thread second([&] { concurrent_b = store.sink->import_observation(access(), observation(16, "concurrent-b")); });
        first.join(); second.join();
        require(concurrent_a.status == am::ConversationWriteStatus::Applied && concurrent_b.status == am::ConversationWriteStatus::Applied &&
            concurrent_a.commit_generation != concurrent_b.commit_generation, "concurrent coordinated admission");
    }
    std::size_t checked_pages = 0;
    {
        Projection reopened(path, interval, false);
        for(const bool strict : {true, false}) for(const auto& snapshot : snapshots) {
            std::uint64_t seek = 0;
            for(const auto& expected : snapshot.second) {
                const auto actual = reopened.read(snapshot.first, seek, strict);
                require_current_page_equal(actual, expected, "reopen/pinned/correction oracle mismatch"); ++checked_pages;
                if(!actual.messages.empty()) seek = actual.messages.back().origin.entry.value();
            }
        }
        const auto concurrent = reopened.read(0, 0, false);
        require(concurrent.messages.size() == 7, "concurrent admissions missing from reopened projection");
        // Make an external canonical writer without the experimental callback.
        require(reopened.sink->import_observation(access(), observation(17, "external-writer")).status ==
            am::ConversationWriteStatus::Applied, "external admission");
        bool stale = false;
        try { static_cast<void>(reopened.read(0, 0, false)); }
        catch(const std::runtime_error&) { stale = true; }
        require(stale, "stale projection silently accepted external writer");
    }
    std::cout << "{\"mode\":\"projection-controls\",\"passed\":true,\"interval\":" << interval
        << ",\"oracle_pages\":" << checked_pages << ",\"controls\":[\"retained-exact\",\"restore-to-restore\","
        << "\"edit-after-tombstone\",\"sibling-ambiguity\",\"old-origin-correction\",\"pinned-frontiers\","
        << "\"rollback-retry\",\"reopen\",\"concurrent-admission\",\"external-writer-staleness\"]}\n";
}
void corruption_controls(const std::string& path, unsigned interval) {
    require(!std::filesystem::exists(path), "corruption controls require fresh environment");
    am::EntryRef root, hidden, content;
    {
        Projection store(path, interval, true, true);
        require(store.sink->create_conversation(access(), conversation()).status == am::ConversationWriteStatus::Applied, "corruption create");
        auto result = store.sink->import_observation(access(), observation(1, "root")); require(result.ref.has_value(), "root"); root = *result.ref;
        auto input = observation(2, ""); input.payload = am::ConversationEdited{root, {"intermediate", {}}};
        result = store.sink->import_observation(access(), input); require(result.ref.has_value(), "intermediate"); hidden = *result.ref;
        input = observation(3, ""); input.payload = am::ConversationEdited{hidden, {"current", {}}};
        result = store.sink->import_observation(access(), input); require(result.ref.has_value(), "current"); content = *result.ref;
        auto txn = store.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
        const auto p = store.profile(txn.handle());
        store.save(txn.handle(), p, store.capture(txn.handle(), p.generation)); txn.commit();
        store.scrub();
    }
    std::cout << "{\"mode\":\"projection-corruption-controls\",\"interval\":" << interval << ",\"cases\":[";
    bool comma = false;
    for(const std::string kind : {"direct-event", "hidden-event", "hidden-generation", "hidden-source", "projection"}) {
        const auto copy = path + "." + kind + ".mdbx";
        require(!std::filesystem::exists(copy), "refuse to overwrite corruption copy");
        std::filesystem::copy_file(path, copy);
        Projection store(copy, interval, false);
        {
            auto txn = store.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
            MDBX_dbi table = store.dbi; Buffer target;
            if(kind == "projection") target = key(interval ? 1 : 3, interval ? 0 : root.entry.value(), 4);
            else if(kind == "hidden-source") {
                checked(mdbx_dbi_open(txn.handle(), "agent_memory_conversation_sources_v1", MDBX_DB_DEFAULTS, &table));
                Cursor cursor(txn.handle(), table); MDBX_val k{}, value{};
                checked(mdbx_cursor_get(cursor.value, &k, &value, MDBX_FIRST));
                const auto* begin = static_cast<const std::uint8_t*>(k.iov_base); target.assign(begin, begin + k.iov_len);
            } else if(kind == "hidden-generation") {
                checked(mdbx_dbi_open(txn.handle(), "agent_memory_conversation_events_v1", MDBX_DB_DEFAULTS, &table));
                target = cd::encode_generation_key(3);
            }
            else {
                checked(mdbx_dbi_open(txn.handle(), "agent_memory_conversation_events_v1", MDBX_DB_DEFAULTS, &table));
                const auto ref = kind == "direct-event" ? content : hidden;
                target = cd::encode_revision_key({ref.conversation.id, ref.entry, ref.revision});
            }
            auto k = raw(bytes(target)); MDBX_val value{}; checked(mdbx_get(txn.handle(), table, &k, &value));
            const auto* begin = static_cast<const std::uint8_t*>(value.iov_base); Buffer corrupt(begin, begin + value.iov_len);
            corrupt.back() ^= 1U; value = raw(bytes(corrupt)); checked(mdbx_put(txn.handle(), table, &k, &value, MDBX_UPSERT)); txn.commit();
        }
        const auto rejected = [&](const std::function<void()>& operation) {
            try { operation(); return false; } catch(const std::exception&) { return true; }
        };
        const bool strict = rejected([&] { static_cast<void>(store.read(0, 0, true)); });
        const bool projection = rejected([&] { static_cast<void>(store.read(0, 0, false)); });
        const bool scrub = rejected([&] { store.scrub(); });
        const bool expected_strict = kind != "hidden-source";
        const bool expected_projection = kind == "direct-event" || kind == "projection";
        require(strict == expected_strict && projection == expected_projection && scrub == (kind != "projection"),
            "corruption coverage differed from declared contract");
        if(comma) std::cout << ','; comma = true;
        std::cout << "{\"kind\":\"" << kind << "\",\"strict_refused\":" << strict << ",\"projection_refused\":" << projection
            << ",\"canonical_scrub_refused\":" << scrub << '}';
    }
    std::cout << "],\"passed\":true}\n";
}
} // namespace projection_experiment
#include "current_checkpoint_controls.ipp"
#include "current_root_local_experiment.ipp"

int projection_main(int argc, char** argv) {
    require(argc >= 4, "projection-prepare|query|verify DB INTERVAL [OPTIONS]");
    const std::string mode = argv[1]; const auto interval = std::stoul(argv[3]);
    if(interval == root_local_experiment::kMode)
        return root_local_experiment::dispatch(argc, argv);
    require(interval == 0 || interval == 128 || interval == 1024, "invalid interval");
    if(mode == "projection-status") { require(argc == 4, "status arguments"); projection_experiment::status(argv[2], interval); }
    else if(mode == "projection-crash") {
        require(argc == 5 && (std::string{argv[4]} == "before" || std::string{argv[4]} == "after"), "crash before|after");
        projection_experiment::crash(argv[2], interval, std::string{argv[4]} == "after");
    }
    else if(mode == "projection-write") {
        require(argc == 6 && std::stoull(argv[4]) > 0 && std::stoull(argv[4]) <= 128 && std::stoul(argv[5]) <= 1,
            "write COUNT<=128 PUBLISH");
        projection_experiment::write_probe(argv[2], interval, std::stoull(argv[4]), std::stoul(argv[5]) != 0);
    }
#if defined(_WIN32)
    else if(mode == "projection-memory") {
        require(argc == 5 && std::stoul(argv[4]) <= 1, "memory STRICT");
        projection_experiment::memory_probe(argv[2], interval, std::stoul(argv[4]) != 0);
    }
#endif
    else if(mode == "projection-corruption") { require(argc == 4, "corruption arguments"); projection_experiment::corruption_controls(argv[2], interval); }
    else if(mode == "projection-controls") { require(argc == 4, "controls arguments"); projection_experiment::controls(argv[2], interval); }
    else if(mode == "projection-checkpoint-prepare-controls") {
        require(argc == 4, "checkpoint-prepare-controls arguments");
        projection_experiment::checkpoint_prepare_controls(argv[2], interval);
    }
    else if(mode == "projection-prepare") { require(argc == 4, "prepare arguments"); projection_experiment::prepare(argv[2], interval); }
    else if(mode == "projection-query") {
        require(argc == 7 && std::stoul(argv[4]) <= 1 && std::stoul(argv[5]) > 0 && std::stoul(argv[6]) <= 1, "query STRICT REPEATS PAGINATE");
        projection_experiment::query(argv[2], interval, std::stoul(argv[4]) != 0, std::stoull(argv[5]), std::stoul(argv[6]) != 0);
    } else {
        require(mode == "projection-verify" && argc == 6, "verify ROOTS REGIME");
        projection_experiment::verify(argv[2], interval, std::stoull(argv[4]), argv[5]);
    }
    return 0;
}
