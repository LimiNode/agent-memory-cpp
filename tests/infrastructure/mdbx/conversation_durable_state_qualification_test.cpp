#include <agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace am = agent_memory;
namespace cd = agent_memory::detail::conversation_durable;

namespace {
constexpr const char* kTables[] = {"agent_memory_conversation_meta_v1",
    "agent_memory_conversation_events_v1", "agent_memory_conversation_sources_v1"};
void expect(bool value, const char* message) {
    if(!value) throw std::runtime_error(message);
}
void checked(int code) {
    if(code != MDBX_SUCCESS) throw std::runtime_error(mdbx_strerror(code));
}
am::ConversationRef conversation() { return {"state-qualification", am::ConversationId{std::uint64_t{1}}}; }
am::ConversationStoreAccess access() { return {am::ScopeId{"scope-a"}, "host-policy-v1"}; }
am::ConversationReadLimits limits() {
    return {4096, 32U * 1024U * 1024U, 8192, 32U * 1024U * 1024U};
}
am::ConversationImportOptions oracle_options(std::size_t entries = 4096) {
    am::ConversationImportOptions result;
    result.store.allocation_namespace = conversation().allocation_namespace;
    result.store.codec_limits.max_objects = 128;
    result.store.max_entries = entries; result.max_mappings = entries;
    return result;
}
am::ConversationSourceObservation message(const std::string& key) {
    am::ConversationSourceObservation result;
    result.conversation = conversation(); result.scope = access().scope;
    result.source.identity = am::ConversationSourceIdentity::ExternalEvent;
    result.source.event = am::ExternalObjectRef{"fixture", "state-source", "retained-run", "event",
        std::nullopt, am::ExternalObjectKey{key}};
    result.source.object = am::ExternalObjectRef{"fixture", "state-source", "retained-run", "message",
        std::nullopt, am::ExternalObjectKey{std::string("shared-message")}};
    result.source.revision = am::SourceRevisionId{"retained-archive@1"};
    result.source.adapter_recipe = "state-qualification-v1";
    result.source.evidence = {am::ArtifactBindingId{"retained-artifact@1"}, "records/" + key};
    result.producer = "retained-source-exporter";
    result.actor = am::ActorRef{"state-qualification", am::ActorId{std::uint64_t{7}}};
    result.observer = am::ActorRef{"state-qualification", am::ActorId{std::uint64_t{9}}};
    result.llm_role = am::ConversationLlmRole::User;
    result.source_unix_us = -17; result.observed_unix_us = 42;
    result.payload = am::ConversationSourceMessage{am::ConversationSourceMessageKind::Created,
        {"source text " + key, {am::ArtifactBindingId{"attachment@1"}}}};
    return result;
}
am::ByteBuffer metadata_bytes(const am::ConversationMetadata& metadata) {
    am::ConversationEnvelope envelope;
    envelope.metadata = metadata;
    envelope.payload = am::ConversationPayload{am::ConversationMessageCreated{{std::string("metadata witness"), {}}}};
    return am::serialize_conversation_envelope(envelope);
}
void same_write(const am::ConversationWriteResult& actual, const am::ConversationWriteResult& expected) {
    expect(actual.status == expected.status && actual.ref == expected.ref &&
        actual.commit_generation == expected.commit_generation, "oracle write/status/ref/original-generation mismatch");
}
void same_history(const am::ConversationReadResult& actual, const am::ConversationReadResult& expected) {
    const bool is_equal = actual.status == expected.status && actual.commit_generation == expected.commit_generation &&
        actual.records.size() == expected.records.size() && actual.visited_records == expected.visited_records &&
        actual.decoded_bytes == expected.decoded_bytes && actual.output_bytes == expected.output_bytes &&
        actual.continuation.has_value() == expected.continuation.has_value();
    if(!is_equal) {
        const auto diagnostic = [](const am::ConversationReadResult& result) {
            return std::to_string(static_cast<int>(result.status)) + "/" + std::to_string(result.commit_generation) + "/" +
                std::to_string(result.records.size()) + "/" + std::to_string(result.visited_records) + "/" +
                std::to_string(result.decoded_bytes) + "/" + std::to_string(result.output_bytes);
        };
        throw std::runtime_error("oracle History status/frontier/count/visits/decoded/output actual=" + diagnostic(actual) +
            " expected=" + diagnostic(expected));
    }
    for(std::size_t i = 0; i < actual.records.size(); ++i) {
        const auto& a = actual.records[i]; const auto& b = expected.records[i];
        expect(am::serialize_conversation_envelope(a.envelope) == am::serialize_conversation_envelope(b.envelope) &&
            a.commit_generation == b.commit_generation && a.correction.has_value() == b.correction.has_value(),
            "oracle History canonical frame/correction/generation mismatch");
        if(a.correction) expect(a.correction->previous_revision == b.correction->previous_revision &&
            a.correction->reason_code == b.correction->reason_code, "oracle correction receipt mismatch");
    }
}
void same_current(const am::ConversationReadResult& actual, const am::ConversationReadResult& expected) {
    expect(actual.status == expected.status && actual.commit_generation == expected.commit_generation &&
        actual.messages.size() == expected.messages.size() && actual.visited_records == expected.visited_records &&
        actual.decoded_bytes == expected.decoded_bytes && actual.output_bytes == expected.output_bytes &&
        actual.continuation.has_value() == expected.continuation.has_value(), "oracle Current frontier/count/budget mismatch");
    for(std::size_t i = 0; i < actual.messages.size(); ++i) {
        const auto& a = actual.messages[i]; const auto& b = expected.messages[i];
        expect(a.origin == b.origin && a.state == b.state && a.content_ref == b.content_ref && a.status == b.status &&
            a.is_snapshot_origin == b.is_snapshot_origin && a.content.has_value() == b.content.has_value() &&
            metadata_bytes(a.origin_metadata) == metadata_bytes(b.origin_metadata), "oracle Current state/metadata mismatch");
        if(a.content) expect(a.content->text == b.content->text && a.content->attachments == b.content->attachments,
            "oracle Current frozen content mismatch");
    }
}
using Snapshot = std::vector<std::tuple<std::string, std::string, std::string>>;
Snapshot snapshot(const std::shared_ptr<am::MdbxStorageContext>& context) {
    Snapshot result;
    auto transaction = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    for(const auto* table : kTables) {
        MDBX_dbi dbi{}; checked(mdbx_dbi_open(transaction.handle(), table, MDBX_DB_ACCEDE, &dbi));
        unsigned flags = 0; checked(mdbx_dbi_flags(transaction.handle(), dbi, &flags));
        result.emplace_back(table, std::string{}, std::to_string(flags));
        MDBX_cursor* cursor = nullptr; checked(mdbx_cursor_open(transaction.handle(), dbi, &cursor));
        MDBX_val key{}, value{};
        auto code = mdbx_cursor_get(cursor, &key, &value, MDBX_FIRST);
        try {
            while(code == MDBX_SUCCESS) {
                result.emplace_back(table, std::string(static_cast<const char*>(key.iov_base), key.iov_len),
                    std::string(static_cast<const char*>(value.iov_base), value.iov_len));
                code = mdbx_cursor_get(cursor, &key, &value, MDBX_NEXT);
            }
        } catch(...) { mdbx_cursor_close(cursor); throw; }
        mdbx_cursor_close(cursor); expect(code == MDBX_NOTFOUND, "snapshot cursor failure");
    }
    transaction.commit(); return result;
}
struct Fixture final {
    std::filesystem::path path;
    std::shared_ptr<am::MdbxStorageContext> context;
    std::unique_ptr<cd::MdbxConversationDurable> store;
    am::InMemoryConversationImportSink oracle;
    std::size_t entries;
    explicit Fixture(std::size_t quota = 4096) : oracle(oracle_options(quota)), entries(quota) {
        static std::uint64_t serial = 0;
        path = std::filesystem::temp_directory_path() / ("agent_memory_state_qualification_" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" +
            std::to_string(++serial) + ".mdbx");
        open(true);
        same_write(store->create_conversation(access(), conversation()), oracle.create_conversation(access(), conversation()));
    }
    ~Fixture() {
        store.reset(); context.reset();
        std::error_code error;
        std::filesystem::remove(path, error); std::filesystem::remove(path.string() + "-lck", error);
    }
    cd::DurableOptions options(bool is_initialize = false) const {
        MDBX_envinfo info{};
        checked(mdbx_env_info_ex(context->connection()->env_handle(), nullptr, &info, sizeof(info)));
        cd::DurableOptions result(context, conversation().allocation_namespace,
            {4, entries, 64, 64U * 1024U * 1024U, entries, 64U * 1024U * 1024U},
            {info.mi_geo.upper, info.mi_geo.grow});
        // These small authored records need fewer than 128 codec objects. Match
        // the oracle profile so complete long History output fits the physical
        // owning-output reserve instead of testing that separate local limit.
        result.descriptor.codec.max_objects = 128;
        result.allow_initialize = is_initialize; return result;
    }
    void open(bool is_initialize) {
        mdbxc::Config config;
        config.pathname = path.string(); config.no_subdir = true; config.relative_to_exe = false;
        config.max_dbs = 96; config.size_upper = 128U * 1024U * 1024U; config.growth_step = 1024U * 1024U;
        config.sync_durable = true; config.writemap_mode = false;
        context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
        store = std::make_unique<cd::MdbxConversationDurable>(options(is_initialize));
    }
    void reopen() { store.reset(); context.reset(); open(false); compare(); }
    void compare(bool use_history = true) const {
        same_current(store->read_current(access(), conversation(), limits()), oracle.history().read_current(access(), conversation(), limits()));
        if(use_history) same_history(store->read_history(access(), conversation(), limits()), oracle.history().read_history(access(), conversation(), limits()));
    }
    am::ConversationWriteResult admit(const am::ConversationSourceObservation& input) {
        const auto expected = oracle.import_observation(access(), input);
        const auto actual = store->import_observation(access(), input);
        same_write(actual, expected); return actual;
    }
    am::ConversationWriteResult correct(const am::EntryRef& current, const std::string& label) {
        auto read = oracle.history().read_exact(access(), current, limits());
        expect(read.status == am::ConversationReadStatus::Complete && read.records.size() == 1, "correction exact lookup");
        auto envelope = read.records.front().envelope;
        envelope.metadata.ref.revision = am::EventRevision{current.revision.value() + 1};
        envelope.metadata.source->adapter_recipe = "correction-" + label;
        auto* payload = std::get_if<am::ConversationPayload>(&envelope.payload);
        if(auto* created = std::get_if<am::ConversationMessageCreated>(payload)) created->content.text = "corrected root " + label;
        else if(auto* edited = std::get_if<am::ConversationEdited>(payload)) edited->replacement.text = "corrected edit " + label;
        const auto actual = store->correct(access(), envelope, current.revision, "qualification");
        same_write(actual, oracle.correct(access(), envelope, current.revision, "qualification"));
        expect(actual.status == am::ConversationWriteStatus::Applied, "representation correction not applied");
        same_write(store->correct(access(), envelope, current.revision, "qualification"),
            oracle.correct(access(), envelope, current.revision, "qualification"));
        return actual;
    }
};

struct Node final { am::EntryRef ref; std::uint64_t root; bool has_content; };
struct Admitted final { am::ConversationSourceObservation input; am::ConversationWriteResult receipt; am::EntryRef latest; };

void randomized_source_histories() {
    for(const std::uint64_t seed : {0x70544U, 0xc0ffeeU, 0x5eed17U}) {
        Fixture fixture;
        std::mt19937_64 random(seed);
        std::vector<Node> nodes;
        std::vector<Admitted> admitted;
        std::vector<am::ConversationReadResult> old_current, old_history;
        for(std::size_t step = 0; step < 192; ++step) {
            try {
                auto input = message("random-" + std::to_string(seed) + "-" + std::to_string(step));
                const auto action = nodes.empty() ? 0U : static_cast<unsigned>(random() % 12);
                std::uint64_t root = 0;
                bool has_content = true;
                if(action >= 2 && action <= 6) {
                    const auto& target = nodes[random() % nodes.size()]; root = target.root;
                    if(action <= 3) input.payload = am::ConversationEdited{target.ref, {"edit " + std::to_string(step), {}}};
                    else if(action == 4) { input.payload = am::ConversationTombstoned{target.ref}; has_content = false; }
                    else {
                        const auto& retained = nodes[random() % nodes.size()];
                        input.payload = am::ConversationRestored{target.ref, retained.ref};
                        has_content = retained.has_content;
                    }
                } else if(action == 7) {
                    auto& original = admitted[random() % admitted.size()];
                    const auto corrected = fixture.correct(original.latest, std::to_string(step));
                    const auto previous = original.latest; original.latest = *corrected.ref;
                    const auto found = std::find_if(nodes.begin(), nodes.end(), [&previous](const Node& node) { return node.ref == previous; });
                    expect(found != nodes.end(), "correction node absent");
                    nodes.push_back({*corrected.ref, found->root, found->has_content});
                    fixture.compare(step % 16 == 0); continue;
                } else if(action == 8 || action == 9) {
                    const auto& original = admitted[random() % admitted.size()]; input = original.input;
                    if(action == 9) input.source.adapter_recipe = "changed-original-witness";
                    const auto before = snapshot(fixture.context);
                    const auto result = fixture.admit(input);
                    expect(result.status == (action == 8 ? am::ConversationWriteStatus::NoChange : am::ConversationWriteStatus::Conflict),
                        "replay/conflict precedence mismatch");
                    if(action == 8) expect(result.ref == original.receipt.ref && result.commit_generation == original.receipt.commit_generation,
                        "replay did not preserve original revision/generation after corrections");
                    expect(snapshot(fixture.context) == before, "replay/conflict mutated physical rows");
                    fixture.compare(false); continue;
                } else if(action == 10) {
                    auto missing = nodes[random() % nodes.size()].ref;
                    missing.revision = am::EventRevision{std::uint64_t{999}};
                    input.payload = am::ConversationEdited{missing, {std::string("missing revision"), {}}};
                } else {
                    auto& payload = std::get<am::ConversationSourceMessage>(input.payload);
                    if(action == 1) {
                        payload.kind = am::ConversationSourceMessageKind::Snapshot;
                        input.source.identity = am::ConversationSourceIdentity::LocalObservation;
                        input.source.event.reset();
                    }
                    if(action == 11) {
                        input.source.identity = am::ConversationSourceIdentity::ObjectRevision;
                        input.source.event.reset(); input.source.provider_revision_marker = std::to_string(step);
                    }
                }
                const auto before = snapshot(fixture.context);
                const auto result = fixture.admit(input);
                if(result.status == am::ConversationWriteStatus::Applied) {
                    if(root == 0) root = result.ref->entry.value();
                    nodes.push_back({*result.ref, root, has_content});
                    admitted.push_back({std::move(input), result, *result.ref});
                } else expect(snapshot(fixture.context) == before, "refused random state admission mutated physical rows");
                fixture.compare(step % 16 == 0);
                if(step % 47 == 0) {
                    old_current.push_back(fixture.oracle.history().read_current(access(), conversation(), limits()));
                    old_history.push_back(fixture.oracle.history().read_history(access(), conversation(), limits()));
                    fixture.reopen();
                    for(std::size_t i = 0; i < old_current.size(); ++i) {
                        same_current(fixture.store->read_current_at(access(), conversation(), limits(), old_current[i].commit_generation), old_current[i]);
                        same_history(fixture.store->read_history_at(access(), conversation(), limits(), old_history[i].commit_generation), old_history[i]);
                    }
                }
            } catch(const std::exception& error) {
                throw std::runtime_error("random seed=" + std::to_string(seed) + " step=" + std::to_string(step) + ": " + error.what());
            }
        }
        fixture.reopen();
    }
}

void long_edit_and_restore_chains() {
    Fixture fixture;
    const auto root_input = message("deep-root");
    const auto root = fixture.admit(root_input);
    auto head = *root.ref;
    for(unsigned i = 0; i < 256; ++i) {
        auto input = message("deep-edit-" + std::to_string(i));
        input.payload = am::ConversationEdited{head, {"edit " + std::to_string(i), {}}};
        const auto result = fixture.admit(input);
        expect(result.status == am::ConversationWriteStatus::Applied, "long edit chain refused"); head = *result.ref;
        if(i % 64 == 0) fixture.compare();
    }
    auto retained = *root.ref;
    am::ConversationSourceObservation last;
    am::ConversationWriteResult last_receipt;
    for(unsigned i = 0; i < 128; ++i) {
        auto deleted = message("deep-delete-" + std::to_string(i)); deleted.payload = am::ConversationTombstoned{head};
        const auto tombstone = fixture.admit(deleted);
        expect(tombstone.status == am::ConversationWriteStatus::Applied, "long tombstone chain refused");
        last = message("deep-restore-" + std::to_string(i)); last.payload = am::ConversationRestored{*tombstone.ref, retained};
        last_receipt = fixture.admit(last);
        expect(last_receipt.status == am::ConversationWriteStatus::Applied, "Restore-to-Restore chain refused");
        head = *last_receipt.ref; retained = head;
        if(i % 32 == 0) fixture.compare();
    }
    fixture.correct(*root.ref, "late-root"); fixture.reopen();
    const auto current = fixture.store->read_current(access(), conversation(), limits());
    expect(current.messages.size() == 1 && current.messages.front().content_ref == root.ref &&
        current.messages.front().content->text == std::get<am::ConversationSourceMessage>(root_input.payload).content.text,
        "deep restored content did not freeze root revision one");
    auto bounded_options = fixture.options(); bounded_options.max_read_rows = 64;
    cd::MdbxConversationDurable bounded(std::move(bounded_options));
    const auto before = snapshot(fixture.context);
    const auto replay = bounded.import_observation(access(), last);
    expect(replay.status == am::ConversationWriteStatus::NoChange && replay.ref == last_receipt.ref &&
        replay.commit_generation == last_receipt.commit_generation, "bounded deep replay resolved ancestry before source lookup");
    auto next = message("deep-bounded-retry"); next.payload = am::ConversationEdited{head, {std::string("next"), {}}};
    const auto refusal = bounded.import_observation(access(), next);
    expect(refusal.status == am::ConversationWriteStatus::ResourceLimit && !refusal.ref && !refusal.commit_generation &&
        snapshot(fixture.context) == before, "deep admission bound was not atomic ResourceLimit");
    const auto retry = fixture.admit(next);
    expect(retry.status == am::ConversationWriteStatus::Applied && retry.ref->entry.value() == head.entry.value() + 1,
        "bounded refusal consumed an Entry ID");
    fixture.compare();
}

void state_replay_at_quota() {
    Fixture fixture(4);
    std::vector<am::ConversationSourceObservation> inputs{message("quota-root")};
    std::vector<am::ConversationWriteResult> receipts{fixture.admit(inputs.back())};
    auto edit = message("quota-edit"); edit.payload = am::ConversationEdited{*receipts.front().ref, {std::string("edited"), {}}};
    inputs.push_back(edit); receipts.push_back(fixture.admit(edit));
    auto deleted = message("quota-delete"); deleted.payload = am::ConversationTombstoned{*receipts.back().ref};
    inputs.push_back(deleted); receipts.push_back(fixture.admit(deleted));
    auto restored = message("quota-restore"); restored.payload = am::ConversationRestored{*receipts.back().ref, *receipts[1].ref};
    inputs.push_back(restored); receipts.push_back(fixture.admit(restored));
    for(std::size_t i = 1; i < receipts.size(); ++i) fixture.correct(*receipts[i].ref, "quota-" + std::to_string(i));
    fixture.reopen();
    const auto before = snapshot(fixture.context);
    for(std::size_t i = 0; i < inputs.size(); ++i) {
        const auto replay = fixture.admit(inputs[i]);
        expect(replay.status == am::ConversationWriteStatus::NoChange && replay.ref == receipts[i].ref &&
            replay.commit_generation == receipts[i].commit_generation, "quota replay lost original admission receipt");
        auto changed = inputs[i]; changed.source.evidence.record_locator += "-changed";
        expect(fixture.admit(changed).status == am::ConversationWriteStatus::Conflict, "quota hid changed source witness conflict");
        if(i != 0) {
            changed = inputs[i];
            const am::EntryRef missing{conversation(), am::EntryId{std::uint64_t{999}}, am::EventRevision{std::uint64_t{999}}};
            if(auto* payload = std::get_if<am::ConversationEdited>(&changed.payload)) payload->affected = missing;
            else if(auto* payload = std::get_if<am::ConversationTombstoned>(&changed.payload)) payload->affected = missing;
            else std::get<am::ConversationRestored>(changed.payload).retained_state = missing;
            expect(fixture.admit(changed).status == am::ConversationWriteStatus::Conflict, "state resolution preceded replay conflict at quota");
        }
    }
    auto next = message("quota-new-state"); next.payload = am::ConversationTombstoned{*receipts.back().ref};
    expect(fixture.admit(next).status == am::ConversationWriteStatus::ResourceLimit && snapshot(fixture.context) == before,
        "quota replay/conflict/refusal changed rows or counters");
    fixture.reopen();
}

void continuation_after_admission_and_correction() {
    Fixture fixture;
    std::vector<am::ConversationWriteResult> roots;
    for(unsigned i = 0; i < 6; ++i) roots.push_back(fixture.admit(message("page-root-" + std::to_string(i))));
    auto state = message("page-state"); state.payload = am::ConversationEdited{*roots.front().ref, {std::string("page edit"), {}}};
    const auto edited = fixture.admit(state);
    const auto old = fixture.oracle.history().read_current(access(), conversation(), limits());
    auto page_limits = limits(); page_limits.max_items = 2;
    auto actual = fixture.store->read_current(access(), conversation(), page_limits);
    auto expected = fixture.oracle.history().read_current(access(), conversation(), page_limits);
    same_current(actual, expected);
    const auto first_token = actual.continuation;
    for(unsigned i = 0; i < 64; ++i) fixture.admit(message("page-later-" + std::to_string(i)));
    fixture.correct(*roots.front().ref, "page-origin"); fixture.correct(*edited.ref, "page-state");
    while(actual.continuation) {
        actual = fixture.store->read_current(access(), conversation(), page_limits, actual.continuation);
        expected = fixture.oracle.history().read_current(access(), conversation(), page_limits, expected.continuation);
        same_current(actual, expected);
        expect(actual.commit_generation == old.commit_generation, "Current continuation frontier drifted");
    }
    same_current(fixture.store->read_current_at(access(), conversation(), limits(), old.commit_generation), old);
    auto changed_access = access(); changed_access.policy_binding = "host-policy-v2";
    expect(fixture.store->read_current(changed_access, conversation(), page_limits, first_token).status ==
        am::ConversationReadStatus::InvalidContinuation, "Current token ignored changed host policy");
    fixture.reopen();
    expect(fixture.store->read_current(access(), conversation(), page_limits, first_token).status ==
        am::ConversationReadStatus::InvalidContinuation, "reopen accepted previous instance Current token");
    same_current(fixture.store->read_current_at(access(), conversation(), limits(), old.commit_generation), old);
}
} // namespace

int main() {
    const char* stage = "randomized source histories";
    try {
        randomized_source_histories();
        stage = "long edit and restore chains";
        long_edit_and_restore_chains();
        stage = "state replay at quota";
        state_replay_at_quota();
        stage = "continuation after admission and correction";
        continuation_after_admission_and_correction();
        std::cout << "PASS source-state randomized oracle, deep chains, quota replay, and frontier qualification\n";
        return 0;
    } catch(const std::exception& error) {
        std::cerr << "conversation durable state qualification (" << stage << "): " << error.what() << '\n'; return 1;
    }
}
