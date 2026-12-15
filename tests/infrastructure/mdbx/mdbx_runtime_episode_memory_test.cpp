#include <agent_memory/infrastructure/mdbx/MdbxDerivedPublicationStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitTypedStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxProjectionStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxRuntimeEpisodeMemory.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {
namespace am = agent_memory;
namespace ex = am::experimental;
using Status = ex::EpisodeReadStatus;

const am::ScopeId scope{"runtime-scope"};
const am::RecordStoreIdentity store{
    {"test", "runtime", "episodes", "journal", {}, am::ExternalObjectKey{std::string{"workflow"}}}, {1}};
const ex::RuntimeEpisodeAccess authorized_access{scope, store, "test-host-authorizes-receipt"};
const am::RecordStreamId workflow{scope, "workflow"}, spans{scope, "spans"}, guard{scope, "guard-only"};
const am::RecordBatchId batch{scope, "original"};
constexpr char kJournal[] = "episode_journal";
constexpr char kEpisode[] = "runtime_episodes";

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template<class Action>
void refuse(Action action, const char* message) {
    try { action(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error(message);
}

struct TestDir final {
    std::filesystem::path path;
    TestDir() {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned i = 0; i != 32; ++i) {
            const auto candidate = std::filesystem::temp_directory_path() /
                ("am-runtime-episode-" + std::to_string(nonce) + "-" + std::to_string(i));
            if (std::filesystem::create_directory(candidate)) { path = candidate; return; }
        }
        throw std::runtime_error("cannot reserve runtime episode test directory");
    }
    ~TestDir() {
        std::error_code error;
        std::filesystem::remove(path / "journal.mdbx", error);
        std::filesystem::remove(path / "journal.mdbx-lck", error);
        std::filesystem::remove(path, error);
    }
    std::shared_ptr<am::MdbxStorageContext> open() const {
        mdbxc::Config config;
        config.pathname = (path / "journal.mdbx").string();
        config.page_size = 4096;
        config.max_dbs = 64;
        return am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    }
};

am::RecordEnvelope make_record(am::RecordRef ref, std::string_view text,
    std::optional<am::QualifiedRecordDigest> predecessor = {}, std::uint64_t revision = 1) {
    am::ByteBuffer body(text.begin(), text.end());
    const auto digest = am::digest_record_payload({"runtime.episode-text", revision}, {body.data(), body.size()});
    return {std::move(ref), digest, std::move(body), std::move(predecessor)};
}

ex::RuntimeEpisodeSelection select(const am::RecordBatchId& id, std::uint64_t ordinal,
    const std::vector<am::RecordRef>& records) {
    ex::RuntimeEpisodeSelection selection{{store, id, ordinal}, {}};
    for (const auto& ref : records) selection.ordered_records.push_back({store, ref});
    return selection;
}

struct AlteredSource final : am::IDurableRecordStore {
    enum class Mode { Missing, WrongMembership, ChangedReceipt };
    const am::IDurableRecordStore& source;
    am::RecordRef target;
    Mode mode;
    AlteredSource(const am::IDurableRecordStore& original, am::RecordRef ref, Mode change)
        : source(original), target(std::move(ref)), mode(change) {}
    am::RecordHeadResult head(const am::RecordStreamId&, const am::RecordReadLimits&) const override {
        throw std::logic_error("episode must not read current heads");
    }
    am::RecordMutationStatus append_batch(const am::RecordBatch&) override {
        throw std::logic_error("episode must never append source evidence");
    }
    am::RecordCommitResult lookup_commit(const am::RecordBatchId& id, const am::RecordReadLimits& limits,
        const am::RecordFrontier* pin) const override {
        auto result = source.lookup_commit(id, limits, pin);
        if (mode == Mode::ChangedReceipt && result.commit && result.commit->expected_heads.size() > 1)
            std::swap(result.commit->expected_heads[0], result.commit->expected_heads[1]);
        return result;
    }
    am::ExactRecordResult read_exact(const am::RecordRef&, const am::RecordReadLimits&,
        const am::RecordFrontier*) const override {
        throw std::logic_error("episode must not read unqualified evidence");
    }
    am::ExactRecordResult read_qualified(const am::QualifiedRecordRef& ref, const am::RecordReadLimits& limits,
        const am::RecordFrontier* pin) const override {
        if (mode == Mode::Missing && ref.local == target) return {am::RecordReadStatus::NotFound, {}};
        auto exact = source.read_qualified(ref, limits, pin);
        if (mode == Mode::WrongMembership && ref.local == target && exact.record)
            ++exact.record->membership.record_index;
        return exact;
    }
    am::RecordFrontierResult capture_frontier(const am::RecordReadLimits&) const override {
        throw std::logic_error("episode must not resolve the current frontier");
    }
    am::RecordFrontierResult resolve_frontier(const am::RecordHistoricalFrontier& anchor,
        const am::RecordReadLimits& limits) const override { return source.resolve_frontier(anchor, limits); }
    am::RecordRangeResult read_range(const am::RecordStreamId&, std::uint64_t, const am::RecordFrontier&,
        const am::RecordReadLimits&) const override {
        throw std::logic_error("episode must not scan for evidence");
    }
};

void atomic_refusal(const std::shared_ptr<am::MdbxStorageContext>& context,
    const am::IDurableRecordStore& source, const ex::RuntimeEpisodeSelection& selection) {
    constexpr char prefix[] = "rollback_episode";
    ex::MdbxRuntimeEpisodeMemory memory(context, prefix);
    am::MdbxDerivedPublicationStoreOptions options;
    options.context = context;
    options.table_prefix = prefix;
    am::MdbxDerivedPublicationStore publications(options);
    const am::KnowledgeUnitId next{std::uint64_t{1}};
    am::DerivedPublicationRequest occupied;
    occupied.scope_id = scope;
    occupied.publication_id = "selected-runtime-episode.v1:1";
    occupied.kind = am::ProjectionKind::Summary;
    occupied.output_revision = 1;
    occupied.body = "independent existing marker";
    occupied.generation = 1;
    occupied.dependency_frontier = "other";
    occupied.direct_evidence = am::DerivedDirectEvidence{"test.preoccupied", {{"test.input", {1}, {}}}};
    publications.publish(occupied);
    refuse([&] { (void)memory.publish(source, authorized_access, selection); }, "occupied marker accepted changed content");
    am::MdbxKnowledgeUnitTypedStoreOptions typed_options;
    typed_options.context = context;
    typed_options.table_prefix = prefix;
    am::MdbxKnowledgeUnitTypedStore units(typed_options);
    am::MdbxProjectionStoreOptions projection_options;
    projection_options.context = context;
    projection_options.table_prefix = prefix;
    am::MdbxProjectionStore projections(projection_options);
    require(!units.find(next) && units.scan_by_scope(scope).empty() && projections.list(scope, next).empty(),
        "marker conflict left staged unit/index/projection");
    const auto still = publications.read_direct(scope, occupied.publication_id, *occupied.direct_evidence, "other");
    require(still.status == am::DerivedPublicationReadStatus::StoredMatch &&
        still.publication->request.body == occupied.body, "preexisting publication changed on rollback");
}

} // namespace

int main() try {
    TestDir database;
    auto options = ex::MdbxDurableRecordOptions{};
    options.table_prefix = kJournal;
    options.identity = store;
    options.limits.scope = scope;
    options.companion_peak_dbis = 30;
    const auto first = make_record({spans, 1}, "attempt recorded");
    const auto second = make_record({workflow, 1}, "workflow committed");
    const auto later = make_record({workflow, 2}, "another workflow step", second.content_digest);
    const auto selected = select(batch, 1, {first.ref, second.ref});
    const am::RecordBatchId extra{scope, "later"};
    const auto selected_later = select(extra, 2, {later.ref});
    am::KnowledgeUnitId original_id, later_id;
    {
        options.context = database.open();
        ex::MdbxDurableRecordStore journal(options, ex::RecordProfileOpenMode::CreateOnly);
        ex::MdbxRuntimeEpisodeMemory episodes(options.context, kEpisode);
        require(journal.append_batch({batch, {{workflow, 1, {}}, {guard, 1, {}}, {spans, 1, {}}},
            {first, second}}) == am::RecordMutationStatus::Committed, "initial history refused");
        auto reversed = selected;
        std::swap(reversed.ordered_records[0], reversed.ordered_records[1]);
        refuse([&] { (void)episodes.publish(journal, authorized_access, reversed); }, "reordered batch accepted");
        auto wrong = selected;
        wrong.anchor.publication_ordinal = 2;
        refuse([&] { (void)episodes.publish(journal, authorized_access, wrong); }, "wrong frontier accepted");
        wrong = selected;
        wrong.ordered_records[0].store.incarnation[0] = 2;
        refuse([&] { (void)episodes.publish(journal, authorized_access, wrong); }, "foreign incarnation accepted");
        wrong = selected;
        wrong.ordered_records[0].local.stream.scope = am::ScopeId{"other"};
        refuse([&] { (void)episodes.publish(journal, authorized_access, wrong); }, "foreign scope accepted");
        wrong = selected;
        wrong.ordered_records[0].local.sequence = 4;
        refuse([&] { (void)episodes.publish(journal, authorized_access, wrong); }, "missing member accepted");
        const ex::RuntimeEpisodeReadLimits exact_source{
            4U * 256U, 4U * 2U * 1024U * 1024U, 8U + 64U * 1024U + 2U * 4096U};
        for (const auto& cut : {
            ex::RuntimeEpisodeReadLimits{exact_source.max_visited_records - 1U,
                exact_source.max_work_bytes, exact_source.max_output_bytes},
            ex::RuntimeEpisodeReadLimits{exact_source.max_visited_records,
                exact_source.max_work_bytes - 1U, exact_source.max_output_bytes},
            ex::RuntimeEpisodeReadLimits{exact_source.max_visited_records,
                exact_source.max_work_bytes, exact_source.max_output_bytes - 1U}}) {
            bool exhausted = false;
            try { (void)episodes.publish(journal, authorized_access, selected, cut); }
            catch (const std::runtime_error&) { exhausted = true; }
            require(exhausted, "publication source budget reset within a batch");
        }

        original_id = episodes.publish(journal, authorized_access, selected, exact_source);
        require(original_id.value() == 1 && episodes.publish(journal, authorized_access, selected) == original_id,
            "rejected requests allocated destination ids or replay duplicated a Summary");
        AlteredSource changed(journal, first.ref, AlteredSource::Mode::ChangedReceipt);
        refuse([&] { (void)episodes.publish(changed, authorized_access, selected); }, "changed original guard order replayed");
        require(episodes.inspect(journal, authorized_access, original_id).status == Status::Historical,
            "conflicting replay changed the original publication");
        atomic_refusal(options.context, journal, selected);

        require(journal.append_batch({extra, {{workflow, 2, second.content_digest}}, {later}})
            == am::RecordMutationStatus::Committed, "same-stream append refused");
        later_id = episodes.publish(journal, authorized_access, selected_later);
        auto foreign_batch = selected_later;
        foreign_batch.ordered_records.front().local = second.ref;
        refuse([&] { (void)episodes.publish(journal, authorized_access, foreign_batch); }, "earlier batch substituted");
        const am::RecordBatchId newer{scope, "profile2"};
        const auto incompatible = make_record({workflow, 3}, "new schema", later.content_digest, 2);
        require(journal.append_batch({newer, {{workflow, 3, later.content_digest}}, {incompatible}})
            == am::RecordMutationStatus::Committed, "opaque newer profile not admitted to journal");
        refuse([&] { (void)episodes.publish(journal, authorized_access, select(newer, 3, {incompatible.ref})); },
            "unsupported interpretation admitted");
        require(journal.append_batch({{scope, "guard-later"}, {{guard, 1, {}}},
                    {make_record({guard, 1}, "guard-only stream advanced")}})
                == am::RecordMutationStatus::Committed, "guard-only stream append refused");

        auto other_options = options;
        other_options.table_prefix = "foreign_journal";
        other_options.identity.incarnation[0] = 9;
        ex::MdbxDurableRecordStore other(other_options, ex::RecordProfileOpenMode::CreateOnly);
        require(other.append_batch({batch, {{workflow, 1, {}}, {guard, 1, {}}, {spans, 1, {}}},
            {first, second}}) == am::RecordMutationStatus::Committed, "foreign journal setup failed");
        require(episodes.inspect(other, authorized_access, original_id).status == Status::Unavailable,
            "foreign store substituted its colliding local records");
        auto other_selection = selected;
        other_selection.anchor.store = other_options.identity;
        for (auto& ref : other_selection.ordered_records) ref.store = other_options.identity;
        const ex::RuntimeEpisodeAccess other_access{scope, other_options.identity, "other authority"};
        const auto other_id = episodes.publish(other, other_access, other_selection);
        require(other_id != original_id && episodes.inspect(journal, authorized_access, other_id).status == Status::Denied,
            "store-qualified selection collided or escaped authorization");
        auto scoped_options = options;
        scoped_options.table_prefix = "foreign_scope_journal";
        const am::ScopeId foreign_scope{"other"};
        scoped_options.limits.scope = foreign_scope;
        ex::MdbxDurableRecordStore scoped(scoped_options, ex::RecordProfileOpenMode::CreateOnly);
        const am::RecordStreamId scoped_stream{foreign_scope, workflow.name};
        const am::RecordBatchId scoped_batch{foreign_scope, batch.name};
        const auto scoped_record = make_record({scoped_stream, 1}, "workflow committed");
        require(scoped.append_batch({scoped_batch, {{scoped_stream, 1, {}}}, {scoped_record}})
                == am::RecordMutationStatus::Committed, "same local position in a foreign scope could not be seeded");
        const ex::RuntimeEpisodeAccess scoped_access{foreign_scope, scoped_options.identity, "scoped authority"};
        const auto scoped_id = episodes.publish(scoped, scoped_access, select(scoped_batch, 1, {scoped_record.ref}));
        require(scoped_id != original_id &&
            episodes.inspect(journal, authorized_access, scoped_id).status == Status::Denied &&
            episodes.inspect(scoped, scoped_access, scoped_id).status == Status::Historical,
            "same local position in another scope collided or leaked");
    }
    options.context.reset();
    options.context = database.open();
    ex::MdbxDurableRecordStore reopened(options, ex::RecordProfileOpenMode::ExistingOnly);
    ex::MdbxRuntimeEpisodeMemory episodes(options.context, kEpisode);
    const auto original = episodes.inspect(reopened, authorized_access, original_id);
    require(original.status == Status::Historical && original.hit &&
        original.hit->body == "attempt recorded\nworkflow committed" && original.hit->anchor == selected.anchor &&
        original.hit->original_receipt.expected_heads.at(1).stream == guard &&
        !original.hit->original_receipt.expected_heads.at(1).last_digest &&
        original.hit->original_receipt.ordered_records == std::vector<am::RecordRef>{first.ref, second.ref} &&
        original.hit->sources.at(1).membership.record_index == 1 && original.hit->sources.at(1).digest == second.content_digest,
        "reopen changed evidence, order, original guard, or historical status after append");
    const auto successor = episodes.inspect(reopened, authorized_access, later_id);
    require(successor.status == Status::Historical && successor.hit &&
        successor.hit->sources.at(0).predecessor == std::optional<am::QualifiedRecordDigest>{second.content_digest},
        "predecessor was not preserved");
    auto denied = authorized_access;
    denied.policy_binding.clear();
    require(episodes.inspect(reopened, denied, original_id).status == Status::Denied, "blank policy authorized");
    denied = authorized_access;
    denied.scope = am::ScopeId{"other"};
    require(episodes.inspect(reopened, denied, original_id).status == Status::Denied, "foreign scope returned a hit");

    // Both destinations cost nine point reads; source calls reserve 256 visits each.
    constexpr std::size_t visits = 2U * 9U + (4U + 3U) * 256U;
    const std::vector<am::KnowledgeUnitId> candidates{original_id, original_id, later_id};
    ex::RuntimeEpisodeReadLimits limits;
    limits.max_visited_records = visits;
    const auto exact = episodes.search(reopened, authorized_access, candidates, "workflow", limits);
    require(exact.status == ex::EpisodeSearchStatus::Complete && exact.hits.size() == 2 &&
        exact.hits[0].unit == original_id, "exact aggregate budget, deduplication or hit order failed");
    --limits.max_visited_records;
    const auto one_short = episodes.search(reopened, authorized_access, candidates, "workflow", limits);
    require(one_short.status == ex::EpisodeSearchStatus::Unavailable && one_short.hits.empty(),
        "one-short search emitted partial hits");
    for (const auto mode : {AlteredSource::Mode::Missing, AlteredSource::Mode::WrongMembership}) {
        AlteredSource missing(reopened, later.ref, mode);
        const auto unavailable = episodes.search(missing, authorized_access, candidates, "workflow");
        require(unavailable.status == ex::EpisodeSearchStatus::Unavailable && unavailable.hits.empty(),
            "missing or wrong-membership source emitted partial hits");
    }
    const am::KnowledgeUnitId absent{std::uint64_t{999}};
    const auto normal = episodes.search(reopened, authorized_access, {absent, original_id}, "workflow");
    require(episodes.inspect(reopened, authorized_access, absent).status == Status::NotFound &&
        normal.status == ex::EpisodeSearchStatus::Complete && normal.hits.size() == 1,
        "absent publication did not behave as an ordinary noncandidate");
    mdbxc::KeyValueTable<std::uint64_t, std::string> rows(options.context->connection(),
        std::string(kEpisode) + "_ku_typed_v1");
    rows.erase(later_id.value()); // Leave the confirmed marker, projection and indexes in place.
    const auto damaged = episodes.inspect(reopened, authorized_access, later_id);
    require(damaged.status == Status::Unavailable && !damaged.hit, "missing required unit looked stale or absent");
    for (const auto& window : {std::vector{original_id, later_id}, std::vector{later_id, original_id}}) {
        const auto result = episodes.search(reopened, authorized_access, window, "workflow");
        require(result.status == ex::EpisodeSearchStatus::Unavailable && result.hits.empty(),
            "incomplete destination exposed a partial result");
    }
    mdbxc::KeyValueTable<std::string, std::string> raw(options.context->connection(),
        std::string(kJournal) + "_dr_records_exp1");
    require(!raw.empty(), "corruption fixture had no rows");
    raw.clear(); // Test-only fault; the declared heads and receipts remain intact.
    const auto corrupt = episodes.inspect(reopened, authorized_access, original_id);
    require(corrupt.status == Status::Unavailable && !corrupt.hit, "corrupt required source returned evidence");
    return 0;
} catch (const std::exception& error) {
    std::cerr << "RuntimeEpisode fixture: " << error.what() << '\n';
    return 1;
}
