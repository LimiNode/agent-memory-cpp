// Public C++17 host example. See guides/managed-session.md for evidence and trust boundaries.
#include <agent_memory/infrastructure/mdbx/MdbxConversationImportSink.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <mdbx_containers/common.hpp>

#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <process.h>
#endif

namespace {
namespace am = agent_memory;
namespace ex = am::experimental;
using Journal = ex::MdbxDurableRecordStore;
using Sink = am::IConversationImportSink;
using U64 = std::uint64_t;
const am::ConversationRef group{"workspace", am::ConversationId{U64{1}}};
const am::ConversationRef personal{"workspace", am::ConversationId{U64{2}}};
const am::ConversationStoreAccess team{am::ScopeId{"project"}, "shared-v1"};
const am::ConversationStoreAccess worker{am::ScopeId{"worker"}, "private-v1"};
const am::RecordStreamId session{team.scope, "task-1"};
const am::RecordPayloadProfile schema{"session-fixture", 1};
const am::ByteBuffer token{0, 17, 255};
const am::ArtifactBindingId requested{"test-request-all"};
const am::ArtifactBindingId effective{"test-allowed-sdk-only"};
const am::ArtifactBindingId response{"test-report-pass"};
const am::EntryRef original{group, am::EntryId{U64{1}}, am::EventRevision{U64{1}}};
const am::EntryRef corrected{group, am::EntryId{U64{1}}, am::EventRevision{U64{2}}};
const am::EntryRef call{group, am::EntryId{U64{2}}, am::EventRevision{U64{1}}};
const am::EntryRef answer{group, am::EntryId{U64{3}}, am::EventRevision{U64{1}}};

struct Refusal { const char* status; };

// MinGW targeting MSVCRT cannot always link the UCRT std::_Exit wrapper.
[[noreturn]] void exit_without_unwind(int code) {
#ifdef _WIN32
    ::_exit(code);
#else
    std::_Exit(code);
#endif
}

void require(bool ok, const char* reason = "Unavailable") {
    if(!ok) {
        throw Refusal{reason};
    }
}

am::ConversationSourceObservation observation(const std::string& id, am::ConversationSourcePayload payload,
                                             am::ConversationLlmRole role, bool is_private = false) {
    am::ConversationSourceObservation item;
    item.conversation = is_private ? personal : group;
    item.scope = is_private ? worker.scope : team.scope;
    item.source.identity = am::ConversationSourceIdentity::ExternalEvent;
    item.source.event = am::ExternalObjectRef{"fixture", "local", "project", "event", std::nullopt, {id}};
    item.source.revision = am::SourceRevisionId{"session-export-v1"};
    item.source.adapter_recipe = "development-session-v1";
    item.source.evidence = {am::ArtifactBindingId{"retained-fixture"}, "events/" + id};
    item.producer = "session-simulator";
    item.llm_role = role;
    item.payload = std::move(payload);
    return item;
}

am::ConversationStoredRevision exact(const Sink& sink, const am::EntryRef& ref) {
    const auto read = sink.history().read_exact(team, ref);
    require(read.status == am::ConversationReadStatus::Complete && read.records.size() == 1 &&
            read.records[0].envelope.metadata.ref == ref);
    return read.records.front();
}

am::ConversationMessageView current(const Sink& sink, const am::ConversationStoreAccess& access,
                                    const am::ConversationRef& chat, bool tight = false) {
    am::ConversationReadLimits limits;
    if(tight) {
        limits.max_visited_records = 1;
    }
    const auto read = sink.history().read_current(access, chat, limits);
    require(read.status != am::ConversationReadStatus::BudgetExhausted, "BudgetExhausted");
    require(read.status == am::ConversationReadStatus::Complete && read.messages.size() == 1);
    const auto& item = read.messages.front();
    require(item.status == am::ConversationMessageState::Live && item.content && item.content->text &&
            item.content_ref);
    return item;
}

am::ConversationSourceObservation request() {
    return observation("request", am::ConversationSourceToolCall{token, "test", requested, effective},
                       am::ConversationLlmRole::Assistant);
}

void prepare(Sink& sink) {
    using Status = am::ConversationWriteStatus;
    require(sink.create_conversation(team, group).status == Status::Applied &&
            sink.create_conversation(worker, personal).status == Status::Applied);
    const auto message = observation("task", am::ConversationSourceMessage{
        am::ConversationSourceMessageKind::Created, {std::string{"Test the entire project"}, {}}},
        am::ConversationLlmRole::User);
    require(sink.import_observation(team, message).ref == original);
    const auto note = observation("private", am::ConversationSourceMessage{
        am::ConversationSourceMessageKind::Created, {std::string{"Private scratch note"}, {}}},
        am::ConversationLlmRole::User, true);
    require(sink.import_observation(worker, note).status == Status::Applied);
    auto correction = exact(sink, original).envelope;
    correction.metadata.ref = corrected;
    correction.metadata.source->adapter_recipe = "development-session-v2";
    correction.payload = am::ConversationPayload{
        am::ConversationMessageCreated{{std::string{"Test the installed SDK"}, {}}}};
    require(sink.correct(team, correction, original.revision, "scope-correction").status == Status::Applied);
    require(sink.import_observation(team, message).status == Status::NoChange);
    require(sink.import_observation(team, request()).ref == call);
}

// The fixture has one session, one allowed invocation and exactly one attempt.
// The source archive owns request and effective parameter artifacts separately.
std::string evidence(U64 stage, const std::string& incarnation) {
    std::string proof = incarnation + " task-1 workspace/1 message=1@2 call=2@1 request=" +
                        requested.value() + " effective=" + effective.value();
    if(stage >= 2) proof += " attempt=1";
    if(stage >= 3) proof += " result=3@1";
    if(stage >= 4) proof += " observation=simulator/1 outcome=passed";
    return proof;
}

am::RecordStreamHead inspect(Journal& journal, const am::RecordStoreIdentity& identity,
                             const std::string& incarnation) {
    const auto value = journal.head(session);
    require(value.status == am::RecordReadStatus::Found && value.head && value.head->next_sequence <= 5);
    for(U64 index = 1; index < value.head->next_sequence; ++index) {
        const auto row = journal.read_qualified({identity, {session, index}});
        require(row.status == am::RecordReadStatus::Found && row.record &&
                row.record->envelope.content_digest.profile == schema);
        const auto& bytes = row.record->envelope.canonical_payload;
        require(std::string(bytes.begin(), bytes.end()) == evidence(index, incarnation));
    }
    return *value.head;
}

void checkpoint(Journal& journal, const am::RecordStreamHead& at, U64 stage, const std::string& incarnation) {
    require(at.next_sequence == stage, "Conflict");
    const auto value = evidence(stage, incarnation);
    const am::ByteBuffer bytes(value.begin(), value.end());
    const auto digest = am::digest_record_payload(schema, {bytes.data(), bytes.size()});
    const auto status = journal.append_batch({{team.scope, "checkpoint-" + std::to_string(stage)}, {at},
        {{{session, stage}, digest, bytes, at.last_digest}}});
    require(status != am::RecordMutationStatus::Conflict, "Conflict");
    require(status == am::RecordMutationStatus::Committed, "Unknown");
}

void validate(const Sink& sink, U64 stage) {
    const auto source = exact(sink, corrected);
    require(source.correction && source.correction->previous_revision == original.revision &&
            source.correction->reason_code == "scope-correction");
    const auto caller = exact(sink, call);
    const auto* tool = std::get_if<am::ConversationToolCallObserved>(&caller.envelope.payload);
    require(tool && tool->call_id == token && tool->request == requested && tool->tool_name == "test");
    if(stage >= 3) {
        const auto result = exact(sink, answer);
        const auto* report = std::get_if<am::ConversationToolResultObserved>(&result.envelope.payload);
        require(report && report->outcome == am::ConversationToolOutcome::Succeeded &&
                report->call_id == token && report->result == response &&
                std::holds_alternative<am::EntryRef>(report->call) && std::get<am::EntryRef>(report->call) == call);
    }
}

std::string resume(const Sink& sink, const std::string& actor, U64 stage, bool tight) {
    const auto live = current(sink, team, group, tight);
    require(live.content_ref->entry == corrected.entry);
    std::string result = *live.content->text + "@" + std::to_string(live.content_ref->revision.value());
    if(actor == "worker") {
        const auto note = current(sink, worker, personal);
        result += " | " + *note.content->text;
    }
    const bool stale = *live.content_ref != corrected;
    result += " | attempt=" + std::string(stage >= 2 ? "1" : "none");
    result += stage >= 3 ? " report=Succeeded" : " report=none";
    if(stale) {
        result += stage == 4 ? " effect=Unknown prior-effect=Confirmed@2" : " effect=Unknown";
    } else {
        result += stage == 4 ? " effect=Confirmed" : " effect=Unknown";
    }
    return result + (stale ? " next=Reconcile" : stage == 4 ? " next=Review" : " next=Wait");
}

std::string transition(Sink& sink, Journal& journal, const am::RecordStoreIdentity& identity,
                       const std::string& incarnation, const std::string& actor, const std::string& command) {
    const auto at = inspect(journal, identity, incarnation);
    const auto stage = at.next_sequence - 1;
    if(command == "init") {
        require(!stage, "Conflict");
        prepare(sink);
        validate(sink, 1);
        checkpoint(journal, at, 1, incarnation);
        return "Requested";
    }
    require(stage > 0, "Unknown");
    validate(sink, stage);
    if(command == "resume" || command == "limited") {
        return resume(sink, actor, stage, command == "limited");
    }
    if(command == "private") {
        return *current(sink, worker, personal).content->text;
    }
    if(command == "history") {
        const auto previous = exact(sink, original);
        const auto& payload = std::get<am::ConversationPayload>(previous.envelope.payload);
        return *std::get<am::ConversationMessageCreated>(payload).content.text + "@1 -> scope-correction@2";
    }
    require(current(sink, team, group).content_ref == corrected, "StaleTask");

    if(command == "attempt" || command == "attempt-exit") {
        require(stage == 1, "Conflict");
        const auto replay = sink.import_observation(team, request());
        require(replay.status == am::ConversationWriteStatus::NoChange && replay.ref == call);
        checkpoint(journal, at, 2, incarnation);
        if(command == "attempt-exit") {
            exit_without_unwind(41);
        }
        return "Attempted";
    }
    if(command == "report" || command == "report-exit") {
        require(stage == 2, "Conflict");
        const auto report = observation("report", am::ConversationSourceToolResult{call, token,
            am::ConversationSourceResultOrigin::Reported, am::ConversationToolOutcome::Succeeded,
            response, false, std::int64_t{0}}, am::ConversationLlmRole::Tool);
        const auto imported = sink.import_observation(team, report);
        const bool replay = imported.status == am::ConversationWriteStatus::NoChange;
        require(imported.ref == answer && (replay || imported.status == am::ConversationWriteStatus::Applied));
        if(command == "report-exit") {
            exit_without_unwind(42);
        }
        validate(sink, 3);
        checkpoint(journal, at, 3, incarnation);
        return replay ? "RecoveredReport" : "Reported";
    }
    if(command == "verify") {
        require(stage == 3, "Conflict");
#ifdef _WIN32
        // Text mode interprets SUB as EOF, which can hide trailing observations.
        require(_setmode(_fileno(stdin), _O_BINARY) != -1, "Unknown");
#endif
        // Bound input even if the second service returns an oversized record.
        const auto expected = evidence(4, incarnation);
        std::string proof(expected.size(), '\0');
        require(std::cin.read(proof.data(), static_cast<std::streamsize>(proof.size())) &&
                proof == expected, "Unknown");
        const auto end = std::cin.get();
        require((end == '\n' || (end == '\r' && std::cin.get() == '\n')) &&
                std::cin.peek() == std::char_traits<char>::eof() &&
                std::cin.eof() && !std::cin.bad(), "Unknown");
        checkpoint(journal, at, 4, incarnation);
        return "Confirmed";
    }
    if(command == "revise") {
        auto update = exact(sink, corrected).envelope;
        update.metadata.ref.revision = am::EventRevision{U64{3}};
        update.metadata.source->adapter_recipe = "development-session-v3";
        update.payload = am::ConversationPayload{
            am::ConversationMessageCreated{{std::string{"Test the relocated SDK"}, {}}}};
        require(sink.correct(team, update, corrected.revision, "new-target").status ==
                am::ConversationWriteStatus::Applied);
        return "Revised";
    }
    return "Invalid";
}

bool authorized(std::string_view actor, std::string_view command) {
    if(command == "resume" || command == "limited") {
        return actor == "worker" || actor == "reviewer";
    }
    if(command == "private") return actor == "worker";
    if(command == "verify") return actor == "observer";
    return actor == "host" && (command == "init" || command == "history" ||
        command == "attempt" || command == "attempt-exit" || command == "report" ||
        command == "report-exit" || command == "revise");
}

std::string run(int argc, char** argv) {
    require(argc == 5, "Invalid");
    const std::string path = argv[1], incarnation = argv[2], actor = argv[3], command = argv[4];
    const bool create = command == "init";
    require(authorized(actor, command), "Denied");
    require(incarnation.size() == 32 && incarnation.find_first_not_of("0123456789abcdef") == std::string::npos,
            "Invalid");
    require(create ? !std::filesystem::exists(path) : std::filesystem::is_regular_file(path));
    constexpr U64 upper = 64U * 1024U * 1024U;
    constexpr U64 growth = 1024U * 1024U;
    mdbxc::Config config;
    config.pathname = path;
    config.no_subdir = true;
    config.relative_to_exe = false;
    config.size_upper = upper;
    config.growth_step = growth;
    config.page_size = 4096;
    config.max_dbs = 64;
    ex::MdbxDurableRecordOptions options;
    options.table_prefix = "session";
    options.identity.logical_store = {"session", "local", "project", "checkpoints", std::nullopt, {U64{1}}};
    for(std::size_t i = 0; i < options.identity.incarnation.size(); ++i) {
        const auto* begin = incarnation.data() + i * 2;
        const auto parsed = std::from_chars(begin, begin + 2, options.identity.incarnation[i], 16);
        require(parsed.ec == std::errc{} && parsed.ptr == begin + 2, "Invalid");
    }
    options.limits.scope = team.scope;
    options.companion_peak_dbis = 3;
    options.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    Journal journal(options, create ? ex::RecordProfileOpenMode::CreateOnly : ex::RecordProfileOpenMode::ExistingOnly);
    am::ConversationDurableProfileOptions chat{"workspace", {2, 32, 8, 1024U * 1024U, 32, 1024U * 1024U},
                                              upper, growth};
    chat.other_profile_peak_dbis = 3;
    auto sink = create ? am::create_mdbx_conversation_import_sink(options.context, chat) :
                         am::open_mdbx_conversation_import_sink(options.context, chat);
    return transition(*sink, journal, options.identity, incarnation, actor, command);
}
} // namespace

int main(int argc, char** argv) try {
    std::cout << run(argc, argv) << '\n';
    return 0;
} catch(const Refusal& failure) {
    std::cout << failure.status << '\n';
    return 0;
} catch(const ex::RecordProfileError&) {
    std::cout << "Unavailable\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr << "session: " << error.what() << '\n';
    return 2;
}
