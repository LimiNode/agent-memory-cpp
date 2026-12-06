// Standalone qualification only. Immutable addresses are referenced exactly,
// never by predecessor search. An unkeyed wrapper is not writer authentication.
namespace root_local_experiment {
using projection_experiment::Buffer;
using projection_experiment::Cursor;
using projection_experiment::Metrics;
using projection_experiment::Reader;
using projection_experiment::Snapshot;
using projection_experiment::Writer;
using projection_experiment::bytes;
using projection_experiment::checked;
using projection_experiment::decode_root;
using projection_experiment::encode_root;
using projection_experiment::raw;
using projection_experiment::wrap_projection;

constexpr unsigned kMode = 2;
constexpr std::uint64_t kMaxEntries = projection_experiment::kMaxEntries;
constexpr std::uint64_t kMaxConversations = 4;
constexpr std::uint64_t kMaxCacheBytes = 64 * kMiB;
constexpr const char* kTable = "qualification_current_root_local_v1";
constexpr const char* kGrammar = "root-local-v1/fold1";
enum class Kind { Marker, Published, Directory, Root, Member };
Buffer key(Kind kind, std::uint64_t conv, std::uint64_t index, std::uint64_t version) {
    Writer out; out.number(static_cast<unsigned>(kind)); out.number(conv); out.number(index); out.number(version);
    return std::move(out.data);
}
struct Slot final {
    std::uint64_t conv = 0, created = 0, next = 1, roots = 0, directory = 0;
};
struct RootRow final {
    std::uint64_t tail = 0, count = 0;
    cd::CurrentRootState state;
};
struct Member final { std::uint64_t root = 0, previous = 0, admitted = 0; };
struct WriteWork final {
    std::uint64_t roots = 0, chain_entries = 0, canonical_rows = 0;
    std::uint64_t derived_rows = 0, derived_puts = 0, derived_put_bytes = 0;
};
struct Pointer final { std::uint64_t version = 0, roots = 0; };
using Directory = std::array<Pointer, 16>;

class RootLocal final {
public:
    std::shared_ptr<am::MdbxStorageContext> context;
    std::unique_ptr<cd::MdbxConversationDurable> sink;
    Metrics metrics;
    WriteWork write_work;
    MDBX_dbi dbi = 0, metadata = 0, events = 0;
    bool fail_before_commit = false;
    bool crash_before_commit = false;
    bool crash_after_commit = false;
    bool cache_hit = false;
    std::uint64_t cache_bytes = 0;

    RootLocal(const std::string& path, bool initialize, bool publish = false, std::uint64_t capacity = 0)
        : m_capacity(capacity) {
        require(capacity <= kMaxCacheBytes, "root-local cache exceeds 64 MiB");
        mdbxc::Config config;
        config.pathname = path; config.no_subdir = true; config.relative_to_exe = false;
        config.max_dbs = 96; config.size_upper = 256 * kMiB; config.growth_step = kMiB;
        config.sync_durable = true; config.writemap_mode = false;
        context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
        MDBX_envinfo info{};
        checked(mdbx_env_info_ex(context->connection()->env_handle(), nullptr, &info, sizeof(info)));
        cd::DurableOptions options(context, conversation().allocation_namespace,
            {kMaxConversations, kMaxEntries, 1024, 256 * kMiB, kMaxEntries, 256 * kMiB},
            {info.mi_geo.upper, info.mi_geo.grow});
        options.allow_initialize = initialize;
        options.other_profile_peak_dbis = 1;
        options.max_live_bytes = options.max_read_raw_bytes = 256 * kMiB;
        cd::QualificationHooks hooks;
        hooks.projection_experiment = &m_experiment;
        hooks.after_current_read = observe_read;
        if(publish) {
            require(!s_writer, "only one root-local publisher per process");
            hooks.publish_projection = publish_callback;
            hooks.after_commit = after_commit;
        }
        sink = std::make_unique<cd::MdbxConversationDurable>(options, hooks);
        options.allow_initialize = false;
        options.max_current_cache_bytes = capacity;
        cd::QualificationHooks baseline;
        baseline.after_current_read = observe_read;
        m_canonical = std::make_unique<cd::MdbxConversationDurable>(std::move(options), baseline);
        auto transaction = context->connection()->transaction(initialize ? mdbxc::TransactionMode::WRITABLE :
            mdbxc::TransactionMode::READ_ONLY);
        checked(mdbx_dbi_open(transaction.handle(), "agent_memory_conversation_meta_v1", MDBX_DB_DEFAULTS, &metadata));
        checked(mdbx_dbi_open(transaction.handle(), "agent_memory_conversation_events_v1", MDBX_DB_DEFAULTS, &events));
        checked(mdbx_dbi_open(transaction.handle(), kTable, initialize ? MDBX_CREATE : MDBX_DB_DEFAULTS, &dbi));
        transaction.commit();
        if(publish) s_writer = this;
    }
    ~RootLocal() { if(s_writer == this) s_writer = nullptr; }

    cd::Profile profile(MDBX_txn* txn) {
        const auto k = cd::encode_profile_key();
        auto input = raw(bytes(k)); MDBX_val value{};
        checked(mdbx_get(txn, metadata, &input, &value));
        return cd::decode_profile_value({static_cast<const std::uint8_t*>(value.iov_base), value.iov_len});
    }
    void put(MDBX_txn* txn, const cd::Profile& p, const Buffer& k, const Buffer& body, bool replace = false) {
        const auto wrapper = wrap_projection(p, k, body);
        auto input = raw(bytes(k)), output = raw(bytes(wrapper));
        checked(mdbx_put(txn, dbi, &input, &output, replace ? MDBX_UPSERT : MDBX_NOOVERWRITE));
        ++metrics.put_rows; metrics.put_bytes += k.size() + wrapper.size();
    }
    std::optional<am::ByteView> get(MDBX_txn* txn, const cd::Profile& p, const Buffer& k) {
        auto input = raw(bytes(k)); MDBX_val value{};
        const auto status = mdbx_get(txn, dbi, &input, &value);
        if(status == MDBX_NOTFOUND) return std::nullopt;
        checked(status);
        ++metrics.rows; metrics.bytes += k.size() + value.iov_len;
        require(metrics.rows <= 262144 && metrics.bytes <= 256 * kMiB, "root-local index read budget exceeded");
        Reader in({static_cast<const std::uint8_t*>(value.iov_base), value.iov_len});
        require(in.number() == 1, "unsupported root-local wrapper");
        const auto length = in.number();
        require(in.data.size >= 48 && length == in.data.size - 48, "invalid root-local wrapper length");
        const am::ByteView body{in.data.data + 16, static_cast<std::size_t>(length)};
        const auto digest = projection_experiment::projection_digest(p, bytes(k), body);
        require(std::equal(digest.begin(), digest.end(), body.data + body.size), "root-local digest mismatch");
        return body;
    }
    am::ByteView exact(MDBX_txn* txn, const cd::Profile& p, const Buffer& k) {
        const auto result = get(txn, p, k);
        require(result.has_value(), "missing exact root-local record");
        return *result;
    }
    std::uint64_t floor(MDBX_txn* txn, const cd::Profile& p) {
        Reader in(exact(txn, p, key(Kind::Marker, 0, 0, 0)));
        require(in.text() == kGrammar && in.text() == access().scope.value() &&
            in.text() == access().policy_binding, "root-local policy/version mismatch");
        const auto result = in.number(); in.end();
        require(result && result <= p.generation, "invalid root-local preparation frontier");
        return result;
    }
    void mark(MDBX_txn* txn, const cd::Profile& p, std::uint64_t first) {
        Writer out; out.text(kGrammar); out.text(access().scope.value()); out.text(access().policy_binding); out.number(first);
        put(txn, p, key(Kind::Marker, 0, 0, 0), out.data);
    }
    std::vector<Slot> publication(MDBX_txn* txn, const cd::Profile& p, std::uint64_t generation) {
        Reader in(exact(txn, p, key(Kind::Published, 0, 0, generation)));
        require(in.number() == generation, "root-local publication frontier mismatch");
        const auto count = in.number(), entries = in.number();
        require(count <= kMaxConversations && entries <= kMaxEntries, "invalid root-local publication counts");
        std::vector<Slot> result;
        std::uint64_t total = 0, previous = 0;
        for(std::uint64_t i = 0; i < count; ++i) {
            Slot s{in.number(), in.number(), in.number(), in.number(), in.number()};
            require(s.conv > previous && s.created && s.created <= generation && s.next && s.next <= kMaxEntries + 1 &&
                s.roots < s.next && (s.roots == 0) == (s.directory == 0) && s.directory <= generation,
                "invalid root-local conversation slot");
            result.push_back(s); total += s.next - 1; previous = s.conv;
        }
        in.end();
        require(total == entries && (generation != p.generation ||
            (count == p.conversation_count && entries == p.entry_count)), "root-local publication is incomplete");
        return result;
    }
    void save_publication(MDBX_txn* txn, const cd::Profile& p, const std::vector<Slot>& slots) {
        Writer out; out.number(p.generation); out.number(slots.size()); out.number(p.entry_count);
        std::uint64_t entries = 0;
        for(const auto& s : slots) {
            out.number(s.conv); out.number(s.created); out.number(s.next); out.number(s.roots); out.number(s.directory);
            entries += s.next - 1;
        }
        require(entries == p.entry_count && slots.size() == p.conversation_count, "cannot publish incomplete root-local counts");
        put(txn, p, key(Kind::Published, 0, 0, p.generation), out.data);
    }
    Directory node(MDBX_txn* txn, const cd::Profile& p, std::uint64_t conv,
        std::uint64_t heap, Pointer pointer) {
        Directory values{};
        if(!pointer.version) return values;
        Reader in(exact(txn, p, key(Kind::Directory, conv, heap, pointer.version)));
        std::uint64_t total = 0;
        for(auto& child : values) {
            child.version = in.number(); child.roots = in.number();
            require(child.version <= pointer.version && child.roots <= kMaxEntries &&
                ((child.version == 0) == (child.roots == 0)), "invalid root-local child pointer");
            total += child.roots;
        }
        in.end();
        require(total && total == pointer.roots, "published root-local directory count mismatch");
        return values;
    }
    void set_root(MDBX_txn* txn, const cd::Profile& p, Slot& s, std::uint64_t root, bool exists,
        bool preparing = false) {
        std::array<Directory, 4> levels{};
        std::array<std::uint64_t, 4> heaps{};
        std::array<unsigned, 4> child{};
        require(root && root < s.next, "root-local directory root out of range");
        Pointer pointer{s.directory, s.roots};
        std::uint64_t heap = 1;
        for(unsigned i = 0; i < levels.size(); ++i) {
            heaps[i] = heap;
            child[i] = static_cast<unsigned>(((root - 1) >> (12 - 4 * i)) & 15);
            levels[i] = node(txn, p, s.conv, heap, pointer);
            pointer = levels[i][child[i]];
            heap = 16 * heap + child[i];
        }
        require(pointer.roots == (exists ? 1U : 0U), "root-local directory membership mismatch");
        pointer = {p.generation, 1};
        for(unsigned i = static_cast<unsigned>(levels.size()); i-- > 0; ) {
            levels[i][child[i]] = pointer;
            Writer out; std::uint64_t total = 0;
            for(const auto& v : levels[i]) { out.number(v.version); out.number(v.roots); total += v.roots; }
            put(txn, p, key(Kind::Directory, s.conv, heaps[i], p.generation), out.data, preparing);
            pointer.roots = total;
        }
        s.directory = p.generation;
        if(!exists) ++s.roots;
    }
    std::uint64_t root_version(MDBX_txn* txn, const cd::Profile& p, const Slot& s, std::uint64_t root) {
        require(root && root < s.next, "root-local root lookup outside conversation");
        Pointer pointer{s.directory, s.roots};
        std::uint64_t heap = 1;
        for(unsigned i = 0; i < 4; ++i) {
            const auto digit = ((root - 1) >> (12 - i * 4)) & 15;
            pointer = node(txn, p, s.conv, heap, pointer)[digit];
            heap = 16 * heap + digit;
        }
        require(pointer.version && pointer.roots == 1, "root missing from committed directory");
        return pointer.version;
    }
    Member member(MDBX_txn* txn, const cd::Profile& p, const Slot& s, std::uint64_t entry,
        std::uint64_t frontier) {
        require(entry && entry < s.next, "root-local membership key outside conversation");
        Reader in(exact(txn, p, key(Kind::Member, s.conv, entry, 0)));
        Member result{in.number(), in.number(), in.number()}; in.end();
        require(result.root < s.next && result.admitted && result.admitted <= frontier &&
            (!result.root ? !result.previous : result.root <= entry &&
             (entry == result.root ? !result.previous : result.previous >= result.root && result.previous < entry)),
            "invalid root-local membership/chain link");
        return result;
    }
    void save_member(MDBX_txn* txn, const cd::Profile& p, const Slot& s,
        std::uint64_t entry, const Member& value) {
        Writer out; out.number(value.root); out.number(value.previous); out.number(value.admitted);
        put(txn, p, key(Kind::Member, s.conv, entry, 0), out.data);
    }
    am::ConversationRef ref(const Slot& s) const {
        return {conversation().allocation_namespace, am::ConversationId{s.conv}};
    }
    RootRow root_row(MDBX_txn* txn, const cd::Profile& p, const Slot& s,
        std::uint64_t root, std::uint64_t version) {
        Reader in(exact(txn, p, key(Kind::Root, s.conv, root, version)));
        RootRow value;
        value.tail = in.number(); value.count = in.number(); value.state = decode_root(in, ref(s)); in.end();
        const auto& view = value.state.view;
        require(view.origin.entry.value() == root && value.count && value.tail < s.next &&
            value.tail >= root && value.count <= value.tail - root + 1, "root-local state identity/count mismatch");
        require((view.status == am::ConversationMessageState::Ambiguous) == !view.state.entry.value() &&
            (view.status == am::ConversationMessageState::Live) == view.content_ref.has_value(),
            "root-local state visibility mismatch");
        // Check the relationship, not merely that the referenced canonical row
        // is well formed. A state or exact retained content from B cannot serve A.
        const auto bind = [&](const am::EntryRef& exact_ref) {
            require(exact_ref.revision.value() && exact_ref.entry.value() <= value.tail &&
                member(txn, p, s, exact_ref.entry.value(), version).root == root, "root-local cross-root state reference");
        };
        bind(view.origin);
        if(view.state.entry.value() && view.state.entry != view.origin.entry) bind(view.state);
        if(view.content_ref && view.content_ref->entry != view.state.entry &&
            view.content_ref->entry != view.origin.entry) bind(*view.content_ref);
        return value;
    }
    void save_root(MDBX_txn* txn, const cd::Profile& p, const Slot& s, std::uint64_t root, const RootRow& value) {
        Writer out; out.number(value.tail); out.number(value.count);
        const auto state = encode_root(value.state, ref(s));
        out.data.insert(out.data.end(), state.begin(), state.end());
        put(txn, p, key(Kind::Root, s.conv, root, p.generation), out.data);
    }
    std::vector<std::uint64_t> chain(MDBX_txn* txn, const cd::Profile& p, const Slot& s, std::uint64_t root,
        const RootRow& value, std::uint64_t frontier) {
        std::vector<std::uint64_t> result;
        result.reserve(static_cast<std::size_t>(value.count));
        for(auto entry = value.tail; entry; ) {
            require(result.size() < value.count, "root-local chain longer than committed count");
            result.push_back(entry);
            const auto link = member(txn, p, s, entry, frontier);
            require(link.root == root, "root-local chain belongs to another root");
            entry = link.previous;
        }
        require(result.size() == value.count && result.back() == root, "root-local chain is incomplete");
        std::reverse(result.begin(), result.end());
        return result;
    }
    Snapshot capture(MDBX_txn* txn, const am::ConversationRef& conv, std::uint64_t frontier,
        const std::vector<std::uint64_t>* entries = nullptr) {
        Snapshot state;
        cd::CurrentProjectionExperiment experiment;
        experiment.transaction = txn; experiment.capture = &state; experiment.chain_entries = entries;
        experiment.capture_only = true;
        require(invoke_fold(conv, frontier, 0, 32, experiment).status == am::ConversationReadStatus::Complete,
            "root-local canonical chain fold refused");
        return state;
    }
    am::ConversationReadResult invoke_fold(const am::ConversationRef& conv, std::uint64_t frontier, std::uint64_t seek,
        std::size_t page, const cd::CurrentProjectionExperiment& experiment) {
        m_experiment = experiment;
        try {
            auto result = sink->read_current_at(access(), conv, limits(page, true), frontier, seek);
            m_experiment = {};
            return result;
        } catch(...) {
            m_experiment = {};
            throw;
        }
    }
    void prepare(MDBX_txn* txn, const cd::Profile& p, const std::vector<am::ConversationRef>& conversations) {
        require(!get(txn, p, key(Kind::Marker, 0, 0, 0)), "refuse to overwrite root-local experiment");
        mark(txn, p, p.generation);
        std::vector<Slot> slots;
        for(const auto& conv : conversations) {
            const auto info = canonical_conversation(txn, p, conv);
            const auto snapshot = capture(txn, conv, p.generation);
            require(info.next_entry == snapshot.next_entry && snapshot.occurrences.size() == snapshot.next_entry - 1,
                "root-local preparation canonical count mismatch");
            Slot s{conv.id.value(), info.created_generation, snapshot.next_entry, 0, 0};
            std::map<std::uint64_t, RootRow> chains;
            for(const auto& item : snapshot.occurrences) {
                const auto root = item.second.root;
                Member link{root, 0, admission_generation(txn, p, conv, item.first)};
                if(root) {
                    auto& row = chains[root];
                    link.previous = row.tail; row.tail = item.first; ++row.count;
                }
                save_member(txn, p, s, item.first, link);
            }
            require(chains.size() == snapshot.roots.size(), "root-local preparation chain/roots mismatch");
            for(const auto& item : snapshot.roots) {
                auto& row = chains.at(item.first); row.state = item.second;
                save_root(txn, p, s, item.first, row);
                set_root(txn, p, s, item.first, false, true);
            }
            slots.push_back(s);
        }
        save_publication(txn, p, slots);
    }
    am::ConversationReadResult canonical_read(std::uint64_t frontier = 0, std::uint64_t seek = 0, std::size_t page = 32,
        const am::ConversationRef& conv = conversation()) {
        if(!frontier && !seek) return m_canonical->read_current(access(), conv, limits(page, true));
        if(!frontier) {
            auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            frontier = profile(txn.handle()).generation;
        }
        return m_canonical->read_current_at(access(), conv, limits(page, true), frontier, seek);
    }
    am::ConversationReadResult read(std::uint64_t frontier, std::uint64_t seek, bool strict, std::size_t page = 32,
        const am::ConversationRef& conv = conversation()) {
        metrics = {}; cache_hit = false;
        auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto p = profile(txn.handle());
        const auto first = floor(txn.handle(), p);
        auto slots = publication(txn.handle(), p, p.generation); // stale external writer fails even on a cache hit
        if(!frontier) frontier = p.generation;
        require(frontier <= p.generation && page && page <= 128 && conv.allocation_namespace == p.allocation_namespace,
            "invalid root-local identity/frontier/page size");
        cd::CurrentProjectionExperiment experiment; experiment.transaction = txn.handle();
        if(frontier < first) return invoke_fold(conv, frontier, seek, page, experiment); // bounded canonical fallback
        if(frontier != p.generation) slots = publication(txn.handle(), p, frontier);
        const auto found = std::find_if(slots.begin(), slots.end(), [&](const Slot& s) { return s.conv == conv.id.value(); });
        if(found == slots.end()) return invoke_fold(conv, frontier, seek, page, experiment);
        const auto& s = *found;
        const CacheKey cache_key{p.incarnation, s.conv, frontier, s.directory, seek, page};
        if(!strict && m_capacity) {
            auto hit = m_cache.find(cache_key);
            if(hit != m_cache.end()) { cache_hit = true; hit->second.use = ++m_use; return hit->second.result; }
        }
        Snapshot state;
        state.incarnation = p.incarnation; state.conversation = conv; state.scope = access().scope;
        state.policy_binding = access().policy_binding; state.frontier = frontier; state.next_entry = s.next;
        std::map<std::uint64_t, std::uint64_t> versions;
        auto remaining = page + 1;
        enumerate(txn.handle(), p, s, 1, {s.directory, s.roots}, 0, 0, seek, remaining,
            [&](std::uint64_t id, std::uint64_t version, RootRow root) {
                state.roots.emplace(id, std::move(root.state));
                versions.emplace(id, version);
            });
        experiment.resume = &state; experiment.materialized_page = true; experiment.strict_prefix = false;
        experiment.root_reference_generations = &versions;
        auto result = invoke_fold(conv, frontier, seek, page, experiment);
        if(strict) {
            cd::CurrentProjectionExperiment reference;
            reference.transaction = txn.handle();
            // Strict is a conformant reconstruction plus comparison, not a
            // claim that the verified-projection serving policy is equivalent.
            const auto canonical = invoke_fold(conv, frontier, seek, page, reference);
            require_current_page_equal(result, canonical, "root-local strict/canonical page mismatch");
            return canonical;
        }
        remember(cache_key, result);
        return result;
    }
    void scrub_projection(const am::ConversationRef& conv = conversation()) {
        metrics = {};
        auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto p = profile(txn.handle());
        static_cast<void>(floor(txn.handle(), p));
        const auto slots = publication(txn.handle(), p, p.generation);
        const auto it = std::find_if(slots.begin(), slots.end(), [&](const Slot& s) { return s.conv == conv.id.value(); });
        require(it != slots.end(), "root-local scrub conversation absent");
        const auto& s = *it;
        const auto canonical = capture(txn.handle(), conv, p.generation);
        require(s.roots == canonical.roots.size() && s.next == canonical.next_entry,
            "root-local scrub enumeration mismatch");
        // Check each membership link in canonical EntryId order, recording
        // the exact expected tail and length. No second walk of the chains.
        std::map<std::uint64_t, std::pair<std::uint64_t, std::uint64_t>> chains;
        for(const auto& occurrence : canonical.occurrences) {
            const auto link = member(txn.handle(), p, s, occurrence.first, p.generation);
            require(link.root == occurrence.second.root &&
                link.admitted == admission_generation(txn.handle(), p, conv, occurrence.first),
                "root-local scrub canonical membership mismatch");
            if(link.root) {
                auto& expected = chains[link.root];
                require(expected.first == link.previous, "root-local scrub chain order mismatch");
                expected.first = occurrence.first;
                ++expected.second;
            }
        }
        std::size_t remaining = kMaxEntries + 1;
        enumerate(txn.handle(), p, s, 1, {s.directory, s.roots}, 0, 0, 0, remaining,
            [&](std::uint64_t id, std::uint64_t, const RootRow& root) {
                const auto expected = chains.find(id);
                const auto folded = canonical.roots.find(id);
                require(expected != chains.end() && folded != canonical.roots.end() &&
                    root.tail == expected->second.first && root.count == expected->second.second &&
                    encode_root(root.state, conv) == encode_root(folded->second, conv),
                    "root-local scrub canonical root mismatch");
            });
        require(kMaxEntries + 1 - remaining == s.roots, "root-local scrub enumeration incomplete");
    }
    std::uint64_t live_pages() {
        auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        MDBX_dbi sources{};
        checked(mdbx_dbi_open(txn.handle(), "agent_memory_conversation_sources_v1", MDBX_DB_DEFAULTS, &sources));
        std::uint64_t total = 0;
        for(const auto table : {metadata, events, sources, dbi}) {
            MDBX_stat stat{};
            checked(mdbx_dbi_stat(txn.handle(), table, &stat, sizeof(stat)));
            total += (stat.ms_branch_pages + stat.ms_leaf_pages + stat.ms_overflow_pages) * stat.ms_psize;
        }
        return total;
    }

private:
    using CacheKey = std::tuple<cd::Incarnation, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::size_t>;
    struct CacheEntry final { am::ConversationReadResult result; std::uint64_t charge; std::uint64_t use; };
    std::unique_ptr<cd::MdbxConversationDurable> m_canonical;
    cd::CurrentProjectionExperiment m_experiment;
    std::map<CacheKey, CacheEntry> m_cache;
    std::uint64_t m_capacity = 0, m_use = 0;
    static RootLocal* s_writer;

    void remember(const CacheKey& key_value, const am::ConversationReadResult& result) {
        if(!m_capacity || (result.status != am::ConversationReadStatus::Complete &&
            result.status != am::ConversationReadStatus::Partial)) return;
        // Conservative retained allocation charge: includes variable nested
        // objects, owning refs, continuation, page vector and map overhead.
        const std::uint64_t charge = 4096 + 16ULL * result.output_bytes + 2048ULL * result.messages.size();
        if(charge > m_capacity) return;
        while(cache_bytes > m_capacity - charge || m_cache.size() >= 128) {
            const auto oldest = std::min_element(m_cache.begin(), m_cache.end(),
                [](const auto& a, const auto& b) { return a.second.use < b.second.use; });
            cache_bytes -= oldest->second.charge; m_cache.erase(oldest);
        }
        m_cache.emplace(key_value, CacheEntry{result, charge, ++m_use}); cache_bytes += charge;
    }
    am::ByteView canonical_body(MDBX_txn* txn, const cd::Profile& p, MDBX_dbi table,
        cd::TableKind kind, const Buffer& k) {
        auto input = raw(bytes(k)); MDBX_val value{};
        checked(mdbx_get(txn, table, &input, &value));
        ++write_work.canonical_rows;
        return cd::unwrap_value(p, kind, bytes(k), {static_cast<const std::uint8_t*>(value.iov_base), value.iov_len});
    }
    cd::ConversationRow canonical_conversation(MDBX_txn* txn, const cd::Profile& p, const am::ConversationRef& conv) {
        auto row = cd::decode_conversation_row(canonical_body(txn, p, metadata, cd::TableKind::Metadata,
            cd::encode_conversation_key(conv.id)));
        require(row.scope == access().scope, "root-local scope mismatch");
        return row;
    }
    std::uint64_t admission_generation(MDBX_txn* txn, const cd::Profile& p, const am::ConversationRef& conv,
        std::uint64_t entry) {
        return cd::decode_revision_row_view(canonical_body(txn, p, events, cd::TableKind::Events,
            cd::encode_revision_key({conv.id, am::EntryId{entry}, am::EventRevision{std::uint64_t{1}}}))).generation;
    }
    template<typename Visitor>
    void enumerate(MDBX_txn* txn, const cd::Profile& p, const Slot& s, std::uint64_t heap,
        Pointer pointer, unsigned level, std::uint64_t base, std::uint64_t seek, std::size_t& remaining,
        const Visitor& visit) {
        if(!pointer.version || !remaining) return;
        const auto children = node(txn, p, s.conv, heap, pointer);
        const auto range = std::uint64_t{1} << (12 - 4 * level);
        for(unsigned i = 0; i < children.size() && remaining; ++i) {
            const auto begin = base + i * range;
            if(!children[i].version || begin + range <= seek) continue;
            if(level == 3) {
                const auto root = begin + 1;
                require(root < s.next && children[i].roots == 1, "invalid root-local leaf pointer");
                visit(root, children[i].version, root_row(txn, p, s, root, children[i].version));
                --remaining;
            } else enumerate(txn, p, s, 16 * heap + i, children[i], level + 1, begin, seek, remaining, visit);
        }
    }
    static void publish_callback(MDBX_txn* txn, const cd::Profile& p, const am::ConversationRef& conv, bool correction) {
        require(s_writer != nullptr, "missing root-local publisher");
        s_writer->publish(txn, p, conv, correction);
    }
    static void after_commit() noexcept { if(s_writer && s_writer->crash_after_commit) std::_Exit(42); }
    void publish(MDBX_txn* txn, const cd::Profile& p, const am::ConversationRef& conv, bool correction) {
        metrics = {}; write_work = {}; g_read_work = {};
        std::vector<Slot> slots;
        if(p.generation == 1) mark(txn, p, 1);
        else {
            static_cast<void>(floor(txn, p));
            slots = publication(txn, p, p.generation - 1);
        }
        const auto ledger = cd::decode_generation_row(canonical_body(txn, p, events, cd::TableKind::Events,
            cd::encode_generation_key(p.generation)));
        require(ledger.conversation == conv && correction == (ledger.kind == cd::GenerationKind::Correction),
            "root-local publication generation mismatch");
        const auto stream = canonical_conversation(txn, p, conv);
        auto it = std::lower_bound(slots.begin(), slots.end(), conv.id.value(),
            [](const Slot& s, std::uint64_t id) { return s.conv < id; });
        if(ledger.kind == cd::GenerationKind::Create) {
            require((it == slots.end() || it->conv != conv.id.value()) && stream.next_entry == 1 &&
                stream.created_generation == p.generation, "root-local create publication mismatch");
            slots.insert(it, Slot{conv.id.value(), stream.created_generation, 1, 0, 0});
        } else {
            require(it != slots.end() && it->conv == conv.id.value() && ledger.entry, "root-local stream publication missing");
            const auto entry = ledger.entry->first.value();
            auto& s = *it;
            std::uint64_t root = 0;
            if(correction) {
                require(s.next == stream.next_entry, "root-local correction changed occurrence count");
                root = member(txn, p, s, entry, p.generation - 1).root;
            } else {
                require(entry == s.next && stream.next_entry == entry + 1 &&
                    ledger.entry->second.value() == 1, "root-local admission changed occurrence order");
                const auto row = cd::decode_revision_row_view(canonical_body(txn, p, events, cd::TableKind::Events,
                    cd::encode_revision_key({conv.id, ledger.entry->first, ledger.entry->second})));
                const auto envelope = am::deserialize_conversation_envelope(row.frame);
                const auto* payload = std::get_if<am::ConversationPayload>(&envelope.payload);
                const am::EntryRef* affected = nullptr;
                if(payload) {
                    if(std::holds_alternative<am::ConversationMessageCreated>(*payload) ||
                        std::holds_alternative<am::ConversationSnapshotObserved>(*payload)) root = entry;
                    else if(const auto* edited = std::get_if<am::ConversationEdited>(payload)) affected = &edited->affected;
                    else if(const auto* removed = std::get_if<am::ConversationTombstoned>(payload)) affected = &removed->affected;
                    else if(const auto* restored = std::get_if<am::ConversationRestored>(payload)) affected = &restored->affected;
                }
                if(affected) {
                    require(affected->conversation == conv, "root-local affected target crosses streams");
                    root = member(txn, p, s, affected->entry.value(), p.generation - 1).root;
                    require(root != 0, "root-local affected target not a message");
                }
                s.next = stream.next_entry;
            }
            const bool exists = root && (correction || root != entry);
            RootRow state;
            std::vector<std::uint64_t> entries;
            if(exists) {
                state = root_row(txn, p, s, root, root_version(txn, p, s, root));
                entries = chain(txn, p, s, root, state, p.generation - 1);
            }
            if(!correction) {
                save_member(txn, p, s, entry, {root, state.tail, p.generation});
                if(root) { entries.push_back(entry); state.tail = entry; ++state.count; }
            }
            if(root) {
                const auto folded = capture(txn, conv, p.generation, &entries);
                require(folded.roots.size() == 1 && folded.roots.count(root) && folded.occurrences.size() == entries.size(),
                    "root-local chain does not match canonical fold");
                state.state = folded.roots.at(root);
                save_root(txn, p, s, root, state);
                set_root(txn, p, s, root, exists);
                write_work.roots = 1; write_work.chain_entries = entries.size();
            }
        }
        save_publication(txn, p, slots);
        write_work.canonical_rows += g_read_work.physical_rows;
        write_work.derived_rows = metrics.rows;
        write_work.derived_puts = metrics.put_rows;
        write_work.derived_put_bytes = metrics.put_bytes;
        if(crash_before_commit) std::_Exit(41);
        if(fail_before_commit) throw std::runtime_error("injected atomic root-local rollback");
    }
};
RootLocal* RootLocal::s_writer = nullptr;

#include "current_root_local_workloads.ipp"
#include "current_root_local_corruption.ipp"
#include "current_root_local_semantics.ipp"

void prepare(const std::filesystem::path& source, const std::filesystem::path& output) {
    require(std::filesystem::is_regular_file(std::filesystem::symlink_status(source)),
        "root-local prepare requires a regular closed canonical fixture");
    const auto source_bytes = std::filesystem::file_size(source);
    require(source_bytes && source_bytes <= 256 * kMiB, "root-local source is outside the fixture file budget");
    const auto parent = std::filesystem::absolute(output).parent_path();
    require(std::filesystem::space(parent).available >= 256 * kMiB, "insufficient fixture volume space");
    // The source is not opened by MDBX. Work only inside a newly created
    // output directory; an existing file/directory is never a write target.
    require(std::filesystem::create_directory(output), "root-local prepare requires a new output directory");
    const auto copy = output / "root-local.mdbx";
    require(std::filesystem::copy_file(source, copy), "root-local fixture copy failed");
    RootLocal store(copy.string(), true);
    const auto start = Clock::now();
    const auto writes = written_bytes();
    auto txn = store.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    const auto profile = store.profile(txn.handle());
    store.prepare(txn.handle(), profile, {conversation()});
    MDBX_stat stat{};
    checked(mdbx_dbi_stat(txn.handle(), store.dbi, &stat, sizeof(stat)));
    txn.commit();
    std::cout << "{\"mode\":\"projection-prepare\",\"interval\":2,\"generation\":"
        << profile.generation << ",\"build_ms\":" << elapsed_ms(start)
        << ",\"put_rows\":" << store.metrics.put_rows << ",\"put_logical_bytes\":" << store.metrics.put_bytes
        << ",\"process_write_bytes\":" << written_bytes() - writes
        << ",\"derived_live_page_bytes\":" << (stat.ms_branch_pages + stat.ms_leaf_pages + stat.ms_overflow_pages) * stat.ms_psize
        << ",\"peak_rss_bytes\":" << peak_rss() << "}\n";
}

void query(const std::string& path, bool strict, std::size_t repeats, bool paginate, std::uint64_t cache_mib) {
    const auto open_start = Clock::now();
    RootLocal store(path, false, false, cache_mib * kMiB);
    const auto open_ms = elapsed_ms(open_start);
    std::vector<double> samples;
    samples.reserve(repeats);
    std::uint64_t messages = 0, hits = 0;
    std::uint64_t canonical_rows = 0, decodes = 0, projection_rows = 0, projection_bytes = 0;
    std::uint64_t max_rows = 0, max_decoded = 0;
    {
        const WriteProbeAllocationScope track;
        for(std::size_t i = 0; i < repeats; ++i) {
            const auto start = Clock::now();
            std::uint64_t seek = 0, frontier = 0;
            do {
                g_read_work = {};
                const auto result = store.read(frontier, seek, strict);
                require(result.status == am::ConversationReadStatus::Complete ||
                    result.status == am::ConversationReadStatus::Partial, "root-local query refused");
                frontier = result.commit_generation;
                messages += result.messages.size(); hits += store.cache_hit ? 1 : 0;
                canonical_rows += g_read_work.physical_rows; decodes += g_read_work.frame_decodes;
                projection_rows += store.metrics.rows; projection_bytes += store.metrics.bytes;
                max_rows = std::max(max_rows, store.metrics.rows + g_read_work.physical_rows);
                max_decoded = std::max(max_decoded, g_read_work.decoded_bytes);
                if(!paginate || !result.continuation) break;
                require(!result.messages.empty(), "root-local pagination made no progress");
                seek = result.messages.back().origin.entry.value();
            } while(true);
            samples.push_back(elapsed_ms(start));
        }
    }
    std::cout << "{\"mode\":\"projection-query\",\"interval\":2,\"strict\":" << strict
        << ",\"paginate\":" << paginate << ",\"cache_capacity_bytes\":" << cache_mib * kMiB
        << ",\"cache_hit_pages\":" << hits << ",\"retained_cache_charge_bytes\":" << store.cache_bytes
        << ",\"messages\":" << messages << ",\"open_ms\":" << open_ms << ",\"first_ms\":" << samples.front()
        << ",\"canonical_rows\":" << canonical_rows << ",\"frame_decodes\":" << decodes
        << ",\"projection_rows\":" << projection_rows << ",\"projection_bytes\":" << projection_bytes
        << ",\"max_page_rows\":" << max_rows << ",\"max_page_decoded_bytes\":" << max_decoded
        << ",\"allocations\":" << g_allocations << ",\"allocated_bytes\":" << g_allocated_bytes
        << ",\"peak_rss_bytes\":" << peak_rss()
        << ",\"max_ms\":" << *std::max_element(samples.begin(), samples.end()) << ",\"samples_ms\":[";
    for(std::size_t i = 0; i < samples.size(); ++i) { if(i) std::cout << ','; std::cout << samples[i]; }
    std::cout << "]}\n";
}

void verify(const std::string& path, std::size_t roots, const std::string& regime) {
    am::InMemoryConversationImportSink oracle(oracle_options());
    require(oracle.create_conversation(access(), conversation()).status == am::ConversationWriteStatus::Applied, "oracle create");
    const auto last = authored_event_count(roots, regime) + 1;
    std::map<std::uint64_t, std::vector<am::ConversationReadResult>> snapshots;
    for(const auto fraction : {1U, 2U, 3U, 4U})
        snapshots.emplace(std::max<std::uint64_t>(1, last * fraction / 4), std::vector<am::ConversationReadResult>{});
    const auto capture_oracle = [&](std::uint64_t generation) {
        const auto where = snapshots.find(generation);
        if(where != snapshots.end()) where->second = read_oracle_pages(oracle.history(), limits(32, true));
    };
    capture_oracle(1);
    AuthoredReplay replay;
    replay.run(roots, regime, [&](auto input) {
        const auto result = oracle.import_observation(access(), input);
        require(result.status == am::ConversationWriteStatus::Applied, "oracle replay");
        capture_oracle(result.commit_generation);
        return *result.ref;
    });
    RootLocal store(path, false, false, kMaxCacheBytes);
    std::size_t pages = 0;
    for(const bool strict : {true, false}) for(const auto& snapshot : snapshots) {
        std::uint64_t seek = 0;
        for(const auto& expected : snapshot.second) {
            require_current_page_equal(store.read(snapshot.first, seek, strict), expected, "root-local oracle mismatch");
            if(!strict && snapshot.first == last)
                require_current_page_equal(store.read(snapshot.first, seek, false), expected, "root-local cached oracle mismatch");
            ++pages;
            if(!expected.messages.empty()) seek = expected.messages.back().origin.entry.value();
        }
    }
    store.scrub_projection();
    std::cout << "{\"mode\":\"projection-verify\",\"verified\":true,\"outside_timing\":true,\"pages_checked\":"
        << pages << ",\"roots\":" << roots << ",\"regime\":\"" << regime
        << "\",\"latest_scrub_derived_rows\":" << store.metrics.rows
        << ",\"latest_scrub_derived_bytes\":" << store.metrics.bytes << "}\n";
}

void reference_controls(const std::string& path) {
    require(!std::filesystem::exists(path), "reference control requires a fresh synthetic fixture");
    // The end-to-end same-root rewrapped-row fixture remains NOT RUN until
    // the private seam exposes a safe transaction-scoped row mutator. This
    // unit control proves the exact generation guard independently.
    require(cd::current_root_reference_visible(2, 4, 6), "retained historical revision rejected");
    require(cd::current_root_reference_visible(4, 4, 6), "same-generation revision rejected");
    require(!cd::current_root_reference_visible(5, 4, 6), "revision postdates materialized state");
    require(!cd::current_root_reference_visible(4, 7, 6), "materialized state postdates query pin");
    require(!cd::current_root_reference_visible(0, 4, 6), "zero revision generation accepted");
    std::cout << "{\"mode\":\"projection-reference-controls\",\"generation_guard_unit\":true,"
        "\"same_root_rewrapped_end_to_end\":\"NOT RUN\",\"passed\":true}\n";
}

int dispatch(int argc, char** argv) {
    require(argc >= 4, "root-local projection command requires PATH and interval 2");
    const std::string mode = argv[1], path = argv[2];
    if(mode == "projection-prepare") {
        require(argc == 5, "root-local prepare SOURCE 2 NEW_OUTPUT_DIR");
        prepare(path, argv[4]);
    } else if(mode == "projection-reference-controls") {
        require(argc == 4, "root-local reference control arguments");
        require(cd::current_root_reference_visible(2, 4, 6), "retained historical revision rejected");
        require(cd::current_root_reference_visible(4, 4, 6), "same-generation revision rejected");
        require(!cd::current_root_reference_visible(5, 4, 6), "revision postdates materialized state");
        require(!cd::current_root_reference_visible(4, 7, 6), "materialized state postdates query pin");
        require(!cd::current_root_reference_visible(0, 4, 6), "zero revision generation accepted");
        reference_controls(path);
    }
    else if(mode == "projection-query") {
        require(argc == 7 || argc == 8, "root-local query arguments");
        const auto cache = argc == 8 ? std::stoull(argv[7]) : 0;
        require(cache <= 64 && std::stoul(argv[4]) <= 1 && std::stoul(argv[6]) <= 1 &&
            std::stoull(argv[5]) > 0 && std::stoull(argv[5]) <= 10000, "invalid root-local query bounds");
        query(path, std::stoul(argv[4]) != 0, std::stoull(argv[5]), std::stoul(argv[6]) != 0, cache);
    } else if(mode == "projection-verify") {
        require(argc == 6 && valid_regime(argv[5]), "root-local verify ROOTS REGIME");
        verify(path, std::stoull(argv[4]), argv[5]);
    }
    else if(mode == "projection-write") {
        require(argc == 8 && std::stoull(argv[7]) <= 64 && std::stoul(argv[5]) <= 1, "root-local write arguments");
        write_probe(path, std::stoull(argv[4]), std::stoul(argv[5]) != 0, argv[6], std::stoull(argv[7]) * kMiB);
    } else if(mode == "projection-controls") { require(argc == 4, "root-local semantic arguments"); semantic_controls(path); }
    else if(mode == "projection-corruption") { require(argc == 4, "root-local corruption arguments"); corruption_controls(path); }
    else if(mode == "projection-crash") {
        require(argc == 5 && (std::string{argv[4]} == "before" || std::string{argv[4]} == "after"), "root-local crash arguments");
        semantic_crash(path, std::string{argv[4]} == "after");
    } else if(mode == "projection-crash-reopen") {
        require(argc == 6 && (std::string{argv[5]} == "before" || std::string{argv[5]} == "after"), "root-local crash reopen arguments");
        semantic_crash_reopen(path, std::stoull(argv[4]), std::string{argv[5]} == "after");
    } else throw std::runtime_error("invalid root-local projection command");
    return 0;
}

} // namespace root_local_experiment
