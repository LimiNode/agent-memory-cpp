// Public C++17 host example. See guides/managed-memory-board.md for the writer contract.
#include <agent_memory/infrastructure/mdbx/MdbxCanonicalContentStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <agent_memory/storage/ManagedMemoryFacade.hpp>
#include <mdbx_containers/common.hpp>

#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <process.h>
#endif

namespace {
namespace am = agent_memory;
namespace ex = am::experimental;
using Journal = ex::MdbxDurableRecordStore;
using Head = am::RecordStreamHead;
using Fields = std::vector<std::string>;
using Number = std::uint64_t;
using Read = am::RecordReadStatus;
using Write = am::RecordMutationStatus;
const am::ScopeId scope{"example-project"};
const am::DocumentId document{"board"};
const am::RecordPayloadProfile profile{"example-board", 2};
// Two tasks, five growing streams apiece, two owners and two withdrawals.
constexpr Number stream_slots = 100;
constexpr Number max_board_records = 2 * (5 * stream_slots + 1) + 2;

struct Refusal { const char* status; };

// MinGW targeting MSVCRT cannot always link the UCRT std::_Exit wrapper.
[[noreturn]] void exit_without_unwind(int code) {
#ifdef _WIN32
    ::_exit(code);
#else
    std::_Exit(code);
#endif
}

void require(bool ok, const char* status = "Unknown") {
    if(!ok) {
        throw Refusal{status};
    }
}

Number number(std::string_view text, int base = 10) {
    Number value{};
    const auto end = text.data() + text.size();
    const auto r = std::from_chars(text.data(), end, value, base);
    require(r.ec == std::errc{} && r.ptr == end && (base != 10 || text == std::to_string(value)));
    return value;
}

// Exact bytes, including delimiters. This codec is local to this application profile.
std::string encode(const Fields& fields) {
    std::string bytes;
    for(const auto& field : fields) {
        bytes += std::to_string(field.size()) + ":" + field;
    }
    return bytes;
}

Fields decode(std::string_view bytes) {
    Fields fields;
    while(!bytes.empty()) {
        const auto colon = bytes.find(':');
        require(colon != bytes.npos && fields.size() < 16);
        const auto size = number(bytes.substr(0, colon));
        bytes.remove_prefix(colon + 1);
        require(size <= bytes.size());
        fields.emplace_back(bytes.substr(0, size));
        bytes.remove_prefix(size);
    }
    return fields;
}

am::ContentBlockId block_id(const std::string& task) {
    require(task == "1" || task == "2", "InvalidTask");
    return am::ContentBlockId{"item-" + task};
}

am::RecordStreamId stream(const std::string& kind, const std::string& task) {
    return {scope, kind + "/" + task};
}

bool same(const Head& a, const Head& b) {
    return a.stream == b.stream && a.next_sequence == b.next_sequence && a.last_digest == b.last_digest;
}

am::RecordEnvelope event(const Head& before, const Fields& fields) {
    // The journal checks this exact predecessor and position in the write CAS.
    require(before.next_sequence <= stream_slots, "ResourceLimit");
    const auto bytes = encode(fields);
    am::ByteBuffer payload(bytes.begin(), bytes.end());
    const auto digest = am::digest_record_payload(profile, {payload.data(), payload.size()});
    return {{before.stream, before.next_sequence}, digest, std::move(payload), before.last_digest};
}

void check_read(Read status) {
    require(status != Read::BudgetExhausted, "BudgetExhausted");
    require(status != Read::Unavailable, "Unavailable");
    require(status == Read::Found);
}

void check_write(Write status) {
    require(status != Write::Conflict, "Conflict");
    require(status != Write::ResourceLimit, "ResourceLimit");
    require(status != Write::Unavailable, "Unavailable");
    require(status == Write::Committed);
}

// The demo arguments represent identities already authenticated by the embedding host.
struct Access final : am::IManagedMemoryAccessPolicy {
    bool can_read(std::string_view who, const am::ManagedMemoryKey&, const am::ManagedMemoryRef&) const override {
        return who == "A" || who == "B" || who == "C" || who == "D";
    }
    bool can_edit(std::string_view who, const am::ManagedMemoryKey&, const am::ManagedMemoryRef&) const override {
        return who == "A";
    }
    bool can_rebind(std::string_view who, const am::ManagedMemoryKey& key,
                    const am::ManagedMemoryRef& ref) const override {
        return can_read(who, key, ref);
    }
    bool can_delete(std::string_view, const am::ManagedMemoryKey&, const am::ManagedMemoryRef&) const override {
        return false;
    }
};

struct Source {
    std::string task;
    Number document_revision;
    Number block_revision;
    Head head;
};

struct Claim {
    std::string actor;
    std::string id;
    std::string task;
    Number source_sequence;
    std::string note;
};

// Recovery verifies a small dedicated journal. CAS still protects every publication
// because a cut does not reserve the streams against a concurrent writer.
class Board final {
public:
    Board(Journal& journal, am::MdbxCanonicalContentStore& content, am::RecordStoreIdentity identity,
          std::string actor, std::string fault)
        : m_journal(journal), m_content(content), m_identity(std::move(identity)),
          m_actor(std::move(actor)), m_fault(std::move(fault)),
          m_aliases(m_content, m_content, m_access, m_actor) {
        require(m_fault != "deny" && m_access.can_read(m_actor, {}, {}), "Denied");
        am::RecordRecoveryRequest request;
        require(request.max_records >= max_board_records && request.max_batches >= max_board_records,
                "BudgetExhausted");
        request.store = m_identity;
        request.allowed_streams = {stream("withdraw", "B"), stream("withdraw", "D")};
        for(const auto* name : {"source", "owner", "audit", "refused", "review", "progress"}) {
            for(const auto* task : {"1", "2"}) {
                request.allowed_streams.push_back(stream(name, task));
            }
        }
        const auto recovered = journal.recover_journal(request);
        require(recovered.status != am::RecordRecoveryStatus::BudgetExhausted, "BudgetExhausted");
        require(recovered.status != am::RecordRecoveryStatus::Unavailable, "Unavailable");
        require(recovered.status == am::RecordRecoveryStatus::Complete && recovered.evidence);
        m_cut = *recovered.evidence;
        if(m_actor == "B" || m_actor == "D") {
            require(head("withdraw", m_actor).next_sequence == 1, "Denied");
        }
        if(m_fault == "budget") {
            m_limits.max_items = 1;
        }
    }

    std::string run(const std::string& action, const Fields& args);

private:
    Head head(const std::string& kind, const std::string& task) const {
        for(const auto& current : m_cut.stream_heads) {
            if(current.stream == stream(kind, task)) {
                return current;
            }
        }
        throw Refusal{"InvalidTask"};
    }

    am::StoredRecord exact(const am::RecordRef& ref, const am::RecordFrontier* pin = nullptr) const {
        const auto read = m_journal.read_qualified({m_identity, ref}, m_limits, pin);
        check_read(read.status);
        require(read.record && read.record->envelope.ref == ref &&
                read.record->envelope.content_digest.profile == profile);
        return *read.record;
    }

    static Fields fields(const am::StoredRecord& record) {
        const auto& p = record.envelope.canonical_payload;
        return decode(std::string(p.begin(), p.end()));
    }

    Fields latest(const Head& current) const {
        require(current.next_sequence > 1);
        auto record = exact({current.stream, current.next_sequence - 1}, &m_cut.frontier);
        require(current.last_digest == record.envelope.content_digest);
        return fields(record);
    }

    Source source_at(const std::string& task, Number sequence) const {
        const auto row = exact({stream("source", task), sequence});
        const auto data = fields(row);
        require(data.size() == 6 && data[0] == "published" && data[1] == task &&
                data[2] == document.value() && data[3] == block_id(task).value());
        return {task, number(data[4]), number(data[5]),
                {row.envelope.ref.stream, sequence + 1, row.envelope.content_digest}};
    }

    Source current_source(const std::string& task) const {
        const auto guard = head("source", task);
        require(guard.next_sequence > 1);
        const auto source = source_at(task, guard.next_sequence - 1);
        require(same(guard, source.head));
        check_current(source);
        return source;
    }

    void check_current(const Source& source) const {
        const auto block = block_id(source.task);
        const auto pinned = m_content.read_block(document, block, source.document_revision);
        const auto current = m_content.read_block(document, block);
        require(pinned && current && pinned->revision == source.block_revision &&
                current->revision == source.block_revision);
    }

    static Fields published(const std::string& task, Number revision, Number version) {
        return {"published", task, document.value(), block_id(task).value(),
                std::to_string(revision), std::to_string(version)};
    }

    void create();
    std::string edit(const std::string& task, const std::string& id, Number expected,
                     const std::string& replacement, bool adopt);
    std::string view(const std::string& task);
    std::string overview(const Fields& args) const;
    bool completed(const Source& source) const;
    std::string approval_id(const Source& source, const Head& owner, const Head& review,
                            const std::string& actor) const;
    am::RecordBatch proposal(const Claim& claim, const Source& source) const;
    std::optional<std::string> resolve(const std::string& id, const Claim* request = nullptr) const;
    std::string assign(const Claim& request);
    std::string decide(const std::string& action, const std::string& task, const std::string& id,
                       Number expected, Number previous);
    std::string proceed(const std::string& task, const std::string& id, Number expected, bool finish);
    void barrier() const;
    Journal& m_journal;
    am::MdbxCanonicalContentStore& m_content;
    am::RecordStoreIdentity m_identity;
    std::string m_actor;
    std::string m_fault;
    Access m_access;
    am::ManagedMemoryFacade m_aliases;
    am::VerifiedRecordRecovery m_cut;
    am::RecordReadLimits m_limits;
};

void Board::create() {
    require(m_actor == "A", "Denied");
    require(m_content.create_document({document, 0, am::Metadata{}, {
        {block_id("1"), 1, am::ContentBlockKind::Paragraph, std::nullopt, "Check retry receipts"},
        {block_id("2"), 1, am::ContentBlockKind::Paragraph, std::nullopt, "Run downstream client"}
    }}));
    const auto one = head("source", "1");
    const auto two = head("source", "2");
    check_write(m_journal.append_batch({{scope, "publish"}, {one, two},
        {event(one, published("1", 0, 1)), event(two, published("2", 0, 1))}}));
}

std::string Board::edit(const std::string& task, const std::string& id, Number expected,
                        const std::string& replacement, bool adopt) {
    require(m_actor == "A", "Denied");
    const auto key = am::ManagedMemoryKey{"example-project", task};
    const auto before = head("source", task);
    const auto bound = m_aliases.bind(key, document, block_id(task));
    require(bound.succeeded() && bound.reference && bound.block);
    require(bound.reference->document_revision == expected, "Conflict");
    if(adopt) {
        // Only under explicit writer exclusion after inspecting the pending intent.
        const auto pending = latest(before);
        require(pending == Fields{"editing", task, replacement} && replacement != id, "Conflict");
        check_write(m_journal.append_batch({{scope, "adopt/" + id}, {before},
            {event(before, published(task, expected, bound.block->revision))}}));
        return "Adopted";
    }
    const auto source = current_source(task);
    const am::ManagedMemoryEditRequest request{key, expected, bound.reference->binding_revision,
        am::ManagedMemoryEditMode::Replace, replacement, id, bound.reference};
    if(bound.block->text == replacement) {
        // A no-op cannot change a task. Still validate the live canonical head
        // through the editor, without advancing the source or revoking review.
        const auto result = m_aliases.edit(request);
        require(result.status == am::ManagedMemoryStatus::NoChange, "Conflict");
        return "NoChange";
    }
    // A pending intent must still leave room for publication or adoption.
    require(before.next_sequence < stream_slots, "ResourceLimit");
    const auto pending = event(before, {"editing", task, id});
    const Head fenced{before.stream, before.next_sequence + 1, pending.content_digest};
    check_write(m_journal.append_batch({{scope, "intent/" + id}, {source.head}, {pending}}));
    const auto result = m_aliases.edit(request);
    require(result.succeeded() && result.reference && result.block);
    if(m_fault == "split") {
        exit_without_unwind(42);
    }
    const auto after = published(task, result.reference->document_revision, result.block->revision);
    // A failure here cannot undo a canonical commit. Never report a safe-to-retry conflict.
    require(m_journal.append_batch({{scope, "edited/" + id}, {fenced}, {event(fenced, after)}})
            == Write::Committed);
    return "Published";
}

std::string Board::view(const std::string& task) {
    const auto source = current_source(task);
    const am::ManagedMemoryKey key{"example-project", task};
    require(m_aliases.bind(key, document, block_id(task), source.document_revision).succeeded());
    const auto read = m_aliases.read(key);
    require(read.block && read.block->revision == source.block_revision);
    const auto owner = head("owner", task);
    const auto name = owner.next_sequence == 1 ? "-" : latest(owner).at(1);
    return "Task " + task + " owner=" + name + " source=" + std::to_string(source.head.next_sequence - 1) +
        " document=" + std::to_string(source.document_revision) + " block=" + std::to_string(source.block_revision) +
        " progress=" + std::to_string(head("progress", task).next_sequence - 1) +
        " audit=" + std::to_string(head("audit", task).next_sequence - 1) + " text=" + read.block->text;
}

Fields command(const Claim& claim) {
    return {"claim", claim.actor, claim.id, claim.task, std::to_string(claim.source_sequence), claim.note};
}

am::RecordBatch Board::proposal(const Claim& claim, const Source& source) const {
    const Head owner{stream("owner", claim.task), 1, std::nullopt};
    const Head audit{stream("audit", claim.task), 1, std::nullopt};
    // An immutable source coordinate, never a refreshed head on delivery.
    const Head access{stream("withdraw", claim.actor), 1, std::nullopt};
    return {{scope, "claim/" + claim.id}, {owner, audit, source.head, access},
        {event(owner, {"owner", claim.actor, claim.id, claim.task, document.value(), block_id(claim.task).value(),
            std::to_string(source.document_revision), std::to_string(source.block_revision)}),
         event(audit, command(claim))}};
}

// Resolve by ID alone, or also compare a redelivered command. Do not pin this
// lookup to the initial cut: a competing delivery may just have committed.
std::optional<std::string> Board::resolve(const std::string& id, const Claim* request) const {
    const am::RecordBatchId batch{scope, "claim/" + id};
    const auto lookup = m_journal.lookup_commit(batch, m_limits);
    if(lookup.status == Read::NotFound) {
        return std::nullopt;
    }
    check_read(lookup.status);
    require(lookup.commit && lookup.commit->batch == batch);
    const auto& receipt = *lookup.commit;
    const auto count = receipt.ordered_records.size();
    require((count == 1 || count == 2) && receipt.expected_heads.size() == 4);

    std::vector<am::StoredRecord> members;
    for(std::size_t index = 0; index < count; ++index) {
        members.push_back(exact(receipt.ordered_records[index]));
        const auto& membership = members.back().membership;
        require(membership.batch == batch && membership.record_index == index &&
                membership.record_count == count);
    }
    const auto data = fields(members.back());
    require(data.size() == 6 && data[0] == "claim" && data[2] == id && (data[1] == "B" || data[1] == "D"));
    const Claim saved{data[1], id, data[3], number(data[4]), data[5]};
    const auto source = source_at(saved.task, saved.source_sequence);
    auto want = proposal(saved, source);
    if(count == 1) {
        // A terminal rejection captures a verified newer assignment or source,
        // not an attempt to rebuild the original CAS from live heads.
        const auto& guards = receipt.expected_heads;
        require(guards[0].stream == stream("refused", saved.task) &&
                guards[1].stream == stream("owner", saved.task) && guards[2].stream == source.head.stream &&
                same(guards[3], want.expected_heads[3]) &&
                (guards[1].next_sequence > 1 || guards[2].next_sequence > source.head.next_sequence));
        want.expected_heads = guards;
        want.appends = {event(guards.front(), command(saved))};
    }
    for(std::size_t i = 0; i < want.expected_heads.size(); ++i) {
        require(same(receipt.expected_heads[i], want.expected_heads[i]));
    }
    for(std::size_t i = 0; i < count; ++i) {
        const auto& actual = members[i].envelope;
        const auto& expected = want.appends[i];
        require(actual.ref == expected.ref && actual.predecessor == expected.predecessor &&
                actual.content_digest == expected.content_digest && actual.canonical_payload == expected.canonical_payload);
    }
    if(request) {
        require(data == command(*request), "Conflict");
    }
    require(m_actor == saved.actor, "Denied");
    if(count == 1) {
        return "Conflict";
    }
    return "Assigned " + saved.task + " owner=" + saved.actor + " document=" +
        std::to_string(source.document_revision) + " block=" + std::to_string(source.block_revision) +
        " ordinal=" + std::to_string(receipt.publication_ordinal);
}

void Board::barrier() const {
    if(m_fault == "barrier") {
        std::cout << "ready" << std::endl;
        std::string reply;
        require(std::getline(std::cin, reply) && reply == "go");
    }
}

std::string Board::assign(const Claim& request) {
    require(m_actor == "B" || m_actor == "D", "Denied");
    if(const auto prior = resolve(request.id, &request)) {
        return *prior;
    }
    require(request.note.size() <= 4096, "ResourceLimit");
    const auto observed_source = head("source", request.task);
    require(request.source_sequence > 0 && request.source_sequence < observed_source.next_sequence, "Unknown");
    const auto source = source_at(request.task, request.source_sequence);
    const auto batch = proposal(request, source);
    // Reserve room to inspect the success receipt before admitting a fresh command.
    require(m_limits.max_items >= batch.expected_heads.size() + batch.appends.size(), "BudgetExhausted");
    if(same(observed_source, source.head)) {
        check_current(source);
    }
    barrier();
    if(m_fault == "before") {
        exit_without_unwind(41);
    }
    const auto status = m_journal.append_batch(batch);
    if(status == Write::Committed && m_fault == "lost") {
        exit_without_unwind(43);
    }
    if(status != Write::Conflict && status != Write::Indeterminate) {
        check_write(status);
    }
    if(const auto receipt = resolve(request.id, &request)) {
        return *receipt;
    }
    require(status == Write::Conflict);

    // A competing identical delivery is not a rejection. Only publish a
    // negative receipt with proof that one original precondition is obsolete.
    const auto observed = [&](const am::RecordStreamId& target) {
        const auto result = m_journal.head(target, m_limits);
        check_read(result.status);
        require(result.head.has_value());
        return *result.head;
    };
    const auto access = batch.expected_heads.back();
    require(same(observed(access.stream), access), "Denied");
    const auto refused = observed(stream("refused", request.task));
    const auto owner = observed(stream("owner", request.task));
    const auto current = observed(stream("source", request.task));
    require(owner.next_sequence > 1 || current.next_sequence > source.head.next_sequence);
    const auto reject = m_journal.append_batch({batch.id, {refused, owner, current, access},
        {event(refused, command(request))}});
    if(reject != Write::Conflict && reject != Write::Indeterminate) {
        check_write(reject);
    }
    return resolve(request.id, &request).value_or("Unknown");
}

Fields decision(const std::string& action, const Source& source, const Fields& owner) {
    require(owner.size() == 8 && owner[0] == "owner" && owner[3] == source.task &&
            owner[4] == document.value() && owner[5] == block_id(source.task).value());
    return {action, "C", source.task, document.value(), block_id(source.task).value(),
            std::to_string(source.document_revision), std::to_string(source.block_revision),
            std::to_string(source.head.next_sequence - 1), owner[1], owner[2]};
}

std::string Board::decide(const std::string& action, const std::string& task,
                          const std::string& id, Number expected, Number previous) {
    require(m_actor == "C", "Denied");
    const auto source = current_source(task);
    const auto owner = head("owner", task);
    const auto review = head("review", task);
    require(owner.next_sequence == 2, "Unassigned");
    require(source.head.next_sequence - 1 == expected && review.next_sequence - 1 == previous, "Conflict");
    const auto result = event(review, decision(action, source, latest(owner)));
    barrier();
    check_write(m_journal.append_batch({{scope, "review/" + id}, {review, source.head, owner}, {result}}));
    return action == "approve" ? "Approved" : "Revoked";
}

// The last step cannot be superseded on the same source after completion.
// Its original CAS, not the current document head or approval, identifies that source.
bool Board::completed(const Source& source) const {
    const auto progress = head("progress", source.task);
    if(progress.next_sequence == 1) {
        return false;
    }
    const auto row = exact({progress.stream, progress.next_sequence - 1}, &m_cut.frontier);
    const auto data = fields(row);
    require(data.size() == 4 && data[2] == source.task && row.envelope.content_digest == progress.last_digest);
    if(data[0] == "progress") {
        return false;
    }
    const auto lookup = m_journal.lookup_commit(row.membership.batch, m_limits, &m_cut.frontier);
    check_read(lookup.status);
    require(data[0] == "complete" && lookup.commit && lookup.commit->ordered_records.size() == 1 &&
            lookup.commit->ordered_records.front() == row.envelope.ref);
    const auto& guards = lookup.commit->expected_heads;
    require(guards.size() == 5 && same(guards[0], {progress.stream, row.envelope.ref.sequence,
                                                row.envelope.predecessor}) &&
            guards[1].stream == source.head.stream &&
            guards[1].next_sequence <= source.head.next_sequence &&
            same(guards[2], head("owner", source.task)) &&
            guards[3].stream == stream("review", source.task) && guards[3].next_sequence > 1 &&
            same(guards[4], {stream("withdraw", data[1]), 1, std::nullopt}));
    if(guards[1].next_sequence < source.head.next_sequence) {
        return false;
    }
    require(same(guards[1], source.head));
    require(data[3] == approval_id(source, guards[2], guards[3], data[1]));
    return true;
}

std::string marked(const Fields& tasks) {
    std::string result;
    for(const auto& task : tasks) {
        if(!result.empty()) {
            result += ',';
        }
        result += task;
    }
    return result.empty() ? "-" : result;
}

std::string Board::overview(const Fields& args) const {
    // The host persists this bookmark per authenticated reader. It is not a grant.
    std::string incarnation;
    for(const auto byte : m_identity.incarnation) {
        constexpr char hex[] = "0123456789abcdef";
        incarnation += hex[byte >> 4];
        incarnation += hex[byte & 15];
    }
    Fields cursor{incarnation, m_actor};
    Fields prior;
    if(!args.empty()) {
        require(args.front().size() <= 64, "InvalidBookmark");
        try {
            prior = decode(args.front());
            require(prior.size() == 4 && number(prior[2]) > 0 && number(prior[3]) > 0);
        } catch(const Refusal&) {
            throw Refusal{"InvalidBookmark"};
        }
        require(prior[0] == incarnation && prior[1] == m_actor, "InvalidBookmark");
    }
    barrier();
    Fields open, available, mine, changed;
    for(const std::string task : {"1", "2"}) {
        const auto source = current_source(task);
        // Append-only public positions. Every owner commit includes an audit item.
        Number position = source.head.next_sequence - 1;
        for(const auto* name : {"audit", "review", "progress"}) {
            position += head(name, task).next_sequence - 1;
        }
        const auto previous = prior.empty() ? 0 : number(prior[cursor.size()]);
        require(previous <= position, "InvalidBookmark");
        cursor.push_back(std::to_string(position));
        if(position != previous) {
            changed.push_back(task);
        }
        if(!completed(source)) {
            open.push_back(task);
            const auto owner = head("owner", task);
            if(owner.next_sequence == 1) {
                available.push_back(task);
            } else if(latest(owner).at(1) == m_actor) {
                mine.push_back(task);
            }
        }
    }
    return "open=" + marked(open) + " available=" + marked(available) + " mine=" + marked(mine) +
        " changed=" + marked(changed) + " bookmark=" + encode(cursor);
}

std::string Board::approval_id(const Source& source, const Head& owner, const Head& review,
                               const std::string& actor) const {
    const auto approval = decision("approve", source, latest(owner));
    const auto expected = review.next_sequence - 1;
    const auto row = exact({review.stream, expected}, &m_cut.frontier);
    require(approval[8] == actor && row.envelope.content_digest == review.last_digest &&
            fields(row) == approval, "ReviewRequired");

    const auto proof = m_journal.lookup_commit(row.membership.batch, m_limits, &m_cut.frontier);
    check_read(proof.status);
    require(proof.commit && proof.commit->ordered_records.size() == 1 &&
            proof.commit->ordered_records.front() == row.envelope.ref &&
            proof.commit->expected_heads.size() == 3);
    const auto& guards = proof.commit->expected_heads;
    require(same(guards[0], {review.stream, expected, row.envelope.predecessor}) &&
            same(guards[1], source.head) && same(guards[2], owner), "ReviewRequired");
    return row.membership.batch.name;
}

std::string Board::proceed(const std::string& task, const std::string& id, Number expected, bool finish) {
    const auto source = current_source(task);
    const auto owner = head("owner", task);
    require(owner.next_sequence == 2, "Unassigned");
    require(latest(owner).at(1) == m_actor, "Denied");
    require(!completed(source), "Closed");
    const auto review = head("review", task);
    require(review.next_sequence > 1 && review.next_sequence - 1 == expected, "ReviewRequired");
    const auto progress = head("progress", task);
    const Fields step{finish ? "complete" : "progress", m_actor, task,
                      approval_id(source, owner, review, m_actor)};
    barrier();
    check_write(m_journal.append_batch({{scope, "progress/" + id},
        {progress, source.head, owner, review, head("withdraw", m_actor)},
        {event(progress, step)}}));
    if(m_fault == "lost") {
        exit_without_unwind(43);
    }
    return finish ? "Completed" : "Recorded";
}

std::string Board::run(const std::string& action, const Fields& args) {
    if(action == "init" && args.empty()) {
        create();
        return "Published";
    }
    if(action == "view" && args.size() == 1) {
        return view(args[0]);
    }
    if(action == "overview" && args.size() <= 1) {
        return overview(args);
    }
    require(!args.empty() && !args[0].empty() && args[0].size() <= 100, "InvalidRequest");
    const auto& id = args[0];
    if(action == "withdraw" && args.size() == 2) {
        require(m_actor == "A" && (args[1] == "B" || args[1] == "D"), "Denied");
        const Head access{stream("withdraw", args[1]), 1, std::nullopt};
        check_write(m_journal.append_batch({{scope, "withdraw/" + id}, {access},
            {event(access, {"withdraw", args[1]})}}));
        return "Withdrawn";
    }
    if(action == "resolve" && args.size() == 1) {
        return resolve(id).value_or("NoReceipt");
    }
    if(action == "claim" && args.size() == 4) {
        return assign({m_actor, id, args[1], number(args[2]), args[3]});
    }
    if(action == "edit-status" && args.size() == 1) {
        require(m_actor == "A", "Denied");
        const auto result = m_journal.lookup_commit({scope, "edited/" + id}, m_limits);
        if(result.status == Read::NotFound) {
            return "Unknown";
        }
        check_read(result.status);
        return "Published";
    }
    if(action == "inspect" && args.size() == 2) {
        require(m_actor == "A", "Denied");
        const auto& task = args[1];
        const auto guard = head("source", task);
        require(guard.next_sequence > 2 && latest(guard) == Fields{"editing", task, id});
        const auto old = source_at(task, guard.next_sequence - 2);
        const auto now = m_aliases.bind({"example-project", task}, document, block_id(task));
        require(now.succeeded() && now.reference && now.block);
        return "Unknown prior=" + std::to_string(old.document_revision) +
            " observed=" + std::to_string(now.reference->document_revision) +
            " block=" + std::to_string(now.block->revision) + " text=" + now.block->text;
    }
    if((action == "edit" || action == "adopt") && args.size() == 4) {
        return edit(args[1], id, number(args[2]), args[3], action == "adopt");
    }
    if((action == "approve" || action == "revoke") && args.size() == 4) {
        return decide(action, args[1], id, number(args[2]), number(args[3]));
    }
    if((action == "progress" || action == "complete") && args.size() == 3) {
        return proceed(args[1], id, number(args[2]), action == "complete");
    }
    if(action == "note" && args.size() == 2) {
        const auto audit = head("audit", args[1]);
        require(m_actor == "A" && audit.next_sequence > 1, "Denied");
        check_write(m_journal.append_batch({{scope, "note/" + id}, {audit},
            {event(audit, {"note", m_actor, id})}}));
        return "Recorded";
    }
    throw std::invalid_argument("invalid board command");
}

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** wide) try {
    std::vector<std::string> argv;
    for(int i = 0; i < argc; ++i) {
        argv.push_back(mdbxc::wide_to_utf8(wide[i]));
    }
#else
int main(int argc, char** args) try {
    const std::vector<std::string> argv(args, args + argc);
#endif
    if(argc < 5) {
        throw std::invalid_argument("usage: board FILE INCARNATION ACTOR COMMAND [ARGUMENTS...]");
    }
    const std::string path = argv[1], action = argv[4];
    const std::string_view incarnation = argv[2];
    const bool create = action == "init";
    require(!create || std::string_view{argv[3]} == "A", "Denied");
    const auto file = std::filesystem::u8path(path);
    require(create ? !std::filesystem::exists(file) : std::filesystem::is_regular_file(file), "Unavailable");
    require(incarnation.size() == 32, "InvalidRequest");
    ex::MdbxDurableRecordOptions options;
    options.table_prefix = "tasks";
    // Older writers do not understand completion. Refuse cross-profile opens in both directions.
    options.identity.logical_store = {"board", "local", "project", "assignments-v2", std::nullopt, {Number{1}}};
    for(std::size_t i = 0; i < options.identity.incarnation.size(); ++i) {
        options.identity.incarnation[i] = static_cast<std::uint8_t>(number(incarnation.substr(i * 2, 2), 16));
    }
    require(am::is_valid_record_store_identity(options.identity), "InvalidRequest");
    options.limits.scope = scope;
    options.companion_peak_dbis = 4;
    mdbxc::Config config;
    config.pathname = path;
    config.relative_to_exe = false;
    config.no_subdir = true;
    config.page_size = 4096;
    config.max_dbs = 64;
    options.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    Journal journal(options, create ? ex::RecordProfileOpenMode::CreateOnly : ex::RecordProfileOpenMode::ExistingOnly);
    am::MdbxCanonicalContentStoreOptions canonical;
    canonical.context = options.context;
    canonical.table_prefix = "board";
    am::MdbxCanonicalContentStore content(canonical);
    const auto* fault = std::getenv("AM_BOARD_TEST_CHECKPOINT");
    Board board(journal, content, options.identity, argv[3], fault ? fault : "");
    std::cout << board.run(action, Fields(argv.begin() + 5, argv.end())) << '\n';
    return 0;
} catch(const Refusal& failure) {
    std::cout << failure.status << '\n';
    return 0;
} catch(const ex::RecordProfileError&) {
    std::cout << "Unavailable\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr << "board: " << error.what() << '\n';
    return 2;
}
