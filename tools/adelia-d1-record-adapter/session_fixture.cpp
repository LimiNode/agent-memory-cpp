#include "session_storage.hpp"
#include "adapter.hpp"

#include <mdbx_containers/common.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace agent_memory::experimental::detail {
struct MdbxRecordTestAccess {
    using Stage = MdbxDurableRecordStore::WriteStage;
    static void set_checkpoint(MdbxDurableRecordStore& store, void (*fn)(Stage)) {
        store.set_write_checkpoint_for_test(fn);
    }
};
}

namespace {

namespace am = agent_memory;
namespace ex = am::experimental;
namespace d1 = adelia::durable;
namespace wf = adelia::workflow;
namespace session = adelia::integration;

const am::ScopeId scope{"r2-session"};
const am::RecordStoreIdentity identity{
    {"fixture", "local", "tests", "bounded-session", std::nullopt, {std::uint64_t{1}}}, {1}};
const d1::DurableStreamId runtime_stream{"adelia.fixed-session.runtime"};
const d1::DurableStreamId workflow_stream{"adelia.fixed-session.workflow"};
const wf::LogicalWorkId work{"pure-work"};

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename T>
T value(adelia::Result<T> result) {
    if (!result) throw std::runtime_error(result.error().message);
    return result.take_value();
}

class PureBehavior final : public adelia::INodeBehavior {
public:
    explicit PureBehavior(unsigned& calls) : m_calls(calls) {}
    adelia::Result<adelia::NodeTransitionOutput> transition(const adelia::NodeTransitionInput& input) const override {
        ++m_calls;
        adelia::NodeTransitionOutput result;
        result.next_state = input.delivered_messages.at(0).payload;
        return adelia::Result<adelia::NodeTransitionOutput>::success(std::move(result));
    }
private:
    unsigned& m_calls;
};

adelia::ValidatedSystemDefinition graph() {
    adelia::SystemDefinition definition;
    definition.schemas = {{adelia::SchemaId{"text"}, 1}};
    definition.nodes = {{adelia::NodeId{"pure"}, "fixture.pure", {}, adelia::SchemaId{"text"}, 1}};
    definition.ports = {{adelia::PortId{"input"}, adelia::NodeId{"pure"}, adelia::PortDirection::input,
        adelia::SchemaId{"text"}, 1, false, false, false, false, true}};
    return value(adelia::GraphValidator{}.validate_definition(std::move(definition)));
}

wf::ExecutionPlanRevision plan() {
    const wf::WorkflowNodeId step{"step"};
    wf::WorkflowDefinitionDraft definition;
    definition.ref = {wf::WorkflowDefinitionId{"fixture-workflow"}, 1};
    definition.schemas = {{adelia::SchemaId{"text"}, 1}};
    definition.nodes = {{step, "fixture.pure", adelia::SchemaId{"text"}, 1}};
    definition.entry_nodes = definition.terminal_nodes = definition.required_nodes = {step};
    auto validated = wf::WorkflowIrValidator{}.validate_definition(definition);
    require(static_cast<bool>(validated), "session workflow definition refused");
    wf::ExecutionPlanDraft draft;
    draft.ref = {wf::WorkflowRunId{"fixture-run"}, wf::ExecutionPlanId{"fixture-plan"}, 0};
    draft.definition_ref = validated.value->ref();
    draft.basis_frontier_ref = {draft.ref.run_id, draft.ref, 0};
    draft.work = {{work, step, true}};
    draft.entry_work = draft.terminal_work = {work};
    auto result = wf::WorkflowIrValidator{}.validate_plan(std::move(draft), *validated.value);
    require(static_cast<bool>(result), "session workflow plan refused");
    return std::move(*result.value);
}

session::SessionConfiguration configuration() {
    session::SessionConfiguration config;
    config.session_id = "fixture-exclusive-session";
    config.runtime_instance = adelia::RuntimeInstanceId{"fixture-runtime"};
    config.behavior_profile = "fixture.pure/v1";
    config.nodes = {{adelia::NodeId{"pure"}, adelia::TypedPayload::from_string(adelia::SchemaId{"text"}, "initial", 1), 8, {}}};
    config.transition_budget.max_messages = 1;
    config.max_records = 8;
    return config;
}

session::BoundedWorkflowSession::BehaviorFactory factory(unsigned& calls) {
    return [&calls](const adelia::NodeDescriptor&) {
        return adelia::Result<adelia::NodeBehaviorPtr>::success(std::make_unique<PureBehavior>(calls));
    };
}

std::unique_ptr<ex::MdbxDurableRecordStore> open_store(const std::filesystem::path& directory, bool create) {
    mdbxc::Config config;
    config.pathname = (directory / "session.mdbx").string();
    config.relative_to_exe = false;
    config.no_subdir = true;
    config.page_size = 4096;
    config.max_dbs = 19;
    ex::MdbxDurableRecordOptions options;
    options.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    options.table_prefix = "session";
    options.identity = identity;
    options.limits.scope = scope;
    using Mode = ex::RecordProfileOpenMode;
    return std::make_unique<ex::MdbxDurableRecordStore>(options, create ? Mode::CreateOnly : Mode::ExistingOnly);
}

auto open_session(std::unique_ptr<ex::MdbxDurableRecordStore> store, unsigned& calls) {
    return session::BoundedWorkflowSession::open_with_storage(
        adelia_d1_record_adapter::make_session_storage(std::move(store), scope, identity),
        graph(), plan(), configuration(), factory(calls));
}

void begin(session::BoundedWorkflowSession& owner) {
    const auto result = owner.begin_work(value(owner.observe_preconditions()), work,
        wf::CoordinatorWorkAttemptId{"pure-attempt"}, {adelia::NodeId{"pure"}, adelia::PortId{"input"},
        adelia::TypedPayload::from_string(adelia::SchemaId{"text"}, std::string{"a\0\xff", 3}, 1)});
    require(result.coordinator.disposition == wf::CoordinatorOperationDisposition::Committed,
        "session Begin did not publish");
}

void complete(session::BoundedWorkflowSession& owner) {
    const auto state = value(owner.inspect_work(work));
    require(state && state->current_attempt, "missing recovered attempt");
    require(owner.continue_work(value(owner.observe_preconditions()), *state->current_attempt).coordinator.disposition ==
        wf::CoordinatorOperationDisposition::Committed, "session Continue did not publish");
}

void check_recovered_bytes(ex::MdbxDurableRecordStore& store, const std::filesystem::path& directory) {
    unsigned calls = 0;
    const auto path = directory / "reference.d1";
    {
        auto baseline = value(session::BoundedWorkflowSession::open(path, graph(), plan(), configuration(), factory(calls)));
        begin(*baseline);
        complete(*baseline);
    }
    require(calls == 1, "reference did not run exactly one behavior");
    d1::LocalFileDurableStore baseline{path};
    const auto native = value(baseline.recover());
    const auto r2 = store.recover_journal({identity, {{scope, runtime_stream.value()}, {scope, workflow_stream.value()}}});
    require(native.status == d1::RecoveryStatus::Complete && r2.status == am::RecordRecoveryStatus::Complete &&
        r2.evidence && r2.evidence->committed_batches == native.committed_batches &&
        r2.evidence->committed_records == native.committed_records && native.committed_batches == 3 &&
        native.committed_records == 5, "recovered populations differ");
    adelia_d1_record_adapter::Adapter adapter(store, scope, identity);
    for (const auto& head : r2.evidence->stream_heads) {
        for (std::uint64_t sequence = 1; sequence < head.next_sequence; ++sequence) {
            const d1::ReadRequest request{d1::DurableStreamId{head.stream.name}, sequence};
            const auto one = value(adapter.read(request));
            const auto two = value(baseline.read(request));
            require(one.record && two.record && one.batch_membership && two.batch_membership &&
                one.record->canonical_payload == two.record->canonical_payload &&
                one.record->qualified_content_digest.value_hex == two.record->qualified_content_digest.value_hex &&
                one.batch_membership->batch_id == two.batch_membership->batch_id &&
                one.batch_membership->record_index == two.batch_membership->record_index &&
                one.batch_membership->record_count == two.batch_membership->record_count,
                "session owner bytes or original batch membership differ from LocalFile");
        }
    }
}

} // namespace

int main(int argc, char** argv) try {
    require(argc == 3, "usage: adelia_verified_session_test MODE FIXTURE_ROOT");
    const std::string_view mode = argv[1];
    const std::filesystem::path directory = argv[2];
    std::ifstream marker(directory / "session-fixture.marker");
    std::string tag;
    require(static_cast<bool>(std::getline(marker, tag)) && tag == "agent-memory verified session fixture",
        "fixture-owned directory is required");
    unsigned calls = 0;
    if (mode == "foreign") {
        auto store = open_store(directory, false);
        am::ByteBuffer bytes{0x00, 0xff};
        const auto digest = am::digest_record_payload({"foreign", 1}, {bytes.data(), bytes.size()});
        const am::RecordStreamId extra{scope, "foreign-owner"};
        require(store->append_batch({{scope, "foreign-batch"}, {{extra, 1, {}}}, {{{extra, 1}, digest, bytes, {}}}}) ==
            am::RecordMutationStatus::Committed, "could not populate foreign stream");
        require(!open_session(std::move(store), calls) && !calls, "foreign owner population was filtered away");
        return 0;
    }
    auto store = open_store(directory, mode == "begin");
    if (mode == "compare") {
        check_recovered_bytes(*store, directory);
        return 0;
    }
    auto* test_store = store.get();
    auto owner = value(open_session(std::move(store), calls));
    require(!calls, "session open invoked a behavior");
    if (mode == "begin") {
        begin(*owner);
        return 0;
    }
    using Access = ex::detail::MdbxRecordTestAccess;
    using Stage = Access::Stage;
    if (mode == "before") Access::set_checkpoint(*test_store, [](Stage stage) {
        if (stage == Stage::BeforeCommit) std::_Exit(77);
    });
    if (mode == "after") Access::set_checkpoint(*test_store, [](Stage stage) {
        if (stage == Stage::AfterCommit) std::_Exit(77);
    });
    const auto state = value(owner->inspect_work(work));
    require(state.has_value(), "reopen lost the work state");
    if (mode == "completed") {
        require(state->disposition == wf::LocalWorkDisposition::CommittedCompleted && !calls,
            "committed completion was reexecuted or not recovered");
        require(value(owner->inspect_node(adelia::NodeId{"pure"})).state.state.as_string() == std::string{"a\0\xff", 3},
            "recovered runtime bytes differ");
        return 0;
    }
    require(mode == "resume" || mode == "before" || mode == "after", "unknown fixture mode");
    require(state->disposition == wf::LocalWorkDisposition::InFlight && !calls, "uncommitted cut became visible");
    complete(*owner);
    require(mode == "resume" && calls == 1, "explicit pure attempt did not resume once");
    return 0;
} catch (const std::exception& error) {
    std::cerr << "verified ADELIA session fixture: " << error.what() << '\n';
    return 1;
}
