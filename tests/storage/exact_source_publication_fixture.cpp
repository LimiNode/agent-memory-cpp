#include <agent_memory/ingestion/ConversationSourceImporter.hpp>
#include <agent_memory/storage/DurableRecordStore.hpp>

#if AGENT_MEMORY_HAS_MDBX
#include <agent_memory/domain/conversation_codec.hpp>
#include <agent_memory/domain/Resource.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/ingestion/StructuralSegmentSet.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxConversationImportSink.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxDerivedPublicationStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxEpisodeDestinationInternal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxResourceArtifactBindingStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxVerifiedArtifactHydration.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <string_view>
#endif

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

#if AGENT_MEMORY_HAS_MDBX

using PublicationStatus = am::DerivedPublicationReadStatus;

void field(am::ByteBuffer& out, std::uint64_t number) {
    for (unsigned shift = 64; shift != 0; shift -= 8)
        out.push_back(static_cast<std::uint8_t>(number >> (shift - 8)));
}

void field(am::ByteBuffer& out, std::string_view text) {
    field(out, text.size());
    out.insert(out.end(), text.begin(), text.end());
}

void field(am::ByteBuffer& out, const am::ByteBuffer& bytes) {
    field(out, bytes.size());
    out.insert(out.end(), bytes.begin(), bytes.end());
}

std::array<std::uint8_t, 32> digest(const am::ByteBuffer& bytes) {
    return am::sha256({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
}

struct EpisodeDatabase final {
    std::filesystem::path directory;
    EpisodeDatabase() {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned i = 0; i != 64; ++i) {
            const auto candidate = std::filesystem::temp_directory_path() /
                ("am-exact-episode-" + std::to_string(nonce) + "-" + std::to_string(i));
            if (std::filesystem::create_directory(candidate)) {
                directory = candidate;
                return;
            }
        }
        throw std::runtime_error("could not reserve an episode test directory");
    }
    ~EpisodeDatabase() {
        std::error_code ignored;
        std::filesystem::remove(directory / "episodes.mdbx", ignored);
        std::filesystem::remove(directory / "episodes.mdbx-lck", ignored);
        std::filesystem::remove(directory / "journal.mdbx", ignored);
        std::filesystem::remove(directory / "journal.mdbx-lck", ignored);
        std::filesystem::remove_all(directory / "mixed-cas", ignored);
        std::filesystem::remove(directory, ignored);
    }
    am::MdbxDerivedPublicationStoreOptions options() const {
        am::MdbxDerivedPublicationStoreOptions result;
        result.path = (directory / "episodes.mdbx").string();
        return result;
    }
};

class PersistedEpisode final {
public:
    PersistedEpisode(std::string name, std::string body, std::uint64_t generation,
                     am::DerivedDirectEvidence evidence) {
        request_.scope_id = scope;
        request_.publication_id = std::move(name);
        request_.kind = am::ProjectionKind::Summary;
        request_.output_revision = 1;
        request_.body = std::move(body);
        request_.generation = generation;
        request_.dependency_frontier = "observed-generation:" + std::to_string(generation);
        request_.direct_evidence = std::move(evidence);
    }

    bool publish(Evidence eligibility) {
        if (eligibility != Evidence::Current) return false;
        am::MdbxDerivedPublicationStore store(database_.options());
        store.publish(request_);
        return true;
    }

    void verify_reopened() const {
        am::MdbxDerivedPublicationStore store(database_.options());
        const auto expected = *request_.direct_evidence;
        const auto result = store.read_direct(scope, request_.publication_id, expected, request_.dependency_frontier);
        require(result.status == PublicationStatus::StoredMatch && result.publication &&
            !result.publication->fenced_admission && result.publication->request.body == request_.body &&
            result.publication->request.output_revision == 1, "exact publication did not survive reopen");
        require(store.read(scope, request_.publication_id, {}, request_.dependency_frontier).status ==
            PublicationStatus::StoredMismatch, "legacy unit matcher accepted direct publication");
        require(store.read_direct(am::ScopeId{"denied"}, request_.publication_id, expected,
            request_.dependency_frontier).status == PublicationStatus::ScopeMismatch, "foreign scope matched");
        auto wrong = expected;
        wrong.recipe_id += "-different";
        require(store.read_direct(scope, request_.publication_id, wrong, request_.dependency_frontier).status ==
            PublicationStatus::StoredMismatch, "wrong recipe matched");
        if (expected.ordered_inputs.size() > 1) {
            wrong = expected;
            std::reverse(wrong.ordered_inputs.begin(), wrong.ordered_inputs.end());
            require(store.read_direct(scope, request_.publication_id, wrong, request_.dependency_frontier).status ==
                PublicationStatus::StoredMismatch, "reordered inputs matched");
        }
        wrong = expected;
        wrong.ordered_inputs.back().evidence_sha256[0] ^= 0x01;
        require(store.read_direct(scope, request_.publication_id, wrong, request_.dependency_frontier).status ==
            PublicationStatus::StoredMismatch, "different exact evidence bytes matched");
        auto conflicting = request_;
        ++conflicting.output_revision;
        bool conflict = false;
        try { store.publish(std::move(conflicting)); }
        catch (const std::invalid_argument&) { conflict = true; }
        require(conflict, "changed revision overwrote publication");
    }

private:
    EpisodeDatabase database_;
    am::DerivedPublicationRequest request_;
};

am::DerivedDirectInput entry_input(const am::IConversationHistory& history, const am::EntryRef& ref) {
    const auto exact = history.read_exact(access, ref);
    require(exact.status == am::ConversationReadStatus::Complete && exact.records.size() == 1 &&
        exact.records[0].envelope.metadata.ref == ref, "no exact conversation source");
    am::ByteBuffer binding;
    field(binding, scope.value());
    field(binding, ref.conversation.allocation_namespace);
    field(binding, ref.conversation.id.value());
    field(binding, ref.entry.value());
    field(binding, ref.revision.value());
    field(binding, exact.records[0].commit_generation);
    return {"amce.exact_entry.v1", std::move(binding),
        digest(am::serialize_conversation_envelope(exact.records[0].envelope))};
}

std::string conversation_body(const am::IConversationHistory& history, const am::EntryRef& ref) {
    const auto exact = history.read_exact(access, ref);
    require(exact.status == am::ConversationReadStatus::Complete && exact.records.size() == 1,
        "episode recipe needs one exact source");
    const auto* payload = std::get_if<am::ConversationPayload>(&exact.records[0].envelope.payload);
    const auto* created = payload ? std::get_if<am::ConversationMessageCreated>(payload) : nullptr;
    require(created && created->content.text, "episode recipe needs retained message text");
    return "Message " + std::to_string(ref.entry.value()) + ": " + *created->content.text;
}

void record_ref_field(am::ByteBuffer& out, const am::RecordRef& ref) {
    field(out, ref.stream.scope.value());
    field(out, ref.stream.name);
    field(out, ref.sequence);
}

am::DerivedDirectEvidence runtime_inputs(const am::IDurableRecordStore& store,
                                        const am::RecordHistoricalFrontier& anchor,
                                        std::string* utf8 = nullptr) {
    const auto pin = store.resolve_frontier(anchor, {1, 8, 256, 2U * 1024U * 1024U});
    require(pin.status == am::RecordReadStatus::Found && pin.frontier, "no exact runtime frontier");
    const auto original = store.lookup_commit(anchor.batch, {16, 65536, 256, 2U * 1024U * 1024U},
        &*pin.frontier);
    require(original.status == am::RecordReadStatus::Found && original.commit &&
        original.commit->publication_ordinal == anchor.publication_ordinal, "no original receipt");
    am::ByteBuffer receipt;
    field(receipt, original.commit->expected_heads.size());
    for (const auto& guard : original.commit->expected_heads) {
        record_ref_field(receipt, {guard.stream, guard.next_sequence});
        receipt.push_back(guard.last_digest ? 1 : 0);
        if (guard.last_digest) {
            field(receipt, guard.last_digest->profile.name);
            field(receipt, guard.last_digest->profile.revision);
            receipt.push_back(static_cast<std::uint8_t>(guard.last_digest->algorithm));
            receipt.insert(receipt.end(), guard.last_digest->bytes.begin(), guard.last_digest->bytes.end());
        }
    }
    field(receipt, original.commit->ordered_records.size());
    for (const auto& ref : original.commit->ordered_records) record_ref_field(receipt, ref);
    const auto receipt_digest = digest(receipt);
    am::DerivedDirectEvidence evidence{"runtime-transition.v1", {}};
    for (const auto& ref : original.commit->ordered_records) {
        const auto exact = store.read_qualified({anchor.store, ref}, {1, 4096, 256, 2U * 1024U * 1024U},
            &*pin.frontier);
        require(exact.status == am::RecordReadStatus::Found && exact.record &&
            exact.record->membership.batch == anchor.batch &&
            exact.record->membership.record_index == evidence.ordered_inputs.size() &&
            exact.record->membership.record_count == original.commit->ordered_records.size(),
            "receipt member unresolved");
        am::ByteBuffer binding;
        field(binding, am::serialize_external_object_ref_bytes(anchor.store.logical_store));
        binding.insert(binding.end(), anchor.store.incarnation.begin(), anchor.store.incarnation.end());
        field(binding, anchor.batch.scope.value());
        field(binding, anchor.batch.name);
        field(binding, anchor.publication_ordinal);
        binding.insert(binding.end(), receipt_digest.begin(), receipt_digest.end());
        record_ref_field(binding, ref);
        const auto& content = exact.record->envelope.content_digest;
        if (utf8) {
            const auto& bytes = exact.record->envelope.canonical_payload;
            require(content.profile == am::RecordPayloadProfile{"fixture.markdown", 1} &&
                !bytes.empty() && bytes.size() <= 1024 &&
                am::digest_record_payload(content.profile, {bytes.data(), bytes.size()}) == content,
                "expected a bounded verified Markdown record");
            auto text = am::build_structural_segment_set(
                {reinterpret_cast<const char*>(bytes.data()), bytes.size()}, anchor.batch.name,
                {1024, 1024, 16}).normalized_utf8;
            if (!utf8->empty()) utf8->push_back('\n');
            utf8->append(text);
        }
        field(binding, content.profile.name);
        field(binding, content.profile.revision);
        binding.push_back(static_cast<std::uint8_t>(content.algorithm));
        evidence.ordered_inputs.push_back({"runtime.qualified_record.v1", std::move(binding), content.bytes});
    }
    return evidence;
}

#endif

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
#if AGENT_MEMORY_HAS_MDBX
    PersistedEpisode episode{"conversation-original", conversation_body(history, witness.exact_content), witness.frontier,
        {"conversation-content.v1", {entry_input(history, witness.exact_content)}}};
    require(episode.publish(current()) && episode.publish(current()), "conversation publish/replay");
#endif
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
#if AGENT_MEMORY_HAS_MDBX
    require(!episode.publish(current()), "stale conversation admitted as current");
    episode.verify_reopened();
    PersistedEpisode restored_episode{"conversation-restored", conversation_body(history, new_witness.exact_content),
        new_witness.frontier, {"conversation-content.v1", {entry_input(history, new_witness.exact_content),
            entry_input(history, new_witness.observed_state)}}};
    require(restored_episode.publish(observe_conversation(history, access, new_witness, true)),
        "fresh restored-state episode refused");
    restored_episode.verify_reopened();
#endif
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
#if AGENT_MEMORY_HAS_MDBX
    const auto runtime_body = "Workflow step " + std::to_string(witness.record.local.sequence) +
        " committed with " + std::to_string(committed.commit->ordered_records.size()) + " records";
    PersistedEpisode episode{"runtime-original", runtime_body,
        witness.frontier.publication_ordinal, runtime_inputs(store, witness.frontier)};
    require(episode.publish(current()), "runtime episode publish refused");
#endif
    require(observe_runtime(store, false, witness, false) == Evidence::Denied, "denied runtime evidence");
    auto missing = witness;
    ++missing.record.local.sequence;
    require(observe_runtime(store, true, missing, false) == Evidence::Missing,
            "future position did not remain missing at the exact anchor");
    require(store.append_batch({{scope, "authority-only"}, {{authority, 2, seed.content_digest}},
            {runtime_record(authority, 2, 0x04, seed.content_digest)}}) == am::RecordMutationStatus::Committed &&
            current() == Evidence::Current, "unrelated stream change made the workflow episode stale");
#if AGENT_MEMORY_HAS_MDBX
    require(episode.publish(current()), "unrelated stream change interrupted replay");
#endif
    require(store.append_batch({{scope, "later"}, {{workflow, 2, entry.content_digest}},
            {runtime_record(workflow, 2, 0x03, entry.content_digest)}}) == am::RecordMutationStatus::Committed,
            "fixture subsequent workflow state");
    require(historic() == Evidence::Historical && current() == Evidence::Stale &&
        observe_runtime(store, true, missing, false) == Evidence::Missing &&
        record_witness(receipt, witness, historic()) == Replay::Same,
        "new head substituted exact runtime evidence or invalidated its historical receipt");
#if AGENT_MEMORY_HAS_MDBX
    require(!episode.publish(current()), "stale runtime episode admitted as current");
    episode.verify_reopened();
#endif
    auto replacement = identity;
    replacement.incarnation[0] = 2;
    options.identity = replacement;
    am::InMemoryDurableRecordStore other(options);
    require(observe_runtime(other, true, witness, false) == Evidence::Missing,
            "replacement namespace resolved a foreign historical source");
}

#if AGENT_MEMORY_HAS_MDBX
// Test adapter over the actual resource/retained artifact join and verified CAS range,
// not a body supplied by the derived-publication caller.
struct DocumentEvidence final {
    am::ResourceRevisionRef revision;
    am::VerifiedArtifactMaterializationRequest bytes;
};

std::optional<am::DerivedDirectInput> bound_document(
    const am::MdbxResourceArtifactBindingStore& joins, const am::MdbxArtifactMaterializer& artifacts,
    const am::ScopeId& authorized_scope, const DocumentEvidence& document, std::string* body = nullptr) {
    if (authorized_scope != scope) return std::nullopt;
    const auto joined = joins.find(document.revision);
    if (!joined || joined->source_revision_id != document.bytes.source_revision_id ||
        joined->artifact_binding_id != document.bytes.binding_id) return std::nullopt;
    const auto verified = artifacts.materialize(document.bytes);
    if (verified.status != am::VerifiedArtifactMaterializationStatus::Materialized ||
        am::sha256(verified.bytes) != document.revision.body_digest.bytes) return std::nullopt;
    if (body) *body = verified.bytes;
    am::ByteBuffer binding;
    field(binding, authorized_scope.value());
    field(binding, document.revision.resource_id.value());
    field(binding, document.revision.generation);
    field(binding, verified.source_revision_id.value());
    field(binding, verified.binding_id.value());
    field(binding, verified.artifact_id.value());
    return am::DerivedDirectInput{"test.verified-resource-revision.v1",
        std::move(binding), document.revision.body_digest.bytes};
}

namespace ed = am::experimental::episode_detail;
namespace ex = am::experimental;

constexpr ed::Recipe kNotes{am::KnowledgeUnitKind::Summary, "fixture.two-notes.utf8.v1",
    "two-notes:", 2, 2, 1};
constexpr ed::Recipe kMixed{am::KnowledgeUnitKind::Summary, "fixture.mixed-sources.v1",
    "mixed-sources:", 4, 4, 1};
constexpr ed::Recipe kDelivery{am::KnowledgeUnitKind::Summary, "fixture.delivery-frame.v1",
    "delivery-frame:", 4, 4, 1};

struct Output final {
    std::string body;
    am::DerivedDirectEvidence evidence;
};

using Anchors = std::array<am::RecordHistoricalFrontier, 2>;

Output notes(const am::IDurableRecordStore& runtime, const Anchors& anchors, std::size_t max_bytes,
    std::array<std::string, 2>* parts = nullptr) {
    require(anchors[0].store == anchors[1].store && anchors[0].batch.scope == scope &&
        anchors[1].batch.scope == scope && anchors[0].publication_ordinal < anchors[1].publication_ordinal,
        "foreign or unordered runtime inputs");
    Output output{{}, {std::string{kNotes.id}, {}}};
    std::array<std::string, 2> selected;
    const auto limit = std::min(max_bytes, ed::kMaxBody);
    for (std::size_t i = 0; i != anchors.size(); ++i) {
        auto verified = runtime_inputs(runtime, anchors[i], &selected[i]);
        require(verified.ordered_inputs.size() == 1, "recipe expects one note per batch");
        const auto room = limit - output.body.size();
        require((!i || room) && selected[i].size() <= room - (i ? 1 : 0), "aggregate UTF-8 byte limit");
        if (i) output.body.push_back('\n');
        output.body += selected[i];
        output.evidence.ordered_inputs.push_back(std::move(verified.ordered_inputs.front()));
    }
    if (parts) *parts = std::move(selected);
    return output;
}

struct ResolvedInputs final {
    std::array<am::DerivedDirectInput, 4> evidence;
    std::array<std::string, 4> text;
};

ResolvedInputs resolve_inputs(const am::IConversationHistory& messages, const am::EntryRef& sender,
    const am::IDurableRecordStore& runtime, const Anchors& anchors,
    const am::MdbxResourceArtifactBindingStore& joins, const am::MdbxArtifactMaterializer& artifacts,
    const DocumentEvidence& document) {
    ResolvedInputs resolved;
    resolved.evidence[0] = entry_input(messages, sender);
    resolved.text[0] = conversation_body(messages, sender);
    const auto item = bound_document(joins, artifacts, scope, document, &resolved.text[1]);
    require(item.has_value(), "cannot prove document identity");
    resolved.evidence[1] = *item;
    std::array<std::string, 2> parts;
    auto verified = notes(runtime, anchors, ed::kMaxBody, &parts);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        resolved.text[2 + i] = std::move(parts[i]);
        resolved.evidence[2 + i] = std::move(verified.evidence.ordered_inputs[i]);
    }
    return resolved;
}

Output mixed_summary(const ResolvedInputs& inputs) {
    Output out{{}, {std::string{kMixed.id}, {}}};
    for (std::size_t i = 0; i < inputs.text.size(); ++i) {
        if (i) out.body.push_back('\n');
        require(!inputs.text[i].empty() && out.body.size() <= ed::kMaxBody &&
            inputs.text[i].size() <= ed::kMaxBody - out.body.size(), "mixed output limit");
        out.body += inputs.text[i];
        out.evidence.ordered_inputs.push_back(inputs.evidence[i]);
    }
    return out;
}

// The nested transfer has three named roles and a fourth, independent source
// for the outer decision. Positions refer only to this manifest, not to names.
struct Approval final {
    std::string occurrence;
    struct Transfer final {
        std::size_t actor = 0, item = 1, recipient = 2;
    } transfer;
    std::size_t decision = 3;
};

constexpr const char* kPaths[]{"transfer.actor", "transfer.item", "transfer.recipient", "decision"};

Output delivery(const Approval& frame, const ResolvedInputs& inputs) {
    const auto& transfer = frame.transfer;
    auto roles = std::array<std::size_t, 4>{transfer.actor, transfer.item, transfer.recipient, frame.decision};
    auto sorted = roles;
    std::sort(sorted.begin(), sorted.end());
    require(sorted == std::array<std::size_t, 4>{0, 1, 2, 3} &&
        transfer.item == 1 && frame.decision == 3 && !frame.occurrence.empty() && frame.occurrence.size() <= 64,
        "invalid approval frame");
    Output output{"Approval(Transfer)", {std::string{kDelivery.id}, {}}};
    for (std::size_t i = 0; i != roles.size(); ++i) {
        output.body += "\n" + std::string{kPaths[i]} + "=" + inputs.text.at(roles[i]);
        require(output.body.size() <= ed::kMaxBody, "oversized role-aware body");
        const auto& ref = inputs.evidence.at(roles[i]);
        am::ByteBuffer binding;
        field(binding, frame.occurrence);
        field(binding, kPaths[i]);
        field(binding, ref.source_profile);
        field(binding, ref.binding);
        output.evidence.ordered_inputs.push_back({"fixture.role-ref.v1", std::move(binding), ref.evidence_sha256});
    }
    return output;
}

Approval read_approval(const Output& stored, const ResolvedInputs& inputs) {
    require(stored.evidence.recipe_id == kDelivery.id && stored.evidence.ordered_inputs.size() == 4,
        "unknown approval schema");
    Approval result;
    std::array<std::size_t*, 4> slots{&result.transfer.actor, &result.transfer.item,
        &result.transfer.recipient, &result.decision};
    for (std::size_t role = 0; role != slots.size(); ++role) {
        const auto& input = stored.evidence.ordered_inputs[role];
        require(input.source_profile == "fixture.role-ref.v1", "unknown role binding");
        ed::BindingReader reader{input.binding};
        const auto occurrence = reader.take_field(64);
        if (!role) result.occurrence = occurrence;
        require(result.occurrence == occurrence && reader.take_field(32) == kPaths[role],
            "cross-occurrence or wrong role");
        const auto profile = reader.take_field(128);
        const auto length = reader.take_number();
        require(length && length <= 4096, "invalid nested reference length");
        const auto ref = reader.take(static_cast<std::size_t>(length));
        require(reader.cursor == input.binding.size(), "trailing role bytes");
        const auto matches = [&](const am::DerivedDirectInput& source) {
            return source.source_profile == profile && source.evidence_sha256 == input.evidence_sha256 &&
                std::equal(source.binding.begin(), source.binding.end(), ref.data, ref.data + ref.size);
        };
        const auto found = std::find_if(inputs.evidence.begin(), inputs.evidence.end(), matches);
        require(found != inputs.evidence.end() && std::none_of(found + 1, inputs.evidence.end(), matches),
            "role must resolve to one exact input");
        *slots[role] = static_cast<std::size_t>(found - inputs.evidence.begin());
    }
    require(delivery(result, inputs).body == stored.body, "invalid role-aware body");
    return result;
}

template<class Action>
bool rejected(Action&& action) {
    try { action(); }
    catch (const std::invalid_argument&) { return true; }
    catch (const std::runtime_error&) { return true; }
    return false;
}

bool matches(const ed::EpisodeDestination& target, const ed::Recipe& recipe,
             am::KnowledgeUnitId id, const Output& expected) {
    am::mdbx_detail::DestinationReadBudget budget{32, 262144, 262144};
    const auto result = target.read(recipe, scope, id, budget);
    if (result.status != ex::EpisodeReadStatus::Historical || !result.episode) return false;
    const auto& request = result.episode->request;
    return request.body == expected.body && request.direct_evidence &&
        request.direct_evidence->recipe_id == expected.evidence.recipe_id &&
        std::equal(expected.evidence.ordered_inputs.begin(), expected.evidence.ordered_inputs.end(),
            request.direct_evidence->ordered_inputs.begin(), request.direct_evidence->ordered_inputs.end(),
            ed::same_input);
}

void check_deferred_roles(const ed::EpisodeDestination& target, am::KnowledgeUnitId original,
    am::KnowledgeUnitId reversed, const ResolvedInputs& inputs, const Output& frame,
    const Output& swap, const Output& other) {
    for (const auto& id : {original, reversed}) {
        am::mdbx_detail::DestinationReadBudget budget{32, 262144, 262144};
        const auto stored = target.read(kDelivery, scope, id, budget);
        require(stored.status == ex::EpisodeReadStatus::Historical && stored.episode &&
            stored.episode->request.direct_evidence, "missing structured historical publication");
        const auto& request = stored.episode->request;
        const auto decoded = read_approval({request.body, *request.direct_evidence}, inputs);
        require(decoded.occurrence == "transfer@1" && decoded.transfer.actor == (id == original ? 0U : 2U) &&
            decoded.transfer.recipient == (id == original ? 2U : 0U) &&
            decoded.transfer.item == 1 && decoded.decision == 3, "incorrect nested role resolution");
    }
    const auto rejects = [&](Output altered) {
        return rejected([&] { (void)read_approval(altered, inputs); });
    };
    auto altered = frame;
    altered.evidence.ordered_inputs[3] = other.evidence.ordered_inputs[3];
    require(rejects(altered), "accepted mixed occurrence ids");
    altered = frame;
    altered.evidence.ordered_inputs[0] = swap.evidence.ordered_inputs[0];
    require(rejects(altered), "accepted duplicate role target");
    altered = frame;
    altered.evidence.ordered_inputs[1].binding.push_back(0);
    require(rejects(altered), "accepted trailing role bytes");
    altered = frame;
    altered.evidence.ordered_inputs[2].evidence_sha256.back() ^= 1;
    require(rejects(altered), "accepted a foreign role digest");
    altered = frame;
    altered.body = swap.body;
    require(rejects(altered), "accepted a mismatched derived body");
}

// The same window as the two episode adapters. Host grants are independent
// of the projection's roles. Re-resolve all exact inputs before final K.
template<class Resolve>
void check_role_window(const ed::EpisodeDestination& target, am::KnowledgeUnitId original,
    am::KnowledgeUnitId reversed, std::size_t document_bytes, Resolve resolve) {
    using Read = ex::EpisodeReadStatus;
    using Search = ex::EpisodeSearchStatus;
    struct Hit final { am::KnowledgeUnitId id; std::string body; };
    struct Candidate final { Read status = Read::Unavailable; std::optional<Hit> hit; };
    struct Result final { Search status = Search::Unavailable; std::vector<Hit> hits; };
    const auto select_first = [&](am::KnowledgeUnitId first, am::KnowledgeUnitId second,
                                  std::optional<std::size_t> actor, std::array<bool, 4> grants,
                                  std::size_t bytes) {
        am::mdbx_detail::DestinationReadBudget budget{64, 524288, 524288};
        auto result = ed::search_window<Result>({first, first, second}, "approval", Read::Historical,
            [&](am::KnowledgeUnitId id) -> Candidate {
                if (std::find(grants.begin(), grants.end(), false) != grants.end()) return {Read::Denied, {}};
                const auto stored = target.read(kDelivery, scope, id, budget);
                if (stored.status != Read::Historical || !stored.episode) return {stored.status, {}};
                const auto& request = stored.episode->request;
                if (!request.direct_evidence) return {};
                try {
                    const auto sources = resolve(std::min(bytes, document_bytes));
                    if (bytes < document_bytes) throw std::logic_error("over-budget CAS verification");
                    bytes -= document_bytes;
                    const auto approval = read_approval({request.body, *request.direct_evidence}, sources);
                    if (actor && approval.transfer.actor != *actor) return {Read::NotFound, {}};
                    return {Read::Historical, Hit{id, request.body}};
                } catch (const std::runtime_error&) { return {}; }
            });
        if (result.hits.size() > 1) result.hits.erase(result.hits.begin() + 1, result.hits.end());
        return result;
    };
    constexpr std::array<bool, 4> allow{true, true, true, true};
    const auto both = document_bytes * 2;
    const auto selected = select_first(reversed, original, 0, allow, both);
    require(selected.status == Search::Complete && selected.hits.size() == 1 &&
        selected.hits.front().id == original, "role selection applied after truncation");
    const auto any = select_first(reversed, original, {}, allow, both);
    require(any.status == Search::Complete && any.hits.size() == 1 && any.hits.front().id == reversed,
        "unexpected admitted window order");
    for (std::size_t source = 0; source != allow.size(); ++source) {
        auto grants = allow;
        grants[source] = false;
        const auto denied = select_first(original, reversed, 0, grants, both);
        require(denied.status == Search::Complete && denied.hits.empty(), "role or summary bypassed source denial");
    }
    const auto short_read = select_first(original, reversed, {}, allow, both - 1);
    require(short_read.status == Search::Unavailable && short_read.hits.empty(),
        "partial result leaked when the second source verification failed");
}

void extensions(const am::MdbxResourceArtifactBindingStore& joins,
    const am::MdbxArtifactMaterializer& artifacts, const DocumentEvidence& document) {
    EpisodeDatabase db;
    mdbxc::Config config;
    config.pathname = (db.directory / "journal.mdbx").string();
    config.relative_to_exe = false;
    config.no_subdir = true;
    config.page_size = 4096;
    constexpr std::uint64_t companion_peak = 3 + 5 + 1; // Other journal, typed units, projections/publications.
    config.max_dbs = 3 + companion_peak + 16;
    config.size_upper = 64U * 1024U * 1024U;
    config.growth_step = 1024U * 1024U;
    am::ConversationDurableProfileOptions profile{conversation.allocation_namespace,
        {8, 64, 8, 1024U * 1024U, 64, 1024U * 1024U}, 64U * 1024U * 1024U, 1024U * 1024U};
    profile.other_profile_peak_dbis = companion_peak;
    ex::MdbxDurableRecordOptions options;
    options.table_prefix = "source_notes";
    options.companion_peak_dbis = companion_peak;
    options.identity = {{"fixture", "journal", "notes", "record-store", std::nullopt,
                         am::ExternalObjectKey{"run"}}, {7}};
    options.limits.scope = scope;
    const am::RecordStreamId stream{scope, "flow"};
    const am::RecordStreamId guard{scope, "decision-authority"};
    const std::string first = u8"\u0410\u043d\u043d\u0430", second = u8"\u540c\u610f \U0001f4dd";
    const auto text = first + "\n" + second;
    Anchors anchors;
    am::EntryRef sender;
    am::KnowledgeUnitId history, mixed, approval, reversed;
    std::optional<am::QualifiedRecordDigest> previous;
    const auto append = [&](ex::MdbxDurableRecordStore& runtime, std::uint64_t sequence, std::string_view value) {
        const am::RecordBatchId batch{scope, "note-" + std::to_string(sequence)};
        am::ByteBuffer bytes(value.begin(), value.end());
        auto hash = am::digest_record_payload({"fixture.markdown", 1}, {bytes.data(), bytes.size()});
        require(runtime.append_batch({batch, {{stream, sequence, previous}, {guard, 1, {}}},
            {{{stream, sequence}, hash, std::move(bytes), previous}}}) == am::RecordMutationStatus::Committed,
            "note append");
        previous = hash;
        const auto commit = runtime.lookup_commit(batch);
        require(commit.commit && commit.commit->expected_heads.size() == 2, "lost guard-only stream");
        return am::RecordHistoricalFrontier{options.identity, batch, commit.commit->publication_ordinal};
    };
    {
        options.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
        auto messages = am::create_mdbx_conversation_import_sink(options.context, profile);
        require(messages->create_conversation(access, conversation).status == am::ConversationWriteStatus::Applied,
            "source creation");
        auto original = observation("sender");
        original.payload = am::ConversationSourceMessage{am::ConversationSourceMessageKind::Created,
            {std::string{"Rina"}, {}}};
        const auto imported = messages->import_observation(access, original);
        require(imported.status == am::ConversationWriteStatus::Applied && imported.ref, "sender admission");
        sender = *imported.ref;
        ex::MdbxDurableRecordStore runtime(options, ex::RecordProfileOpenMode::CreateOnly);
        anchors[0] = append(runtime, 1, first);
        anchors[1] = append(runtime, 2, second);
    }
    options.context.reset();
    for (bool verify : {false, true}) {
        options.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
        {
            auto messages = am::open_mdbx_conversation_import_sink(options.context, profile);
            ex::MdbxDurableRecordStore runtime(options, ex::RecordProfileOpenMode::ExistingOnly);
            ed::EpisodeDestination target(options.context, "fixture_extensions");
            const auto summary = notes(runtime, anchors, text.size());
            require(summary.body == text, "historical UTF-8 bytes changed");
            const auto inputs = resolve_inputs(messages->history(), sender, runtime, anchors, joins, artifacts, document);
            const auto note = mixed_summary(inputs);
            require(note.body == "Message 1: Rina\nA stable build note\n" + text,
                "body must come from the three verified sources");
            const auto frame = delivery({"transfer@1", {0, 1, 2}, 3}, inputs);
            const auto swap = delivery({"transfer@1", {2, 1, 0}, 3}, inputs);
            const auto other = delivery({"transfer@2", {0, 1, 2}, 3}, inputs);
            if (!verify) {
                history = target.publish(kNotes, scope, summary.body, summary.evidence, 2);
                mixed = target.publish(kMixed, scope, note.body, note.evidence, 2);
                approval = target.publish(kDelivery, scope, frame.body, frame.evidence, 2);
                reversed = target.publish(kDelivery, scope, swap.body, swap.evidence, 2);
                require(approval != reversed, "role swap collapsed different interpretations");
                require(messages->import_observation(access, observation("later")).status ==
                    am::ConversationWriteStatus::Applied, "later Conversation occurrence");
                append(runtime, 3, "newer");
                const auto malformed = append(runtime, 4, std::string_view{"\xf0\x9f", 2});
                auto foreign = anchors;
                ++foreign[1].store.incarnation.back();
                auto missing = sender;
                missing.entry = am::EntryId{std::uint64_t{63}};
                auto wrong = document;
                wrong.bytes.binding_id = am::ArtifactBindingId{"unmatched"};
                const auto resolve = [&](const am::EntryRef& actor, const Anchors& refs,
                                         const DocumentEvidence& item) {
                    return mixed_summary(resolve_inputs(messages->history(), actor, runtime, refs, joins, artifacts, item));
                };
                require(rejected([&] { (void)notes(runtime, anchors, text.size() - 1); }) &&
                    rejected([&] { (void)notes(runtime, {anchors[1], anchors[0]}, text.size()); }) &&
                    rejected([&] { (void)notes(runtime, {anchors[0], malformed}, ed::kMaxBody); }) &&
                    rejected([&] { (void)resolve(sender, foreign, document); }) &&
                    rejected([&] { (void)resolve(missing, anchors, document); }) &&
                    rejected([&] { (void)resolve(sender, anchors, wrong); }),
                    "unsupported selection admitted as historical evidence");
            }
            require(matches(target, kNotes, history, summary) && matches(target, kMixed, mixed, note) &&
                matches(target, kDelivery, approval, frame) &&
                matches(target, kDelivery, reversed, swap) && !matches(target, kDelivery, approval, swap) &&
                !matches(target, kDelivery, approval, other) && !matches(target, kNotes, approval, summary),
                "schema, nested role or occurrence check failed");
            check_deferred_roles(target, approval, reversed, inputs, frame, swap, other);
            check_role_window(target, approval, reversed, document.bytes.length, [&](std::size_t remaining) {
                auto selected = document;
                selected.bytes.verification_budget_bytes = remaining;
                return resolve_inputs(messages->history(), sender, runtime, anchors, joins, artifacts, selected);
            });
            require(target.publish(kDelivery, scope, frame.body, frame.evidence, 2) == approval &&
                target.publish(kMixed, scope, note.body, note.evidence, 2) == mixed &&
                target.publish(kNotes, scope, summary.body, summary.evidence, 2) == history,
                "historical recipe not replayable");
        }
        options.context.reset();
    }
}

// This fixture verifies shared persistence only. The source adapters, not the
// v3 manifest store, are responsible for proving access and revision identity.
void mixed_manifest_storage() {
    am::ConversationImportOptions import_options;
    import_options.store.allocation_namespace = conversation.allocation_namespace;
    am::InMemoryConversationImportSink messages(import_options);
    require(messages.create_conversation(access, conversation).status == am::ConversationWriteStatus::Applied,
            "mixed fixture create conversation");
    const auto message = messages.import_observation(access, observation("mixed"));
    require(message.status == am::ConversationWriteStatus::Applied && message.ref,
            "mixed fixture admit message");
    const am::RecordStoreIdentity identity{
        {"fixture", "journal", "mixed", "record-store", std::nullopt, am::ExternalObjectKey{"run"}},
        {1}};
    namespace ex = am::experimental;
    EpisodeDatabase journal;
    mdbxc::Config config;
    config.pathname = (journal.directory / "journal.mdbx").string();
    config.page_size = 4096;
    config.max_dbs = 19;
    ex::MdbxDurableRecordOptions options;
    options.table_prefix = "mixed_fixture";
    options.identity = identity;
    options.limits.scope = scope;
    const am::RecordStreamId workflow{scope, "workflow"}, attempt{scope, "attempt"},
        guard_only{scope, "authority"};
    const am::RecordBatchId batch{scope, "mixed-batch"};
    const auto first = runtime_record(workflow, 1, 0x07);
    am::RecordHistoricalFrontier anchor;
    am::DerivedDirectEvidence exact_runtime;
    {
        options.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
        ex::MdbxDurableRecordStore runtime(options, ex::RecordProfileOpenMode::CreateOnly);
        require(runtime.append_batch({batch, {{workflow, 1, {}}, {attempt, 1, {}}, {guard_only, 1, {}}},
                    {runtime_record(attempt, 1, 0x17), first}}) == am::RecordMutationStatus::Committed,
                "mixed fixture admit runtime batch");
        const auto committed = runtime.lookup_commit(batch);
        require(committed.status == am::RecordReadStatus::Found && committed.commit &&
                    committed.commit->expected_heads.size() == 3 &&
                    committed.commit->expected_heads[2].stream == guard_only &&
                    committed.commit->expected_heads[2].next_sequence == 1 &&
                    !committed.commit->expected_heads[2].last_digest &&
                    committed.commit->ordered_records == std::vector<am::RecordRef>{{attempt, 1}, first.ref},
                "mixed fixture needs verified original guards and caller order");
        anchor = {identity, batch, committed.commit->publication_ordinal};
        exact_runtime = runtime_inputs(runtime, anchor);
        require(runtime.append_batch({{scope, "later-workflow"}, {{workflow, 2, first.content_digest}},
                    {runtime_record(workflow, 2, 0x27, first.content_digest)}}) == am::RecordMutationStatus::Committed,
                "mixed fixture append a later workflow record");
    }
    options.context.reset();
    {
        options.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
        ex::MdbxDurableRecordStore reopened(options, ex::RecordProfileOpenMode::ExistingOnly);
        const auto after = runtime_inputs(reopened, anchor);
        require(after.ordered_inputs.size() == 2 && exact_runtime.ordered_inputs.size() == 2,
                "mixed fixture lost a runtime member");
        for (std::size_t i = 0; i != 2; ++i) {
            const auto& original = exact_runtime.ordered_inputs[i];
            const auto& recovered = after.ordered_inputs[i];
            require(original.source_profile == recovered.source_profile &&
                        original.binding == recovered.binding &&
                        original.evidence_sha256 == recovered.evidence_sha256,
                    "reopen changed historical runtime bindings after append");
        }
        am::RecordReadLimits refused;
        refused.max_work_items = 0;
        const auto denied_pin = reopened.resolve_frontier(anchor, refused);
        require(denied_pin.status == am::RecordReadStatus::BudgetExhausted && !denied_pin.frontier,
                "runtime source returned historical evidence after budget refusal");
    }
    options.context.reset();
    const std::string source_document = "A stable build note";
    am::ResourceRevision resource;
    resource.resource_id = am::ResourceId{"build-note"};
    resource.generation = 1;
    resource.body_digest = am::ResourceBodyDigest{am::ResourceBodyDigestAlgorithm::Sha256,
        am::sha256(source_document)};
    am::ByteBuffer document_binding;
    field(document_binding, scope.value());
    field(document_binding, resource.resource_id.value());
    field(document_binding, resource.generation);
    const am::DerivedDirectInput exact_document{"fixture.resource-revision.sha256.v1",
        std::move(document_binding), resource.body_digest->bytes};
    const am::DerivedDirectEvidence evidence{"fixture.mixed-summary.v1",
        {entry_input(messages.history(), *message.ref), exact_runtime.ordered_inputs.at(0),
            exact_runtime.ordered_inputs.at(1), exact_document}};
    PersistedEpisode mixed("mixed-three-inputs", source_document, 1, evidence);
    require(!mixed.publish(Evidence::Denied) && mixed.publish(Evidence::Current) &&
            mixed.publish(Evidence::Current), "mixed source refusal or exact replay failed");
    mixed.verify_reopened();

    // Keep the synthetic control above, then qualify real document admission
    // and reopen in combination with the actual Conversation and R2 resolvers.
    am::MdbxArtifactCatalogOptions catalog_options;
    catalog_options.path = (journal.directory / "episodes.mdbx").string();
    catalog_options.table_prefix = "mixed_resources";
    catalog_options.raw_cas_root = journal.directory / "mixed-cas";
    am::MdbxResourceArtifactBindingStoreOptions binding_options;
    binding_options.table_prefix = catalog_options.table_prefix;
    const am::ResourceRevisionRef revision{resource.resource_id, resource.generation, *resource.body_digest};
    DocumentEvidence document{revision, {}};
    document.bytes.source_revision_id = am::SourceRevisionId{"build-note@1"};
    document.bytes.binding_id = am::ArtifactBindingId{"build-note-original@1"};
    document.bytes.length = source_document.size();
    document.bytes.verification_budget_bytes = source_document.size();
    {
        const auto context = am::MdbxStorageContext::open(catalog_options.path);
        catalog_options.context = context;
        binding_options.context = context;
        am::MdbxArtifactCatalog catalog(catalog_options);
        const auto retained = catalog.ingest({
            document.bytes.source_revision_id, document.bytes.binding_id, "source-original",
            am::ArtifactRetentionClass::SourceOriginal, std::string{"text/plain"},
            std::string{"build-note.txt"}, 1, source_document});
        require(retained.status == am::ArtifactCatalogStatus::Ok && retained.record, "document source retention failed");
        document.bytes.expected_artifact_id = retained.record->artifact.id;
        document.bytes.expected_digest = retained.record->artifact.digest;
        am::MdbxResourceArtifactBindingStore joins(binding_options);
        joins.put({revision, document.bytes.source_revision_id, document.bytes.binding_id});
    }
    catalog_options.context.reset();
    binding_options.context.reset();
    {
        const auto context = am::MdbxStorageContext::open(catalog_options.path);
        catalog_options.context = context;
        binding_options.context = context;
        am::MdbxArtifactCatalog catalog(catalog_options);
        am::MdbxResourceArtifactBindingStore joins(binding_options);
        am::MdbxArtifactMaterializer artifacts(catalog);
        auto wrong = document;
        wrong.revision.generation += 1;
        require(!bound_document(joins, artifacts, scope, wrong) &&
                !bound_document(joins, artifacts, am::ScopeId{"foreign"}, document),
            "wrong exact revision or unauthorized scope resolved document evidence");
        wrong = document;
        --wrong.bytes.verification_budget_bytes;
        require(!bound_document(joins, artifacts, scope, wrong), "under-budget document proof accepted");
        auto admitted = bound_document(joins, artifacts, scope, document);
        require(admitted.has_value(), "exact document unavailable after reopen");
        options.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
        ex::MdbxDurableRecordStore reopened(options, ex::RecordProfileOpenMode::ExistingOnly);
        const auto runtime = runtime_inputs(reopened, anchor);
        const am::DerivedDirectEvidence inputs{"test.mixed-exact-source-admission.v1",
            {entry_input(messages.history(), *message.ref), runtime.ordered_inputs.at(0),
                runtime.ordered_inputs.at(1), std::move(*admitted)}};
        PersistedEpisode admitted_mixed("mixed-admitted", source_document, 1, inputs);
        require(admitted_mixed.publish(Evidence::Current), "verified mixed evidence refused");
        admitted_mixed.verify_reopened();
        extensions(joins, artifacts, document);
    }
}
#endif
} // namespace

int main() try {
    conversation_episode();
    runtime_episode();
#if AGENT_MEMORY_HAS_MDBX
    mixed_manifest_storage();
#endif
    return 0;
} catch (const std::exception& error) {
    std::cerr << "exact source publication fixture: " << error.what() << '\n';
    return 1;
}
