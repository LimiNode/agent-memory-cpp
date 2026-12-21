// Private synthetic qualification, not an installed API, writer or storage format.
// One authored conversation; RAM checkpoints and all borrowed data die with the probe.
#include "current_probe_support.hpp"
#include <cstdlib>
#include <agent_memory/domain/Sha256.hpp>

namespace {

am::ByteView bytes(const am::ByteBuffer& b) { return {b.data(), b.size()}; }
MDBX_val raw(am::ByteView b) { return {const_cast<std::uint8_t*>(b.data), b.size}; }
void checked(int rc) { require(rc == MDBX_SUCCESS, "native read refused"); }
MDBX_dbi dbi(MDBX_txn* txn, const char* name) {
    MDBX_dbi id{};
    checked(mdbx_dbi_open(txn, name, MDBX_DB_DEFAULTS, &id));
    unsigned flags = 0;
    checked(mdbx_dbi_flags(txn, id, &flags));
    require(!flags, "unexpected comparator");
    return id;
}
struct Key {
    Id entry = 0, rev = 0;
    bool operator==(Key rhs) const { return entry == rhs.entry && rev == rhs.rev; }
    am::EntryRef ref() const {
        return {conversation(), am::EntryId{entry}, am::EventRevision{rev}};
    }
};
Key key(const am::EntryRef& ref) {
    require(ref.conversation == conversation() && ref.entry.value() && ref.revision.value(), "foreign key");
    return {ref.entry.value(), ref.revision.value()};
}
am::ByteBuffer physical(Key k) {
    return cd::encode_revision_key({conversation().id, am::EntryId{k.entry}, am::EventRevision{k.rev}});
}
struct Frame {
    am::ConversationEnvelope envelope;
    Id size;
    Id generation;
};
struct Fault {
    am::ByteBuffer id;
    bool missing;
    bool observed = false;
    am::ByteBuffer damaged;
};
struct Read {
    mdbxc::Transaction txn;
    MDBX_dbi meta, events;
    cd::Profile profile;
    Id rows = 0, decoded = 0, total = 0;
    Id snapshot;
    Fault* fault = nullptr;
    explicit Read(Store& store)
        : txn(store.context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY)),
          meta(dbi(txn.handle(), "agent_memory_conversation_meta_v1")),
          events(dbi(txn.handle(), "agent_memory_conversation_events_v1")),
          snapshot(mdbx_txn_id(txn.handle())) {
        profile = cd::decode_profile_value(get(meta, cd::encode_profile_key()));
        const auto id = cd::encode_conversation_key(conversation().id);
        const auto stream = cd::decode_conversation_row(
            cd::unwrap_value(profile, cd::TableKind::Metadata, bytes(id), get(meta, id)));
        require(profile.allocation_namespace == conversation().allocation_namespace &&
            stream.scope.value() == access().scope.value() && stream.created_generation == 1 &&
            profile.conversation_count == 1 && profile.entry_count == profile.mapping_count &&
            profile.entry_count <= 65536 && stream.next_entry == profile.entry_count + 1 &&
            profile.generation == profile.revision_count + 1 && profile.generation <= 131072,
            "unsupported screen population");
    }
    am::ByteView get(MDBX_dbi table, const am::ByteBuffer& id) {
        auto k = raw(bytes(id));
        MDBX_val v{};
        checked(mdbx_get(txn.handle(), table, &k, &v));
        require(++rows <= 262144 && v.iov_len <= 256 * kMiB - total, "audit budget");
        total += v.iov_len;
        const auto* data = static_cast<const std::uint8_t*>(v.iov_base);
        if(fault && table == events && id == fault->id) {
            fault->observed = true;
            if(fault->missing) throw std::runtime_error("injected missing row");
            fault->damaged.assign(data, data + v.iov_len);
            fault->damaged.at(0) ^= 1U;
            return bytes(fault->damaged);
        }
        return {data, v.iov_len};
    }
    am::ByteView value(const am::ByteBuffer& id) {
        return cd::unwrap_value(profile, cd::TableKind::Events, bytes(id), get(events, id));
    }
    Key at(Id g) {
        require(g && g <= profile.generation, "generation range");
        const auto row = cd::decode_generation_row(value(cd::encode_generation_key(g)));
        require(row.conversation == conversation(), "foreign generation");
        if(g == 1) {
            require(!row.entry && row.kind == cd::GenerationKind::Create, "creation");
            return {};
        }
        require(row.entry.has_value() && row.kind == (row.entry->second.value() == 1 ?
            cd::GenerationKind::Import : cd::GenerationKind::Correction), "generation tag");
        return {row.entry->first.value(), row.entry->second.value()};
    }
    Frame read(Key k, Id frontier, Id expected = 0) {
        const auto row = cd::decode_revision_row_view(value(physical(k)));
        require(row.generation > 1 && row.generation <= frontier &&
            (expected ? expected == row.generation : at(row.generation) == k), "generation linkage");
        require(k.rev >= 1 && k.rev <= profile.quotas.revisions_per_entry &&
            (k.rev == 1 ? !row.receipt : row.receipt && row.receipt->previous_revision.value() == k.rev - 1),
            "revision linkage");
        auto env = am::deserialize_conversation_envelope(row.frame, {profile.descriptor.codec, true});
        require(key(env.metadata.ref) == k && env.metadata.scope.value() == access().scope.value() &&
            am::detail::conversation_payload_family(env) >= 0, "frame identity");
        ++decoded;
        return {std::move(env), row.frame.size, row.generation};
    }
};

struct Event {
    Id root = 0, rev = 0;
    int type = -1;
    Key retained{};
};
struct Root {
    Key origin{}, state{}, content{}, billed{};
    Status status = Status::Live;
    bool snapshot = false;
    bool operator==(const Root& r) const {
        return origin == r.origin && billed == r.billed && state == r.state && content == r.content &&
            status == r.status && snapshot == r.snapshot;
    }
};

// The checkpoint is trusted process-local scratch, not a persisted completeness
// proof. Bind its version, stream, policy, incarnation and native snapshot.
// No keys on disk, no cache hit across unobserved writes or after reopen.
struct Checkpoint {
    static constexpr unsigned kVersion = 1;
    unsigned version = kVersion;
    const Store* owner;
    cd::Incarnation incarnation;
    Id snapshot, frontier = 0, root_count = 0;
    std::string policy = access().policy_binding;
    std::vector<Event> events{{}};
    std::vector<Root> roots;
    Checkpoint(const Store& store, const Read& read)
        : owner(&store), incarnation(read.profile.incarnation), snapshot(read.snapshot) {
        events.reserve(read.profile.entry_count + 1);
    }
    void check(const Store& store, const Read& read, Id target) const {
        require(version == kVersion && owner == &store && incarnation == read.profile.incarnation &&
            snapshot == read.snapshot && policy == access().policy_binding &&
            root_count == roots.size() && frontier <= target && target <= read.profile.generation,
            "stale or foreign checkpoint");
    }
    Id capacity() const {
        return events.capacity() * sizeof(Event) + roots.capacity() * sizeof(Root);
    }
    Event event(Id id) const {
        require(id && id < events.size(), "missing event");
        return events[id];
    }
    void put(Id id, Event value) {
        if(id == events.size()) events.push_back(value);
        else events.at(id) = value;
    }
    Root root(Id pos) const { return roots.at(pos - 1); }
    void update(Id pos, Root value) { roots.at(pos - 1) = value; }
    Id add(Root value) { roots.push_back(value); return ++root_count; }
    Id entries() const { return events.size() - 1; }
};

// Replaying a tail must not copy a full checkpoint. Only modified keys live
// here. This overlay is discarded as a unit on any error or budget refusal.
struct Tail {
    const Checkpoint& base;
    Id frontier, root_count, count;
    std::map<Id, Event> events;
    std::map<Id, Root> roots;
    Tail(const Checkpoint& cp, Id target)
        : base(cp), frontier(cp.frontier), root_count(cp.root_count), count(cp.entries()) {
        require(target >= frontier && target - frontier <= kTail, "tail exceeds bound");
    }
    Event event(Id id) const {
        const auto it = events.find(id);
        return it == events.end() ? base.event(id) : it->second;
    }
    void put(Id id, Event value) { events[id] = value; count = std::max(count, id); }
    Root root(Id pos) const {
        const auto it = roots.find(pos);
        return it == roots.end() ? base.root(pos) : it->second;
    }
    void update(Id pos, Root value) { roots[pos] = value; }
    Id add(Root value) { roots[++root_count] = value; return root_count; }
    Id entries() const { return count; }
};

template<class Index>
void advance(Index& index, Read& read, Id target) {
    require(index.frontier <= target && target <= read.profile.generation, "invalid target");
    while(index.frontier < target) {
        const auto g = index.frontier + 1;
        const auto k = read.at(g);
        if(g == 1) { index.frontier = g; continue; }
        auto frame = read.read(k, g, g);
        const auto type = am::detail::conversation_payload_family(frame.envelope);
        if(k.rev > 1) {
            auto event = index.event(k.entry);
            require(event.rev + 1 == k.rev && type == event.type, "correction chain");
            const auto prior = read.read({k.entry, event.rev}, g - 1);
            require(am::detail::same_conversation_immutable_binding(frame.envelope, prior.envelope),
                "corrected structural target");
            // Corrections change representation only. A Restore points at an
            // exact earlier revision, never at the latest visible revision.
            if(event.root) {
                auto root = index.root(event.root);
                if(root.origin.entry == k.entry) root.origin = k;
                if(root.billed.entry == k.entry) root.billed = k;
                if(root.state.entry == k.entry) {
                    root.state = k;
                    if(type < 3) root.content = k;
                }
                index.update(event.root, root);
            }
            event.rev = k.rev;
            index.put(k.entry, event);
        } else {
            require(k.entry == index.entries() + 1 && k.rev == 1, "entry gap");
            Event event{0, k.rev, type, {}};
            if(type == 0 || type == 1) {
                event.root = index.add({k, k, k, k, Status::Live, type == 1});
            } else if(type >= 2 && type <= 4) {
                const auto& payload = std::get<am::ConversationPayload>(frame.envelope.payload);
                const auto affected = key(type == 2 ? std::get<am::ConversationEdited>(payload).affected :
                    type == 3 ? std::get<am::ConversationTombstoned>(payload).affected :
                    std::get<am::ConversationRestored>(payload).affected);
                const auto prior = index.event(affected.entry);
                require(prior.root && prior.rev >= affected.rev, "missing target");
                event.root = prior.root;
                if(type == 4) {
                    const auto exact = key(std::get<am::ConversationRestored>(payload).retained_state);
                    const auto state = index.event(exact.entry);
                    require(state.root == prior.root && state.rev >= exact.rev, "foreign retained state");
                    event.retained = state.type <= 2 ? exact : state.retained;
                    require(event.retained.entry, "missing retained content");
                }
                auto root = index.root(prior.root);
                if(root.status != Status::Ambiguous) {
                    if(root.state.entry != affected.entry || (type == 2 && root.status == Status::Deleted)) {
                        root.status = Status::Ambiguous;
                        root.state = root.content = {};
                    } else {
                        root.billed = root.state = k;
                        root.content = type == 2 ? k : event.retained;
                        root.status = type == 3 ? Status::Deleted : Status::Live;
                    }
                    index.update(prior.root, root);
                }
            }
            index.put(k.entry, event);
        }
        index.frontier = g;
    }
    if(target == read.profile.generation) require(index.entries() == read.profile.entry_count, "incomplete index");
}

am::ConversationContent take_content(Frame& frame) {
    auto& p = std::get<am::ConversationPayload>(frame.envelope.payload);
    if(auto* x = std::get_if<am::ConversationMessageCreated>(&p)) return std::move(x->content);
    if(auto* x = std::get_if<am::ConversationSnapshotObserved>(&p)) return std::move(x->content);
    return std::move(std::get<am::ConversationEdited>(p).replacement);
}

template<class Index>
am::ConversationReadResult page(const Index& index, Read& read, Id start = 0) {
    am::ConversationReadResult out;
    out.status = start + kPage < index.root_count ?
        am::ConversationReadStatus::Partial : am::ConversationReadStatus::Complete;
    out.commit_generation = index.frontier;
    for(Id i = start + 1; i <= std::min(start + kPage, index.root_count); ++i) {
        const auto root = index.root(i);
        auto origin = read.read(root.origin, index.frontier);
        am::ConversationMessageView item;
        item.origin = root.origin.ref();
        item.origin_metadata = std::move(origin.envelope.metadata);
        item.status = root.status;
        item.is_snapshot_origin = root.snapshot;
        if(root.state.entry) item.state = root.state.ref();
        auto charge = origin.size;
        std::optional<Frame> state;
        if(!(root.billed == root.origin)) state = read.read(root.billed, index.frontier);
        charge += state ? state->size : origin.size;
        if(root.content.entry) {
            item.content_ref = root.content.ref();
            std::optional<Frame> retained;
            Frame* current = &origin;
            if(!(root.content == root.origin)) {
                if(root.content == root.billed) current = &state.value();
                else {
                    retained = read.read(root.content, index.frontier);
                    current = &retained.value();
                }
            }
            item.content = take_content(*current);
            charge += current->size;
        }
        require(charge <= kMiB - out.output_bytes, "outside bounded screen");
        out.output_bytes += charge;
        out.messages.push_back(std::move(item));
    }
    return out;
}

void emit(const char* variant, Id distance, Id offset, double ms, Id rows, Id decoded) {
    std::cout << "{\"variant\":\"" << variant << "\",\"distance\":" << distance
              << ",\"offset\":" << offset << ",\"ms\":" << ms << ",\"rows\":" << rows
              << ",\"decodes\":" << decoded << "}\n";
}
void audit(const Checkpoint& cp, Read& read) {
    // All generations, including superseded revisions, must match the prefix.
    // Rebuilding and comparing is intentionally charged in the strict arm.
    Checkpoint rebuilt(*cp.owner, read);
    advance(rebuilt, read, cp.frontier);
    require(rebuilt.roots == cp.roots && rebuilt.events.size() == cp.events.size(), "incomplete checkpoint");
    for(std::size_t i = 1; i < rebuilt.events.size(); ++i) {
        const auto& a = rebuilt.events[i];
        const auto& b = cp.events[i];
        require(a.root == b.root && a.rev == b.rev && a.type == b.type && a.retained == b.retained,
            "stale checkpoint membership");
    }
}
enum class Integrity { Selected, Full };

am::ConversationReadResult probe(Store& store, const Checkpoint& cp, Id target, Id offset,
    Integrity mode, bool measure, Fault* fault = nullptr) {
    const auto start = Clock::now();
    Id rows = 0, decoded = 0;
    auto result = [&store, &cp, target, offset, mode, &rows, &decoded, fault]() {
        Read read(store);
        read.fault = fault;
        cp.check(store, read, target);
        Tail delta(cp, target);
        if(mode == Integrity::Full) audit(cp, read);
        advance(delta, read, target);
        auto output = page(delta, read, offset);
        rows = read.rows;
        decoded = read.decoded;
        return output;
    }();
    const auto ms = elapsed(start);
    if(measure) emit(mode == Integrity::Full ? "audit_and_tail" : "tail", target - cp.frontier, offset,
        ms, rows, decoded);
    return result;
}
void run(const std::string& path, Id distance, bool verify) {
    const auto opening = Clock::now();
    Store store(path, false, true, 64 * kMiB);
    const auto open_ms = elapsed(opening);
    Id target = 0;
    const auto begin = Clock::now();
    auto cp = [&store, distance, &target]() {
        Read read(store);
        target = read.profile.generation;
        require(distance <= kTail && distance < target, "invalid checkpoint distance");
        Checkpoint prefix(store, read);
        advance(prefix, read, target - distance);
        return prefix;
    }();
    const auto build_ms = elapsed(begin);
    const auto first = probe(store, cp, target, 0, Integrity::Selected, false);
    const auto built_ms = elapsed(begin);
    std::cout << "{\"variant\":\"prefix\",\"distance\":" << distance << ",\"frontier\":" << cp.frontier
        << ",\"roots\":" << cp.root_count << ",\"open_ms\":" << open_ms
        << ",\"capacity_bytes\":" << cp.capacity() << ",\"build_ms\":" << build_ms
        << ",\"build_and_page_ms\":" << built_ms << "}\n";
    const auto reused = probe(store, cp, target, 0, Integrity::Selected, true);
    const auto strict = probe(store, cp, target, 0, Integrity::Full, true);
    const auto expected = store.sink->read_current_at(access(), conversation(), limits(kPage, true), target);
    require_current_page_equal(first, expected, "tail first page");
    require_current_page_equal(reused, expected, "reused first page");
    require_current_page_equal(strict, expected, "audited first page");
    if(!verify) return;
    for(const auto frontier : {cp.frontier, cp.frontier + distance / 2, target}) {
        auto actual = store.sink->read_current_at(access(), conversation(), limits(kPage, true), frontier);
        Id offset = 0;
        for(;;) {
            const auto checked_page = probe(store, cp, frontier, offset, Integrity::Selected, false);
            require_current_page_equal(checked_page, actual, "historical parity");
            offset += actual.messages.size();
            if(!actual.continuation) break;
            require(actual.status == am::ConversationReadStatus::Partial && !actual.messages.empty(), "no progress");
            actual = store.sink->read_current(access(), conversation(), limits(kPage, true), actual.continuation);
        }
        std::cout << "{\"variant\":\"parity\",\"frontier\":" << frontier << ",\"messages\":" << offset << "}\n";
    }
}

template<class F> void refused(F action, const char* reason) {
    try { action(); } catch(const std::exception&) { return; }
    throw std::runtime_error(reason);
}

#include "current_commitment.ipp"

void controls(const std::string& path) {
    require(!std::filesystem::exists(path) && !std::filesystem::exists(path + "-lck"), "use new scratch DB");
    Store store(path, true);
    auto& sink = *store.sink;
    am::InMemoryConversationImportSink oracle(oracle_options());
    const auto applied = am::ConversationWriteStatus::Applied;
    require(sink.create_conversation(access(), conversation()).status == applied &&
        oracle.create_conversation(access(), conversation()).status == applied, "create");
    Id id = 0;
    auto admit = [&sink, &oracle, applied](const am::ConversationSourceObservation& input) {
        const auto a = sink.import_observation(access(), input);
        const auto b = oracle.import_observation(access(), input);
        require(a.status == applied && b.status == applied && a.ref && a.ref == b.ref &&
            a.commit_generation == b.commit_generation, "admit");
        return *a.ref;
    };
    auto correct = [&sink, &oracle, applied](am::EntryRef ref, const char* text) {
        auto result = sink.read_exact(access(), ref);
        auto& env = result.records.at(0).envelope;
        env.metadata.ref.revision = am::EventRevision{ref.revision.value() + 1};
        auto& p = std::get<am::ConversationPayload>(env.payload);
        if(auto* edit = std::get_if<am::ConversationEdited>(&p)) edit->replacement.text = text;
        else std::get<am::ConversationMessageCreated>(p).content.text = text;
        const auto a = sink.correct(access(), env, ref.revision, "representation");
        const auto b = oracle.correct(access(), env, ref.revision, "representation");
        require(a.status == applied && b.status == applied && a.ref && a.ref == b.ref &&
            a.commit_generation == b.commit_generation, "CAS correction");
        require(sink.correct(access(), env, ref.revision, "representation").status ==
            am::ConversationWriteStatus::Conflict, "stale CAS accepted");
        return *a.ref;
    };
    const auto checkpoint = [&store](Id frontier) {
        Read read(store);
        Checkpoint cp(store, read);
        advance(cp, read, frontier ? frontier : read.profile.generation);
        return cp;
    };
    const auto read_limits = limits(kPage, true);
    std::map<Id, am::ConversationReadResult> expected;
    const auto save = [&oracle, &read_limits, &expected]() {
        auto result = oracle.history().read_current(access(), conversation(), read_limits);
        const auto frontier = result.commit_generation;
        expected.emplace(frontier, std::move(result));
    };
    std::vector<am::EntryRef> roots;
    for(Id i = 0; i < 96; ++i) roots.push_back(admit(observation(++id, "root-" + std::to_string(i))));
    auto change = [&admit, &id](auto payload) {
        auto input = observation(++id, "");
        input.payload = std::move(payload);
        return admit(input);
    };
    const auto first = roots[0];
    const auto corrected = correct(first, "early correction");
    const auto edited = change(am::ConversationEdited{corrected, {"retained", {}}});
    const auto fixed = correct(edited, "new representation");
    const auto old = checkpoint(0);
    save();
    const auto pinned = sink.read_current(access(), conversation(), read_limits);
    const auto next = sink.read_current(access(), conversation(), read_limits, pinned.continuation);
    const auto gone = change(am::ConversationTombstoned{fixed});
    save();
    const auto restored = change(am::ConversationRestored{gone, edited});
    save();
    (void)correct(fixed, "late change must not rewrite restore");
    save();
    const auto gone_again = change(am::ConversationTombstoned{restored});
    (void)change(am::ConversationRestored{gone_again, restored});
    save();
    const auto dead = change(am::ConversationTombstoned{roots[1]});
    (void)change(am::ConversationEdited{dead, {"not a restore", {}}});
    save();
    (void)change(am::ConversationEdited{roots[2], {"a", {}}});
    (void)change(am::ConversationEdited{roots[2], {"b", {}}});
    save();
    (void)correct(roots[3], "changed on page");
    (void)correct(roots[40], "changed on pinned page");
    save();
    const auto target = expected.rbegin()->first;
    refused([&store, &old, target] { (void)probe(store, old, target, 0, Integrity::Selected, false); },
        "reused checkpoint after a write");
    const auto cp = checkpoint(old.frontier);
    for(const auto& item : expected) {
        const auto actual = sink.read_current_at(access(), conversation(), read_limits, item.first);
        require_current_page_equal(actual, item.second, "durable oracle");
        for(const auto mode : {Integrity::Full, Integrity::Selected}) {
            const auto checked_page = probe(store, cp, item.first, 0, mode, false);
            require_current_page_equal(checked_page, item.second, "checkpoint oracle");
        }
    }
    const auto repeated = probe(store, cp, cp.frontier, kPage, Integrity::Full, false);
    require_current_page_equal(repeated, next, "pinned second page");
    require_current_page_equal(sink.read_current(access(), conversation(), read_limits, pinned.continuation),
        next, "pinned continuation");
    const auto current = probe(store, cp, target, 0, Integrity::Full, false);
    require(current.messages[0].content_ref == edited && current.messages[0].content->text == "retained" &&
        current.messages[1].status == Status::Ambiguous && current.messages[2].status == Status::Ambiguous,
        "restore/ambiguous");
    const auto full = checkpoint(target);
    commitment_controls(store, full);
    require_current_page_equal(probe(store, full, target, 0, Integrity::Full, false),
        expected.rbegin()->second, "rebuild with prior corrections");
    auto bad = cp;
    ++bad.version;
    refused([&store, &bad, target] { (void)probe(store, bad, target, 0, Integrity::Selected, false); }, "version");
    bad = cp;
    bad.incarnation[0] ^= 1U;
    refused([&store, &bad, target] { (void)probe(store, bad, target, 0, Integrity::Selected, false); }, "incarnation");
    bad = cp;
    bad.policy = "other";
    refused([&store, &bad, target] { (void)probe(store, bad, target, 0, Integrity::Selected, false); }, "policy");
    bad = cp;
    bad.roots.pop_back();
    refused([&store, &bad, target] { (void)probe(store, bad, target, 0, Integrity::Selected, false); }, "lost root");
    bad = cp;
    bad.roots[1] = bad.roots[2];
    refused([&store, &bad, target] { (void)probe(store, bad, target, 0, Integrity::Full, false); }, "substituted root");
    const auto stale = checkpoint(target - kTail - 1);
    refused([&store, &stale, target] { (void)probe(store, stale, target, 0, Integrity::Selected, false); }, "tail");
    refused([&store, &full, target] { (void)probe(store, full, target - 1, 0, Integrity::Selected, false); }, "future");
    for(bool missing : {false, true}) {
        for(const auto& id_bytes : {physical(key(edited)), cd::encode_generation_key(target)}) {
            for(const auto mode : {Integrity::Full, Integrity::Selected}) {
                Fault fault{id_bytes, missing, false, {}};
                refused([&store, &cp, target, mode, &fault] {
                    (void)probe(store, cp, target, 0, mode, false, &fault);
                }, "damaged selected row");
                require(fault.observed, "injection not reached");
            }
        }
        Fault hidden{physical(key(roots.back())), missing, false, {}};
        (void)probe(store, cp, target, 0, Integrity::Selected, false, &hidden);
        require(!hidden.observed, "unexpected coverage");
        refused([&store, &cp, target, &hidden] {
            (void)probe(store, cp, target, 0, Integrity::Full, false, &hidden);
        }, "audit missed hidden row");
        require(hidden.observed, "audit injection not reached");
    }
    std::cout << "{\"variant\":\"controls\",\"frontiers\":" << expected.size()
        << ",\"checkpoint\":" << cp.frontier << ",\"generation\":" << target
        << ",\"proofs\":96,\"proof_scrubs_unread_data\":false"
        << ",\"pin\":true,\"selected_off_page_detection\":false,\"audit_off_page_detection\":true}\n";
}

void maintain(const std::string& source, const std::string& path) {
    // Only on a private copy of a closed synthetic screen, never a live backup.
    require(!std::filesystem::exists(path) && !std::filesystem::exists(path + "-lck") &&
        std::filesystem::copy_file(source, path), "need fresh scratch path");
    Store store(path, false);
    auto& sink = *store.sink;
    const auto lim = limits(kPage, true);
    const auto initial = sink.read_current(access(), conversation(), lim);
    auto edited = initial.messages.at(1).state;
    auto corrected = initial.messages.at(0).state;
    auto cp = [&store, &initial] {
        Read read(store);
        Checkpoint prefix(store, read);
        advance(prefix, read, initial.commit_generation);
        // Prepay room for the authored edit suffix. It creates no roots.
        prefix.events.reserve(prefix.events.size() + kTail);
        return prefix;
    }();
    const auto pin = sink.read_current(access(), conversation(), lim, initial.continuation);
    for(Id i = 0; i < kTail; ++i) {
        const auto text = "changing-" + std::to_string(i);
        auto input = observation(1000000 + i, "");
        input.payload = am::ConversationEdited{edited, {text, {}}};
        const bool correction = i % 2 != 0;
        am::ConversationEnvelope env;
        if(correction) {
            auto result = sink.read_exact(access(), corrected);
            env = std::move(result.records.at(0).envelope);
            env.metadata.ref.revision = am::EventRevision{corrected.revision.value() + 1};
            auto& payload = std::get<am::ConversationPayload>(env.payload);
            if(auto* edit = std::get_if<am::ConversationEdited>(&payload)) edit->replacement.text = text;
            else std::get<am::ConversationMessageCreated>(payload).content.text = text;
        }
        const auto start = Clock::now();
        const auto wrote = correction ? sink.correct(access(), env, corrected.revision, "maintenance") :
            sink.import_observation(access(), input);
        const auto committed = Clock::now();
        require(wrote.status == am::ConversationWriteStatus::Applied && wrote.ref &&
            wrote.commit_generation == cp.frontier + 1, "unexpected writer sequence");
        if(correction) corrected = *wrote.ref;
        else edited = *wrote.ref;
        Id reads = 0;
        {
            // Single writer only. Validate the observed successor before
            // publishing this RAM checkpoint. Any gap invalidates the run.
            Read read(store);
            require(read.snapshot == cp.snapshot + 1 && read.profile.incarnation == cp.incarnation &&
                read.profile.generation == wrote.commit_generation, "unobserved write");
            Tail delta(cp, wrote.commit_generation);
            advance(delta, read, wrote.commit_generation);
            require(delta.events.size() == 1 && delta.roots.size() == 1 &&
                delta.root_count == cp.root_count && delta.events.begin()->first == wrote.ref->entry.value() &&
                delta.events.begin()->second.rev == wrote.ref->revision.value(), "nonlocal update");
            for(const auto& item : delta.events) cp.put(item.first, item.second);
            for(const auto& item : delta.roots) cp.update(item.first, item.second);
            cp.frontier = delta.frontier;
            cp.snapshot = read.snapshot;
            reads = read.rows;
        }
        const auto update_ms = elapsed(committed);
        const auto combined_ms = elapsed(start);
        const auto actual = probe(store, cp, cp.frontier, 0, Integrity::Selected, false);
        const auto expected = sink.read_current(access(), conversation(), lim);
        require_current_page_equal(actual, expected, "incremental divergence");
        std::cout << "{\"variant\":\"" << (correction ? "correction" : "edit") << "\",\"index\":" << i
            << ",\"write_ms\":" << std::chrono::duration<double, std::milli>(committed - start).count()
            << ",\"update_ms\":" << update_ms << ",\"combined_ms\":" << combined_ms
            << ",\"rows\":" << reads << ",\"frontier\":" << cp.frontier << "}\n";
    }
    const auto result = probe(store, cp, cp.frontier, 0, Integrity::Full, false);
    require_current_page_equal(result, sink.read_current(access(), conversation(), lim), "final audit");
    require_current_page_equal(pin, sink.read_current(access(), conversation(), lim, initial.continuation),
        "continuation after 64 changes");
}

#include "current_checkpoint_crash.ipp"

} // namespace

int main(int argc, char** argv) try {
    if(argc == 4 && std::string(argv[1]) == "crash") { seed_failure(argv[2], std::stoi(argv[3])); return 1; }
    if(argc == 4 && std::string(argv[1]) == "recover") { verify_failure(argv[2], std::stoi(argv[3])); return 0; }
    if(argc == 3 && std::string(argv[1]) == "controls") { controls(argv[2]); return 0; }
    if(argc == 4 && std::string(argv[1]) == "maintain") { maintain(argv[2], argv[3]); return 0; }
    require(argc == 4 && std::filesystem::is_regular_file(argv[2]), "usage: checkpoint verify|time DB DISTANCE");
    const std::string mode(argv[1]);
    require(mode == "verify" || mode == "time", "unknown mode");
    run(argv[2], std::stoull(argv[3]), mode == "verify");
    return 0;
} catch(const std::exception& e) {
    std::cerr << "checkpoint: " << e.what() << '\n';
    return 1;
}
