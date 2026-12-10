#include <agent_memory/ingestion/ConversationSourceImporter.hpp>
#include <agent_memory/storage/DurableRecordStore.hpp>

#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
namespace am = agent_memory;

enum class Evidence { Historical, Stale, Current, Missing, Denied, Unavailable };
enum class Replay { Recorded, Same, Conflict, Refused };

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// One fixture slot models one scoped publication ID and one fixed recipe.
// It tests equality of evidence, not durable publication or authorization.
template <typename Witness>
Replay record_witness(std::optional<Witness>& slot, const Witness& witness, Evidence evidence) {
    if (evidence != Evidence::Historical) return Replay::Refused;
    if (slot) return *slot == witness ? Replay::Same : Replay::Conflict;
    slot = witness;
    return Replay::Recorded;
}

const am::ScopeId scope{"exact-source-fixture"};
const am::ConversationRef conversation{"episode", am::ConversationId{std::uint64_t{1}}};
const am::ConversationStoreAccess access{scope, "fixture-policy"};
const am::ArtifactBindingId attachment{"source-archive@1"};

am::ConversationSourceObservation observation(std::string key) {
    am::ConversationSourceObservation result;
    result.conversation = conversation;
    result.scope = scope;
    result.producer = "exact-source-fixture";
    result.source.identity = am::ConversationSourceIdentity::ExternalEvent;
    result.source.event = am::ExternalObjectRef{"fixture", "source", "conversation", "event",
        std::nullopt, am::ExternalObjectKey{key}};
    result.source.revision = am::SourceRevisionId{"archive@1"};
    result.source.adapter_recipe = "source-admission-v1";
    result.source.evidence = {attachment, std::move(key)};
    result.payload = am::ConversationSourceMessage{am::ConversationSourceMessageKind::Created,
        {std::string{"original evidence"}, {}}};
    return result;
}

struct ConversationWitness {
    am::EntryRef exact_content;
    am::EntryRef observed_state;
    am::ArtifactBindingId artifact;
    std::uint64_t frontier;
};

bool operator==(const ConversationWitness& a, const ConversationWitness& b) {
    return a.exact_content == b.exact_content && a.observed_state == b.observed_state &&
        a.artifact == b.artifact && a.frontier == b.frontier;
}

Evidence observe_conversation(const am::IConversationHistory& history,
                              const am::ConversationStoreAccess& host_access,
                              const ConversationWitness& witness, bool current) {
    const auto exact = history.read_exact(host_access, witness.exact_content);
    if (exact.status == am::ConversationReadStatus::Denied) return Evidence::Denied;
    if (exact.status == am::ConversationReadStatus::NotFound) return Evidence::Missing;
    if (exact.status != am::ConversationReadStatus::Complete || exact.records.size() != 1)
        return Evidence::Unavailable;
    const auto& original = exact.records.front();
    if (!(original.envelope.metadata.ref == witness.exact_content) ||
        original.commit_generation > witness.frontier || !original.envelope.metadata.source ||
        original.envelope.metadata.source->evidence.artifact != witness.artifact)
        return Evidence::Missing;
    const auto state = history.read_exact(host_access, witness.observed_state);
    if (state.status == am::ConversationReadStatus::Denied) return Evidence::Denied;
    if (state.status == am::ConversationReadStatus::NotFound) return Evidence::Missing;
    if (state.status != am::ConversationReadStatus::Complete || state.records.size() != 1)
        return Evidence::Unavailable;
    if (!(state.records.front().envelope.metadata.ref == witness.observed_state) ||
        state.records.front().commit_generation > witness.frontier) return Evidence::Missing;
    if (!current) return Evidence::Historical;
    const auto fold = history.read_current(host_access, witness.exact_content.conversation);
    if (fold.status != am::ConversationReadStatus::Complete || fold.messages.size() != 1)
        return Evidence::Unavailable;
    const auto& view = fold.messages.front();
    return view.status == am::ConversationMessageState::Live && view.state == witness.observed_state &&
        view.content_ref && *view.content_ref == witness.exact_content ? Evidence::Current : Evidence::Stale;
}

void conversation_episode() {
    am::ConversationImportOptions options;
    options.store.allocation_namespace = conversation.allocation_namespace;
    am::InMemoryConversationImportSink sink(options);
    require(sink.create_conversation(access, conversation).status == am::ConversationWriteStatus::Applied,
            "fixture create conversation");
    const auto first = sink.import_observation(access, observation("base"));
    require(first.status == am::ConversationWriteStatus::Applied && first.ref, "fixture admit base");
    const auto& history = sink.history();
    const ConversationWitness witness{*first.ref, *first.ref, attachment, first.commit_generation};
    const auto historic = [&] { return observe_conversation(history, access, witness, false); };
    const auto current = [&] { return observe_conversation(history, access, witness, true); };
    std::optional<ConversationWitness> receipt;
    require(historic() == Evidence::Historical && current() == Evidence::Current &&
        record_witness(receipt, witness, historic()) == Replay::Recorded, "base episode binding");
    auto missing = witness;
    missing.exact_content.revision = am::EventRevision{std::uint64_t{99}};
    require(observe_conversation(history, access, missing, false) == Evidence::Missing,
            "missing exact revision must not substitute");
    missing = witness;
    missing.observed_state.revision = am::EventRevision{std::uint64_t{99}};
    require(observe_conversation(history, access, missing, false) == Evidence::Missing,
            "missing exact state must not substitute");
    const am::ConversationStoreAccess denied{scope, ""};
    require(observe_conversation(history, denied, witness, false) == Evidence::Denied, "denied episode evidence");

    auto corrected = history.read_exact(access, *first.ref).records.at(0).envelope;
    corrected.metadata.ref.revision = am::EventRevision{std::uint64_t{2}};
    corrected.payload = am::ConversationPayload{
        am::ConversationMessageCreated{{std::string{"corrected"}, {}}}};
    const auto correction = sink.correct(access, corrected, first.ref->revision, "fixture");
    require(correction.status == am::ConversationWriteStatus::Applied && correction.ref,
            "fixture correction");
    require(historic() == Evidence::Historical && current() == Evidence::Stale,
            "correction changed historical evidence or left it current");
    require(record_witness(receipt, witness, historic()) == Replay::Same,
            "repeated original publication changed its witness");

    auto remove = observation("tombstone");
    remove.payload = am::ConversationTombstoned{*correction.ref};
    const auto gone = sink.import_observation(access, remove);
    require(gone.status == am::ConversationWriteStatus::Applied && gone.ref &&
            historic() == Evidence::Historical && current() == Evidence::Stale, "tombstone disposition");

    auto restore = observation("restore");
    restore.payload = am::ConversationRestored{*gone.ref, *first.ref};
    const auto restored = sink.import_observation(access, restore);
    require(restored.status == am::ConversationWriteStatus::Applied && restored.ref, "fixture restore");
    const ConversationWitness new_witness{*first.ref, *restored.ref, attachment, restored.commit_generation};
    require(historic() == Evidence::Historical && current() == Evidence::Stale &&
            observe_conversation(history, access, new_witness, false) == Evidence::Historical &&
            observe_conversation(history, access, new_witness, true) == Evidence::Current,
            "restore changed exact retained bytes or silently reactivated old publication");
    require(record_witness(receipt, new_witness, observe_conversation(history, access, new_witness, false)) ==
            Replay::Conflict,
            "same publication identity accepted a different state witness");
}

struct RuntimeWitness {
    am::QualifiedRecordRef record;
    am::RecordHistoricalFrontier frontier;
    am::QualifiedRecordDigest digest;
};

bool operator==(const RuntimeWitness& a, const RuntimeWitness& b) {
    return a.record == b.record && a.frontier == b.frontier && a.digest == b.digest;
}

Evidence observe_runtime(const am::IDurableRecordStore& store, bool authorized,
                         const RuntimeWitness& witness, bool current) {
    if (!authorized) return Evidence::Denied; // Host policy input, not a RecordRef credential.
    const auto pin = store.resolve_frontier(witness.frontier);
    if (pin.status == am::RecordReadStatus::ForeignStore || pin.status == am::RecordReadStatus::NotFound)
        return Evidence::Missing;
    if (pin.status != am::RecordReadStatus::Found || !pin.frontier) return Evidence::Unavailable;
    const auto exact = store.read_qualified(witness.record, {}, &*pin.frontier);
    if (exact.status == am::RecordReadStatus::NotFound || exact.status == am::RecordReadStatus::ForeignStore)
        return Evidence::Missing;
    if (exact.status != am::RecordReadStatus::Found || !exact.record) return Evidence::Unavailable;
    const auto commit = store.lookup_commit(witness.frontier.batch, {}, &*pin.frontier);
    if (commit.status != am::RecordReadStatus::Found || !commit.commit) return Evidence::Unavailable;
    const auto& membership = exact.record->membership;
    if (!(membership.batch == witness.frontier.batch) ||
        membership.record_count != commit.commit->ordered_records.size() ||
        membership.record_index >= membership.record_count ||
        !(commit.commit->ordered_records[membership.record_index] == witness.record.local) ||
        !(exact.record->envelope.content_digest == witness.digest)) return Evidence::Missing;
    if (!current) return Evidence::Historical;
    // This episode describes the current workflow step, not every stream.
    const auto head = store.head(witness.record.local.stream);
    if (head.status != am::RecordReadStatus::Found || !head.head) return Evidence::Unavailable;
    return head.head->next_sequence == witness.record.local.sequence + 1 &&
        head.head->last_digest && *head.head->last_digest == witness.digest ? Evidence::Current : Evidence::Stale;
}

am::RecordEnvelope runtime_record(const am::RecordStreamId& stream, std::uint64_t sequence,
                                  std::uint8_t code,
                                  std::optional<am::QualifiedRecordDigest> predecessor = {}) {
    am::ByteBuffer bytes{code, 0x00, 0xff};
    auto digest = am::digest_record_payload({"opaque-fixture", 1}, {bytes.data(), bytes.size()});
    return {{stream, sequence}, std::move(digest), std::move(bytes), std::move(predecessor)};
}

void runtime_episode() {
    am::RecordStoreIdentity identity{
        {"fixture", "journal", "episode", "record-store", std::nullopt, am::ExternalObjectKey{"run"}},
        {1}};
    am::RecordStoreOptions options{scope};
    options.identity = identity;
    am::InMemoryDurableRecordStore store(options);
    const am::RecordStreamId workflow{scope, "workflow"}, attempt{scope, "attempt"}, authority{scope, "authority"};
    const am::RecordBatchId id{scope, "transition"};
    const auto seed = runtime_record(authority, 1, 0xa0);
    require(store.append_batch({{scope, "seed"}, {{authority, 1, {}}}, {seed}}) ==
            am::RecordMutationStatus::Committed, "fixture authority seed");
    const auto entry = runtime_record(workflow, 1, 0x01);
    require(store.append_batch({id, {{workflow, 1, {}}, {attempt, 1, {}}, {authority, 2, seed.content_digest}},
            {entry, runtime_record(attempt, 1, 0x02)}}) == am::RecordMutationStatus::Committed,
            "fixture runtime transition commit");
    const auto committed = store.lookup_commit(id);
    require(committed.status == am::RecordReadStatus::Found && committed.commit &&
            committed.commit->expected_heads.size() == 3 &&
            committed.commit->ordered_records == std::vector<am::RecordRef>{{workflow, 1}, {attempt, 1}},
            "runtime episode requires original batch evidence");
    const auto& guard = committed.commit->expected_heads.back();
    require(guard.stream == authority && guard.next_sequence == 2 &&
            guard.last_digest == seed.content_digest, "runtime episode lost its original guard-only operand");
    const RuntimeWitness witness{{identity, entry.ref}, {identity, id, committed.commit->publication_ordinal},
        entry.content_digest};
    const auto historic = [&] { return observe_runtime(store, true, witness, false); };
    const auto current = [&] { return observe_runtime(store, true, witness, true); };
    std::optional<RuntimeWitness> receipt;
    require(historic() == Evidence::Historical && current() == Evidence::Current &&
        record_witness(receipt, witness, historic()) == Replay::Recorded, "runtime episode binding");
    require(observe_runtime(store, false, witness, false) == Evidence::Denied, "denied runtime evidence");
    auto missing = witness;
    ++missing.record.local.sequence;
    require(observe_runtime(store, true, missing, false) == Evidence::Missing,
            "future position did not remain missing at the exact anchor");
    require(store.append_batch({{scope, "later"}, {{workflow, 2, entry.content_digest}},
            {runtime_record(workflow, 2, 0x03, entry.content_digest)}}) == am::RecordMutationStatus::Committed,
            "fixture subsequent workflow state");
    require(historic() == Evidence::Historical && current() == Evidence::Stale &&
        observe_runtime(store, true, missing, false) == Evidence::Missing &&
        record_witness(receipt, witness, historic()) == Replay::Same,
        "new head substituted exact runtime evidence or invalidated its historical receipt");
    auto replacement = identity;
    replacement.incarnation[0] = 2;
    options.identity = replacement;
    am::InMemoryDurableRecordStore other(options);
    require(observe_runtime(other, true, witness, false) == Evidence::Missing,
            "replacement namespace resolved a foreign historical source");
}
} // namespace

int main() try {
    conversation_episode();
    runtime_episode();
    return 0;
} catch (const std::exception& error) {
    std::cerr << "exact source publication fixture: " << error.what() << '\n';
    return 1;
}
