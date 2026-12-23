#include "adapter.hpp"

#include <adelia/durable/file_store.hpp>
#include <adelia/workflow/checkpoint_codec.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <mdbx_containers/common.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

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
using adelia_d1_record_adapter::Adapter;
using adelia_d1_record_adapter::Reconciliation;
using Mode = ex::RecordProfileOpenMode;

const am::ScopeId scope{"r3-b"};
const am::RecordStoreIdentity identity{
    {"fixture", "local", "tests", "r3-b", std::nullopt, {std::uint64_t{1}}}, {1}};
const d1::DurableStreamId authority{"authority"}, workflow{"workflow"};
const d1::DurableStreamId attempt{std::string{"attempt\0\x80", 9}};
const adelia::CanonicalDigestProfile opaque{std::string{"opaque\0\xff", 8}, 25, "sha-256", 1};
const adelia::CanonicalDigestProfile checkpoint_profile{"fixture.workflow.fixed-plan", 1, "sha-256", 1};

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename T>
T value(adelia::Result<T> result, const char* message) {
    if (!result) throw std::runtime_error(std::string(message) + ": " + result.error().message);
    return result.take_value();
}

struct Publication final : wf::CoordinatorPublicationBoundary {
    wf::CoordinatorPublicationResult publish(const wf::CoordinatorTransitionRecord&) override {
        return {wf::CoordinatorPublicationDisposition::Committed, {}};
    }
};

wf::ExecutionPlanRevision plan() {
    wf::WorkflowDefinitionDraft definition;
    definition.ref = {wf::WorkflowDefinitionId{"fixture-definition"}, 1};
    definition.schemas = {{adelia::SchemaId{"text"}, 1}};
    const wf::WorkflowNodeId owner{"step"};
    definition.nodes = {{owner, "step", adelia::SchemaId{"text"}, 1}};
    definition.entry_nodes = definition.terminal_nodes = definition.required_nodes = {owner};
    const auto validated = wf::WorkflowIrValidator{}.validate_definition(definition);
    require(static_cast<bool>(validated), "upstream workflow definition rejected");
    wf::ExecutionPlanDraft draft;
    draft.ref = {wf::WorkflowRunId{"fixture-run"}, wf::ExecutionPlanId{"fixture-plan"}, 0};
    draft.definition_ref = validated.value->ref();
    draft.basis_frontier_ref = {draft.ref.run_id, draft.ref, 0};
    const wf::LogicalWorkId work{"step-work"};
    draft.work = {{work, owner, true}};
    draft.entry_work = draft.terminal_work = {work};
    auto validated_plan = wf::WorkflowIrValidator{}.validate_plan(std::move(draft), *validated.value);
    require(static_cast<bool>(validated_plan), "upstream workflow plan rejected");
    return std::move(*validated_plan.value);
}

d1::DurableRecordEnvelope record(const d1::DurableStreamId& stream, adelia::Sequence sequence,
                                 const adelia::CanonicalDigestProfile& profile, std::string bytes,
                                 std::optional<adelia::QualifiedDigest> previous = {}) {
    auto digest = value(adelia::digest_canonical_bytes(profile, bytes), "D1 digest");
    return {stream, sequence, profile, std::move(digest), std::move(bytes), std::move(previous)};
}

d1::DurableBatch seed() {
    return {d1::DurableBatchId{"authority-seed"}, {{authority, 1, {}}},
        {record(authority, 1, opaque, "observed epoch 1")}};
}

d1::DurableBatch transition() {
    Publication publication;
    const auto initial_plan = plan();
    wf::LocalWorkflowCoordinator coordinator(initial_plan, publication);
    const auto work = wf::LogicalWorkId{"step-work"};
    require(coordinator.begin_work(coordinator.observe_preconditions(), work, wf::CoordinatorWorkAttemptId{"attempt-1"})
        .disposition == wf::CoordinatorOperationDisposition::Committed, "upstream coordinator begin");
    const auto in_flight = value(coordinator.checkpoint_fixed_plan(), "in-flight checkpoint");
    const auto first = record(workflow, 1, checkpoint_profile,
        value(wf::encode_fixed_plan_checkpoint(initial_plan, in_flight), "canonical in-flight workflow"));
    const auto owner_attempt = coordinator.current_attempt(work);
    require(owner_attempt && coordinator.resolve_work(coordinator.observe_preconditions(), *owner_attempt,
        wf::LocalWorkResolution::CommittedCompleted).disposition == wf::CoordinatorOperationDisposition::Committed,
        "upstream coordinator resolution");
    const auto completed = value(coordinator.checkpoint_fixed_plan(), "completed checkpoint");
    return {d1::DurableBatchId{std::string{"transition\0\xff", 12}},
        {{workflow, 1, {}}, {attempt, 1, {}}, {authority, 2, seed().appends.front().qualified_content_digest}},
        {first, record(attempt, 1, opaque, std::string{"\0\x80\xff", 3}),
         record(workflow, 2, checkpoint_profile,
             value(wf::encode_fixed_plan_checkpoint(initial_plan, completed), "canonical completed workflow"),
             first.qualified_content_digest)}};
}

d1::DurableBatch reconciliation_boundary(unsigned guard_count, std::string batch_name) {
    require(guard_count != 0, "boundary proposal needs one written stream");
    const d1::DurableStreamId written{"boundary-written-" + std::to_string(guard_count)};
    std::vector<d1::ExpectedStreamHead> guards;
    guards.reserve(guard_count);
    guards.push_back({written, 1, {}});
    for (unsigned index = 1; index < guard_count; ++index)
        guards.push_back({d1::DurableStreamId{"boundary-guard-" + std::to_string(index)}, 1, {}});
    return {d1::DurableBatchId{std::move(batch_name)}, std::move(guards),
        {record(written, 1, opaque, "boundary")}};
}

ex::MdbxDurableRecordOptions options(const std::filesystem::path& directory) {
    mdbxc::Config config;
    config.pathname = (directory / "r3b.mdbx").string();
    config.relative_to_exe = false;
    config.no_subdir = true;
    config.page_size = 4096;
    config.max_dbs = 19;
    ex::MdbxDurableRecordOptions result;
    result.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    result.table_prefix = "r3b";
    result.identity = identity;
    result.limits.scope = scope;
    return result;
}

bool same_digest(const std::optional<adelia::QualifiedDigest>& a, const std::optional<adelia::QualifiedDigest>& b) {
    if (!a || !b) return a.has_value() == b.has_value();
    return a->value_hex == b->value_hex && a->profile.canonical_profile_id == b->profile.canonical_profile_id &&
        a->profile.canonical_profile_revision == b->profile.canonical_profile_revision &&
        a->profile.algorithm_id == b->profile.algorithm_id && a->profile.algorithm_revision == b->profile.algorithm_revision;
}

am::RecordReadLimits measured_reconciliation(ex::MdbxDurableRecordStore& store,
    const d1::DurableBatch& proposal) {
    am::RecordReadLimits total{0, 0, 0, 0};
    const auto charge = [&](const auto& result) {
        require(result.status == am::RecordReadStatus::Found && result.usage,
            "complete fixture must report backend read charges");
        total.max_items += result.usage->output_items;
        total.max_output_bytes += result.usage->output_bytes;
        total.max_work_items += result.usage->work_items;
        total.max_work_bytes += result.usage->work_bytes;
    };
    const auto captured = store.capture_frontier();
    charge(captured);
    require(captured.frontier.has_value(), "measured frontier missing");
    const auto found = store.lookup_commit({scope, proposal.batch_id.value()}, {}, &*captured.frontier);
    charge(found);
    require(found.commit.has_value(), "measured receipt missing");
    for (const auto& ref : found.commit->ordered_records)
        charge(store.read_qualified({identity, ref}, {}, &*captured.frontier));
    return total;
}

void check_reconciliation_boundaries(ex::MdbxDurableRecordStore& store, const d1::DurableBatch& proposal) {
    const auto exact = measured_reconciliation(store, proposal);
    require(Adapter(store, scope, identity, exact).reconcile(proposal) == Reconciliation::OriginalCommitted,
        "exact aggregate reconciliation allowance refused the original proposal");
    for (const auto dimension : {&am::RecordReadLimits::max_items, &am::RecordReadLimits::max_output_bytes,
             &am::RecordReadLimits::max_work_items, &am::RecordReadLimits::max_work_bytes}) {
        auto short_limit = exact;
        require(short_limit.*dimension != 0, "fixture did not charge a budget dimension");
        --(short_limit.*dimension);
        require(Adapter(store, scope, identity, short_limit).reconcile(proposal) == Reconciliation::BudgetExhausted,
            "minus-one aggregate allowance authenticated the original proposal");
    }
    auto other = proposal;
    other.appends.front() = record(other.appends.front().stream_id, other.appends.front().stream_sequence,
        other.appends.front().canonical_profile, "different", other.appends.front().storage_predecessor);
    require(Adapter(store, scope, identity, exact).reconcile(other) == Reconciliation::DifferentProposal,
        "different exact bytes were mistaken for original publication");
}

void check_byte_admission(const std::filesystem::path& directory) {
    std::filesystem::create_directory(directory);
    const auto proposal = reconciliation_boundary(1, "byte-gap");
    {
        ex::MdbxDurableRecordStore store(options(directory), Mode::CreateOnly);
        for (const auto bytes : {std::size_t{8}, std::size_t{184}, std::size_t{385}}) {
            am::RecordReadLimits limits;
            limits.max_output_bytes = bytes;
            Adapter bounded(store, scope, identity, limits);
            const auto refused = bounded.append(proposal);
            require(!refused && refused.error().code == adelia::FailureCode::budget_exceeded &&
                !bounded.requires_reconciliation() &&
                store.lookup_commit({scope, "byte-gap"}).status == am::RecordReadStatus::NotFound &&
                value(Adapter(store, scope, identity).head(proposal.appends.front().stream_id), "empty head").next_sequence == 1,
                "known impossible complete evidence allowance published a batch");
        }
        am::RecordReadLimits fit;
        fit.max_output_bytes = 386;
        require(value(Adapter(store, scope, identity, fit).append(proposal), "exact byte admission").status ==
            d1::MutationStatus::Committed, "exact complete-evidence byte allowance refused");
        const auto costs = measured_reconciliation(store, proposal);
        require(costs.max_output_bytes == 386 && costs.max_work_items == 15 && costs.max_work_bytes == 1819,
            "independent one-member charge oracle changed");
        am::RecordReadLimits old_caps;
        old_caps.max_output_bytes = 194;
        old_caps.max_work_items = 7;
        old_caps.max_work_bytes = 846;
        require(Adapter(store, scope, identity, old_caps).reconcile(proposal) == Reconciliation::BudgetExhausted,
            "historical per-call allowances still authenticate aggregate work");
        check_reconciliation_boundaries(store, proposal);
    }
    ex::MdbxDurableRecordStore reopened(options(directory), Mode::ExistingOnly);
    check_reconciliation_boundaries(reopened, proposal);
    const auto receipt = reopened.lookup_commit({scope, "byte-gap"});
    require(receipt.commit && receipt.commit->publication_ordinal == 1, "budget checks silently retried append");
    auto absent = reconciliation_boundary(2, "unpublished-budget-control");
    require(Adapter(reopened, scope, identity).reconcile(absent) == Reconciliation::OriginalAbsent,
        "bounded verified absence did not remain distinguishable");
    am::RecordReadLimits absence_cost{0, 0, 0, 0};
    const auto charge_absence = [&](const auto& observed) {
        require(observed.usage.has_value(), "absence read must report work");
        absence_cost.max_items += observed.usage->output_items;
        absence_cost.max_output_bytes += observed.usage->output_bytes;
        absence_cost.max_work_items += observed.usage->work_items;
        absence_cost.max_work_bytes += observed.usage->work_bytes;
    };
    const auto absent_cut = reopened.capture_frontier();
    require(absent_cut.status == am::RecordReadStatus::Found && absent_cut.frontier, "absence cut missing");
    charge_absence(absent_cut);
    const auto absent_member = reopened.read_qualified({identity,
        {{scope, absent.appends.front().stream_id.value()}, 1}}, {}, &*absent_cut.frontier);
    const auto absent_receipt = reopened.lookup_commit({scope, absent.batch_id.value()}, {}, &*absent_cut.frontier);
    require(absent_member.status == am::RecordReadStatus::NotFound &&
        absent_receipt.status == am::RecordReadStatus::NotFound, "negative fixture unexpectedly published");
    charge_absence(absent_member);
    charge_absence(absent_receipt);
    require(Adapter(reopened, scope, identity, absence_cost).reconcile(absent) == Reconciliation::OriginalAbsent,
        "exact aggregate allowance did not admit verified absence");
    for (const auto dimension : {&am::RecordReadLimits::max_items, &am::RecordReadLimits::max_output_bytes,
             &am::RecordReadLimits::max_work_items, &am::RecordReadLimits::max_work_bytes}) {
        auto short_limit = absence_cost;
        require(short_limit.*dimension != 0, "absence fixture has zero allowance");
        --(short_limit.*dimension);
        require(Adapter(reopened, scope, identity, short_limit).reconcile(absent) == Reconciliation::BudgetExhausted,
            "incomplete absence work was authenticated as OriginalAbsent");
    }
    am::RecordReadLimits no_work;
    no_work.max_work_items = 0;
    require(Adapter(reopened, scope, identity, no_work).reconcile(absent) == Reconciliation::BudgetExhausted,
        "unverifiable absence became OriginalAbsent");
}

void check_aggregate_only(const std::filesystem::path& directory) {
    ex::MdbxDurableRecordStore store(options(directory), Mode::CreateOnly);
    const auto proposal = reconciliation_boundary(1, "byte-gap");
    require(value(Adapter(store, scope, identity).append(proposal), "aggregate seed").status ==
        d1::MutationStatus::Committed, "cannot seed independent aggregate control");
    am::RecordReadLimits limits;
    limits.max_output_bytes = 194;
    limits.max_work_items = 7;
    limits.max_work_bytes = 846;
    require(Adapter(store, scope, identity, limits).reconcile(proposal) == Reconciliation::BudgetExhausted,
        "independent aggregate control accepted the old per-call ceilings");
}

void corrupt_first_workflow_row(const ex::MdbxDurableRecordOptions& opt) {
    auto txn = opt.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    MDBX_dbi db = 0;
    require(mdbx_dbi_open(txn.handle(), "r3b_dr_records_exp1", MDBX_DB_DEFAULTS, &db) == MDBX_SUCCESS,
            "tamper fixture table missing");
    // R2 experimental key: family, name length, name, sequence; all integers big endian.
    std::string key{"R\0\x08workflow\0\0\0\0\0\0\0\x01", 19};
    MDBX_val input{}, output{};
    input.iov_base = key.data();
    input.iov_len = key.size();
    require(mdbx_get(txn.handle(), db, &input, &output) == MDBX_SUCCESS && output.iov_len,
            "tamper fixture row missing");
    std::string changed(static_cast<const char*>(output.iov_base), output.iov_len);
    changed.back() ^= 1;
    output.iov_base = changed.data();
    require(mdbx_put(txn.handle(), db, &input, &output, MDBX_UPSERT) == MDBX_SUCCESS,
            "tamper fixture could not write row");
    txn.commit();
}

void parity(const std::filesystem::path& directory) {
    const auto opt = options(directory);
    ex::MdbxDurableRecordStore neutral(opt, Mode::CreateOnly);
    Adapter adapter(neutral, scope, identity);
    d1::LocalFileDurableStore baseline{directory / "reference.d1"};
    require(value(baseline.recover(), "LocalFile recovery").status == d1::RecoveryStatus::Complete,
            "D1 baseline incomplete");
    const auto proposal = transition();
    const auto compare_write = [&](const d1::DurableBatch& batch, d1::MutationStatus expected) {
        const auto d1_receipt = value(baseline.append(batch), "LocalFile append");
        const auto adapter_receipt = value(adapter.append(batch), "adapter append");
        require(d1_receipt.status == expected && adapter_receipt.status == expected &&
            adapter_receipt.batch_id == d1_receipt.batch_id, "D1 write parity failed");
    };
    compare_write(seed(), d1::MutationStatus::Committed);
    auto stale = proposal;
    stale.expected_heads.back() = {authority, 1, {}};
    compare_write(stale, d1::MutationStatus::Conflict);
    require(adapter.reconcile(proposal) == Reconciliation::OriginalAbsent &&
            value(adapter.read({workflow, 1}), "verified absent read").status == d1::StorageReadStatus::Empty,
            "guard conflict published partial members");
    compare_write(proposal, d1::MutationStatus::Committed);
    compare_write(proposal, d1::MutationStatus::Conflict);
    for (const auto& member : proposal.appends) {
        const d1::ReadRequest request{member.stream_id, member.stream_sequence};
        auto a = value(adapter.read(request), "adapter read");
        const auto b = value(baseline.read(request), "LocalFile read");
        require(a.status == d1::StorageReadStatus::Found && a.status == b.status && a.record && b.record &&
            a.batch_membership && b.batch_membership && a.record->canonical_payload == b.record->canonical_payload &&
            a.record->stream_id == b.record->stream_id && a.record->stream_sequence == b.record->stream_sequence &&
            same_digest(a.record->qualified_content_digest, b.record->qualified_content_digest) &&
            same_digest(a.record->storage_predecessor, b.record->storage_predecessor) &&
            a.batch_membership->batch_id == b.batch_membership->batch_id &&
            a.batch_membership->record_index == b.batch_membership->record_index &&
            a.batch_membership->record_count == b.batch_membership->record_count,
            "D1 exact read parity failed");
        const auto h = value(adapter.head(member.stream_id), "adapter head");
        const auto dh = value(baseline.head(member.stream_id), "LocalFile head");
        require(h.next_sequence == dh.next_sequence && same_digest(h.last_digest, dh.last_digest), "D1 head parity failed");
        if (member.stream_id == workflow) {
            value(wf::decode_fixed_plan_checkpoint(a.record->canonical_payload, plan()), "upstream workflow decode");
        } else {
            require(value(d1::classify_payload(*a.record, {{checkpoint_profile}, {}}), "opaque classification").status ==
                d1::PayloadInterpretationStatus::Unsupported, "unknown payload received semantic support");
        }
    }
    auto omitted = proposal;
    omitted.expected_heads.pop_back();
    require(adapter.reconcile(omitted) == Reconciliation::DifferentProposal, "omitted guard authenticated by receipt");
    auto changed = proposal;
    changed.appends[1] = record(attempt, 1, opaque, "different");
    require(adapter.reconcile(changed) == Reconciliation::DifferentProposal, "changed canonical bytes accepted");
    require(adapter.reconcile(proposal) == Reconciliation::OriginalCommitted, "original proposal not reconciled");

    // The complete operation counts capture, receipt operands and each
    // returned member: 61 guards + one member costs 64 output items,
    // while 62 guards + one member must be rejected
    // before the journal is mutated.
    const auto boundary_directory = directory / "reconciliation-boundary";
    std::filesystem::create_directories(boundary_directory);
    const auto accepted = reconciliation_boundary(61, "boundary-64");
    const auto over_default = reconciliation_boundary(62, "boundary-65");
    am::RecordReadLimits expanded_limits;
    expanded_limits.max_items = 65;
    {
        ex::MdbxDurableRecordStore boundary_store(options(boundary_directory), Mode::CreateOnly);
        Adapter bounded(boundary_store, scope, identity);
        const auto accepted_receipt = value(bounded.append(accepted), "64-item boundary append");
        require(accepted_receipt.status == d1::MutationStatus::Committed &&
            bounded.reconcile(accepted) == Reconciliation::OriginalCommitted,
            "64-item reconciliation boundary was not fully readable");
        const auto refusal = bounded.append(over_default);
        require(!refusal && refusal.error().code == adelia::FailureCode::budget_exceeded &&
            !bounded.requires_reconciliation(),
            "65-item receipt was admitted beyond the reconciliation budget");
    }
    {
        ex::MdbxDurableRecordStore reopened(options(boundary_directory), Mode::ExistingOnly);
        Adapter bounded(reopened, scope, identity);
        Adapter expanded(reopened, scope, identity, expanded_limits);
        require(bounded.reconcile(accepted) ==
            Reconciliation::OriginalCommitted, "64-item reconciliation was not stable after reopen");
        require(expanded.reconcile(over_default) == Reconciliation::OriginalAbsent &&
            value(expanded.head(over_default.appends.front().stream_id), "refused stream head").next_sequence == 1,
            "65-item preflight refusal mutated the journal");
        require(value(expanded.append(over_default), "65-item boundary append").status ==
            d1::MutationStatus::Committed, "explicit 65-item budget did not admit its boundary");
    }
    {
        ex::MdbxDurableRecordStore reopened(options(boundary_directory), Mode::ExistingOnly);
        Adapter bounded(reopened, scope, identity);
        Adapter expanded(reopened, scope, identity, expanded_limits);
        require(expanded.reconcile(over_default) == Reconciliation::OriginalCommitted &&
            bounded.reconcile(over_default) == Reconciliation::BudgetExhausted,
            "65-item receipt was not reconciled exactly or refused under the original bound");
    }
    auto foreign_identity = identity;
    ++foreign_identity.incarnation.front();
    Adapter foreign(neutral, scope, foreign_identity);
    require(!foreign.read({workflow, 1}) && !foreign.head(workflow) && !foreign.append(proposal) &&
        foreign.reconcile(proposal) == Reconciliation::EvidenceUnavailable, "foreign identity returned definitive evidence");
    am::RecordReadLimits limits;
    limits.max_work_items = 0;
    Adapter exhausted(neutral, scope, identity, limits);
    const auto refused = exhausted.read({workflow, 3});
    require(!refused && refused.error().code == adelia::FailureCode::budget_exceeded &&
        exhausted.reconcile(proposal) == Reconciliation::BudgetExhausted, "budget exhaustion became absence");

    const auto unsupported_read = adapter.read({d1::DurableStreamId{std::string(257, 'x')}, 1});
    require(!unsupported_read && unsupported_read.error().code == adelia::FailureCode::schema_mismatch,
            "overlong identity treated as empty");
    auto unsupported = seed();
    unsupported.batch_id = d1::DurableBatchId{"unsupported"};
    unsupported.appends.front().canonical_profile.algorithm_revision = 2;
    unsupported.appends.front().qualified_content_digest.profile.algorithm_revision = 2;
    const auto hash_refusal = adapter.append(unsupported);
    require(!hash_refusal && hash_refusal.error().code == adelia::FailureCode::schema_mismatch,
            "unsupported digest became conflict");
    unsupported = seed();
    unsupported.appends.front().stream_sequence = std::numeric_limits<adelia::Sequence>::max();
    const auto sequence_refusal = adapter.append(unsupported);
    require(!sequence_refusal && sequence_refusal.error().code == adelia::FailureCode::sequence_exhausted,
            "reserved terminal sequence did not receive a typed refusal");

    check_reconciliation_boundaries(neutral, proposal);
    corrupt_first_workflow_row(opt);
    require(value(adapter.read({workflow, 2}), "late corrupt read").status == d1::StorageReadStatus::Corrupt &&
        value(adapter.read({workflow, 100}), "absence behind corruption").status == d1::StorageReadStatus::Corrupt &&
        !adapter.head(workflow) && adapter.reconcile(proposal) == Reconciliation::EvidenceUnavailable,
        "earlier physical corruption became a valid later record, absence, head or receipt");
}

using Checkpoint = ex::detail::MdbxRecordTestAccess;
void before_commit(Checkpoint::Stage stage) {
    if (stage == Checkpoint::Stage::BeforeCommit) std::_Exit(77);
}
void after_commit(Checkpoint::Stage stage) {
    if (stage == Checkpoint::Stage::AfterCommit) std::_Exit(77);
}
void lose_acknowledgement(Checkpoint::Stage stage) {
    if (stage == Checkpoint::Stage::AfterCommit) throw std::runtime_error("injected lost acknowledgement");
}

d1::DurableBatch later(const d1::DurableBatch& original) {
    const auto& prior = original.appends.back().qualified_content_digest;
    const auto authority_digest = seed().appends.front().qualified_content_digest;
    return {d1::DurableBatchId{"tail"},
        {{workflow, 3, prior}, {authority, 2, authority_digest}},
        {record(workflow, 3, opaque, "later workflow", prior),
         record(authority, 2, opaque, "later authority", authority_digest)}};
}

void delayed(ex::MdbxDurableRecordStore& store, Adapter& adapter, bool advance) {
    using S = am::RecordReadStatus;
    const auto original = transition();
    const auto tail = later(original);
    if (advance) {
        require(value(adapter.append(tail), "tail").status == d1::MutationStatus::Committed, "tail refused");
        std::cout << "tail: attempts=1 committed=1\n";
        return;
    }
    const am::RecordHistoricalFrontier anchor{identity, {scope, original.batch_id.value()}, 2};
    const auto old = store.resolve_frontier(anchor);
    require(old.status == S::Found && old.frontier, "cannot rebind early receipt");
    const auto audit = store.recover_journal({identity,
        {{scope, workflow.value()}, {scope, authority.value()}, {scope, attempt.value()}}});
    require(audit.status == am::RecordRecoveryStatus::Complete && audit.evidence &&
        audit.evidence->committed_records == 6 && audit.evidence->committed_batches == 3 &&
        audit.evidence->stream_heads.size() == 3 && audit.evidence->stream_heads[0].next_sequence == 4 &&
        audit.evidence->stream_heads[1].next_sequence == 3 && audit.evidence->stream_heads[2].next_sequence == 2 &&
        audit.evidence->anchor && audit.evidence->anchor->batch.name == tail.batch_id.value() &&
        audit.evidence->anchor->publication_ordinal == 3, "unexpected recovered journal");
    require(store.lookup_commit({scope, tail.batch_id.value()}, {}, &*old.frontier).status == S::NotFound &&
        store.read_exact({{scope, workflow.value()}, 3}, {}, &*old.frontier).status == S::NotFound,
        "early pin included later work");
    for (const auto& batch : {seed(), original, tail})
        require(adapter.reconcile(batch) == Reconciliation::OriginalCommitted, "lost earlier or later receipt");
    auto changed = original;
    std::swap(changed.appends[0], changed.appends[1]);
    require(adapter.reconcile(changed) == Reconciliation::DifferentProposal, "reordered batch accepted");
    changed = original;
    changed.expected_heads.pop_back();
    require(adapter.reconcile(changed) == Reconciliation::DifferentProposal, "missing guard accepted");
    auto wrong = anchor;
    ++wrong.publication_ordinal;
    require(!store.resolve_frontier(wrong).frontier, "mismatched cut admitted");
    for (auto field : {0, 1, 2}) {
        auto other = identity;
        if (field == 0) ++other.incarnation[0];
        if (field == 1) other.logical_store.service_instance += "-elsewhere";
        if (field == 2) other.logical_store.provider += "-other";
        wrong = anchor;
        wrong.store = other;
        require(!store.resolve_frontier(wrong).frontier &&
            Adapter(store, scope, other).reconcile(original) == Reconciliation::EvidenceUnavailable,
            "foreign assignment accepted");
    }
    check_reconciliation_boundaries(store, original);
    std::cout << "delayed: records=6 batches=3 early=2 latest=3 next=4,3,2 append_attempts=0\n";
}

void restart(std::string_view mode, const std::filesystem::path& directory) {
    ex::MdbxDurableRecordStore neutral(options(directory), mode == "seed" ? Mode::CreateOnly : Mode::ExistingOnly);
    Adapter adapter(neutral, scope, identity);
    if (mode == "seed") {
        require(value(adapter.append(seed()), "seed append").status == d1::MutationStatus::Committed, "seed conflict");
    } else if (mode == "advance" || mode == "delayed") {
        if (mode == "delayed") Checkpoint::set_checkpoint(neutral, before_commit);
        delayed(neutral, adapter, mode == "advance");
    } else if (mode == "before" || mode == "after") {
        Checkpoint::set_checkpoint(neutral, mode == "before" ? before_commit : after_commit);
        (void)adapter.append(transition());
        throw std::runtime_error("process fault did not reach injected checkpoint");
    } else if (mode == "ack-error") {
        Checkpoint::set_checkpoint(neutral, lose_acknowledgement);
        const auto result = adapter.append(transition());
        require(!result && result.error().code == adelia::FailureCode::backend_unavailable &&
            !result.error().retryable && adapter.requires_reconciliation(), "unknown append was not typed as uncertain");
        Checkpoint::set_checkpoint(neutral, nullptr);
        require(!adapter.append(transition()), "frozen adapter retried an uncertain append");
    } else {
        const bool committed = mode == "committed";
        require(committed || mode == "absent", "invalid restart mode");
        const auto retained = transition();
        require(adapter.reconcile(retained) == (committed ? Reconciliation::OriginalCommitted : Reconciliation::OriginalAbsent),
                "restart reconciliation did not resolve the exact original proposal");
        const auto read = value(adapter.read({attempt, 1}), "restart read");
        require(read.status == (committed ? d1::StorageReadStatus::Found : d1::StorageReadStatus::Empty),
                "restart exposed the wrong visibility state");
    }
}

} // namespace

int main(int argc, char** argv) try {
    require(argc == 3, "usage: fixture MODE SCRATCH_DIR");
    const std::filesystem::path directory = argv[2];
    std::ifstream marker(directory / "r3b-fixture.marker");
    std::string line;
    require(static_cast<bool>(std::getline(marker, line)) && line == "agent-memory R3/B scratch",
            "fixture requires an isolated, marked scratch directory");
    if (std::string_view{argv[1]} == "budget") check_byte_admission(directory / "byte-admission");
    else if (std::string_view{argv[1]} == "aggregate") check_aggregate_only(directory);
    else if (std::string_view{argv[1]} == "parity") parity(directory);
    else restart(argv[1], directory);
} catch (const std::exception& error) {
    std::cerr << "R3/B fixture: " << error.what() << '\n';
    return 1;
}
