#include <agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.hpp>
#include <mdbx_containers/common.hpp>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace am = agent_memory;
namespace cd = agent_memory::detail::conversation_durable;

namespace allocation_probe {
thread_local bool enabled = false;
thread_local std::size_t count = 0;
thread_local std::size_t fail_at = std::numeric_limits<std::size_t>::max();
}
void* operator new(std::size_t size) {
    if(allocation_probe::enabled && allocation_probe::count++ == allocation_probe::fail_at) throw std::bad_alloc{};
    if(auto* value = std::malloc(size ? size : 1)) return value;
    throw std::bad_alloc{};
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* value) noexcept { std::free(value); }
void operator delete[](void* value) noexcept { std::free(value); }
void operator delete(void* value, std::size_t) noexcept { std::free(value); }
void operator delete[](void* value, std::size_t) noexcept { std::free(value); }

namespace {
constexpr std::uint64_t kMiB = 1024U * 1024U;
thread_local cd::CurrentReadWork last_work;
thread_local cd::MdbxConversationDurable* evict_on_report = nullptr;
thread_local bool did_evict_on_report = false;
void capture_work(const cd::CurrentReadWork& work) noexcept {
    last_work = work;
    if(evict_on_report && work.cached_live_bytes) {
        auto* store = evict_on_report;
        evict_on_report = nullptr;
        try {
            // The observer runs after unlocking. Force another reader into
            // exactly the unwind window before the original attempt retries.
            std::thread competing_reader([&] {
                try {
                    am::ConversationReadLimits limits;
                    limits.max_visited_records = 0;
                    const auto result = store->read_current(
                        {am::ScopeId{"scope"}, "host-policy"},
                        {"current-cache", am::ConversationId{std::uint64_t{2}}}, limits);
                    if(result.status != am::ConversationReadStatus::BudgetExhausted)
                        throw std::runtime_error("competing reader did not evict cache");
                } catch(...) { store = nullptr; }
            });
            competing_reader.join();
            did_evict_on_report = store != nullptr;
        } catch(...) { did_evict_on_report = false; }
    }
}
void expect(bool condition, const char* message) {
    if(!condition) throw std::runtime_error(message);
}
void checked(int code) {
    if(code != MDBX_SUCCESS) throw std::runtime_error(mdbx_strerror(code));
}
am::ConversationRef conversation(std::uint64_t id = 1) {
    return {"current-cache", am::ConversationId{id}};
}
am::ConversationStoreAccess access() { return {am::ScopeId{"scope"}, "host-policy"}; }

struct Fixture final {
    std::filesystem::path path;
    std::shared_ptr<am::MdbxStorageContext> context;
    Fixture() {
        static std::atomic<std::uint64_t> serial{0};
        path = std::filesystem::temp_directory_path() / ("agent_memory_current_cache_" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" +
            std::to_string(++serial) + ".mdbx");
        context = am::MdbxStorageContext::open(path.string(), false, 96);
    }
    ~Fixture() {
        context.reset();
        std::error_code error;
        std::filesystem::remove(path, error);
        std::filesystem::remove(path.string() + "-lck", error);
    }
    cd::DurableOptions options(bool initialize = false) const {
        MDBX_envinfo info{};
        checked(mdbx_env_info_ex(context->connection()->env_handle(), nullptr, &info, sizeof(info)));
        cd::DurableOptions result(context, conversation().allocation_namespace,
            {4, 4096, 64, 32 * kMiB, 4096, 32 * kMiB}, {info.mi_geo.upper, info.mi_geo.grow});
        result.allow_initialize = initialize;
        result.descriptor.codec.max_objects = 128;
        return result;
    }
};
cd::QualificationHooks hooks() {
    cd::QualificationHooks result;
    result.after_current_read = capture_work;
    return result;
}
am::ConversationSourceObservation observation(std::uint64_t id, const std::string& text = "root") {
    am::ConversationSourceObservation result;
    result.conversation = conversation();
    result.scope = access().scope;
    result.producer = "cache-fixture";
    result.source.identity = am::ConversationSourceIdentity::ExternalEvent;
    result.source.event = am::ExternalObjectRef{"fixture", "instance", "run", "event", std::nullopt,
        am::ExternalObjectKey{std::to_string(id)}};
    result.source.revision = am::SourceRevisionId{"archive@1"};
    result.source.adapter_recipe = "cache-fixture-v1";
    result.source.evidence = {am::ArtifactBindingId{"archive"}, "records/" + std::to_string(id)};
    result.payload = am::ConversationSourceMessage{am::ConversationSourceMessageKind::Snapshot, {text, {}}};
    return result;
}
am::EntryRef admit(cd::MdbxConversationDurable& store, const am::ConversationSourceObservation& input) {
    const auto result = store.import_observation(access(), input);
    expect(result.status == am::ConversationWriteStatus::Applied && result.ref.has_value(), "admit source observation");
    return *result.ref;
}
void create(cd::MdbxConversationDurable& store, const am::ConversationRef& ref = conversation()) {
    expect(store.create_conversation(access(), ref).status == am::ConversationWriteStatus::Applied,
        "create conversation");
}
void same_page(const am::ConversationReadResult& actual, const am::ConversationReadResult& expected) {
    expect(actual.status == expected.status && actual.commit_generation == expected.commit_generation &&
        actual.output_bytes == expected.output_bytes && actual.messages.size() == expected.messages.size() &&
        actual.continuation.has_value() == expected.continuation.has_value(), "cache page status/charge/frontier parity");
    for(std::size_t i = 0; i < actual.messages.size(); ++i) {
        const auto& a = actual.messages[i];
        const auto& b = expected.messages[i];
        expect(a.origin == b.origin && a.state == b.state && a.content_ref == b.content_ref &&
            a.status == b.status && a.is_snapshot_origin == b.is_snapshot_origin &&
            a.content.has_value() == b.content.has_value() && a.origin_metadata.ref == b.origin_metadata.ref &&
            a.origin_metadata.scope.value() == b.origin_metadata.scope.value(), "cache exact message references");
        if(a.content) expect(a.content->text == b.content->text && a.content->attachments == b.content->attachments,
            "cache owning content parity");
        am::ConversationEnvelope a_metadata, b_metadata;
        a_metadata.metadata = am::copy_conversation_metadata(a.origin_metadata);
        b_metadata.metadata = am::copy_conversation_metadata(b.origin_metadata);
        a_metadata.payload = am::ConversationPayload{am::ConversationSnapshotObserved{{"metadata-probe", {}}}};
        b_metadata.payload = am::ConversationPayload{am::ConversationSnapshotObserved{{"metadata-probe", {}}}};
        expect(am::serialize_conversation_envelope(a_metadata) == am::serialize_conversation_envelope(b_metadata),
            "cache source/provenance/metadata equality");
    }
}

void disabled_default_and_bounded_hits() {
    Fixture fixture;
    cd::MdbxConversationDurable baseline(fixture.options(true), hooks());
    create(baseline);
    admit(baseline, observation(1, "first"));
    admit(baseline, observation(2, "second"));
    const auto expected = baseline.read_current(access(), conversation());
    static_cast<void>(baseline.read_current(access(), conversation()));
    expect(!last_work.cache_hit && !last_work.cached_live_bytes && last_work.frame_decodes == 2,
        "cache disabled by default");
    auto options = fixture.options();
    options.max_current_cache_bytes = kMiB;
    cd::MdbxConversationDurable cached(options, hooks());
    same_page(cached.read_current(access(), conversation()), expected);
    expect(!last_work.cache_hit && last_work.cached_live_bytes && last_work.cached_live_bytes <= kMiB,
        "first complete fold populates bounded cache");
    auto result = cached.read_current(access(), conversation());
    same_page(result, expected);
    expect(last_work.cache_hit && !last_work.frame_decodes && !result.visited_records && !result.decoded_bytes &&
        last_work.physical_rows >= 2 && last_work.raw_bytes && last_work.peak_live_bytes <= options.max_live_bytes,
        "hit rechecks profile and scope without AMCE decoding");
    result.messages.front().content->text = "caller-owned edit";
    result.messages.front().origin_metadata.source->adapter_recipe = "caller-owned-recipe";
    same_page(cached.read_current(access(), conversation()), expected);
    am::ConversationReadLimits no_decodes;
    no_decodes.max_visited_records = no_decodes.max_decoded_bytes = 0;
    same_page(cached.read_current(access(), conversation(), no_decodes), expected);
    expect(last_work.cache_hit, "complete immutable cache needs no new input decode budget");
    options.max_current_cache_bytes = 1;
    cd::MdbxConversationDurable too_small(options, hooks());
    same_page(too_small.read_current(access(), conversation()), expected);
    same_page(too_small.read_current(access(), conversation()), expected);
    expect(!last_work.cache_hit && !last_work.cached_live_bytes && last_work.frame_decodes == 2,
        "cache capacity miss uses the unchanged full fold");
    options.max_current_cache_bytes = 64 * kMiB + 1;
    try { cd::MdbxConversationDurable invalid(options); }
    catch(const std::invalid_argument&) { return; }
    throw std::runtime_error("cache implementation cap must reject excessive configuration");
}

void frontier_correction_eviction_and_read_authority() {
    Fixture fixture;
    auto options = fixture.options(true);
    options.max_current_cache_bytes = kMiB;
    cd::MdbxConversationDurable cached(options, hooks());
    create(cached);
    const auto first = admit(cached, observation(1, "first"));
    const auto second = admit(cached, observation(2, "second-old"));
    am::ConversationReadLimits page;
    page.max_items = 1;
    const auto initial = cached.read_current(access(), conversation(), page);
    expect(initial.status == am::ConversationReadStatus::Partial && initial.continuation,
        "cache starts pinned pagination");
    auto correction = am::copy_conversation_envelope(cached.read_exact(access(), second).records.front().envelope);
    correction.metadata.ref.revision = am::EventRevision{std::uint64_t{2}};
    std::get<am::ConversationSnapshotObserved>(std::get<am::ConversationPayload>(correction.payload)).content.text = "second-new";
    expect(cached.correct(access(), correction, second.revision, "correction").status == am::ConversationWriteStatus::Applied,
        "correction after cached frontier");
    const auto pinned = cached.read_current(access(), conversation(), page, initial.continuation);
    expect(last_work.cache_hit && pinned.messages.front().content->text == "second-old" &&
        pinned.commit_generation == initial.commit_generation, "old frontier hits frozen content after correction");
    const auto latest = cached.read_current(access(), conversation());
    expect(!last_work.cache_hit && latest.messages[1].content->text == "second-new", "new generation misses cache");
    const auto rebuilt = cached.read_current(access(), conversation(), page, initial.continuation);
    same_page(rebuilt, pinned);
    expect(!last_work.cache_hit, "one-entry eviction reconstructs the exact old frontier");
    same_page(cached.read_current(access(), conversation(), page, initial.continuation), pinned);
    expect(last_work.cache_hit, "reconstructed old frontier is reusable");
    auto changed_policy = access();
    changed_policy.policy_binding = "changed-policy";
    expect(cached.read_current(changed_policy, conversation(), page, initial.continuation).status ==
        am::ConversationReadStatus::InvalidContinuation, "cache cannot grant changed-policy token reuse");
    auto denied = access();
    denied.scope = am::ScopeId{"foreign-scope"};
    const auto hidden = cached.read_current(denied, conversation());
    expect(hidden.status == am::ConversationReadStatus::NotFound && hidden.messages.empty() &&
        !hidden.commit_generation && !hidden.decoded_bytes, "cache hit cannot bypass fresh scope authorization");
    auto empty_policy = access();
    empty_policy.policy_binding.clear();
    expect(cached.read_current(empty_policy, conversation()).status == am::ConversationReadStatus::Denied,
        "invalid access is denied before cache access");
    static_cast<void>(cached.read_current(changed_policy, conversation()));
    expect(!last_work.cache_hit, "policy binding is part of the exact cache key");
    static_cast<void>(cached.read_current(access(), conversation()));
    expect(!last_work.cache_hit, "switching policy evicts the single prior key");
    cd::MdbxConversationDurable reopened(fixture.options(), hooks());
    expect(reopened.read_current(access(), conversation(), page, initial.continuation).status ==
        am::ConversationReadStatus::InvalidContinuation, "tokens do not own cache or survive instance recreation");
    const auto history = cached.read_history(access(), conversation(), page);
    expect(history.continuation && cached.read_current(access(), conversation(), page, history.continuation).status ==
        am::ConversationReadStatus::InvalidContinuation, "wrong-view token cannot access cached state");
    static_cast<void>(first);
}

void output_limits_and_complete_input_before_cache() {
    Fixture fixture;
    cd::MdbxConversationDurable baseline(fixture.options(true));
    create(baseline);
    admit(baseline, observation(1));
    admit(baseline, observation(2));
    auto options = fixture.options();
    options.max_current_cache_bytes = kMiB;
    cd::MdbxConversationDurable cached(options, hooks());
    am::ConversationReadLimits short_input;
    short_input.max_visited_records = 1;
    auto incomplete = cached.read_current(access(), conversation(), short_input);
    expect(incomplete.status == am::ConversationReadStatus::BudgetExhausted && incomplete.messages.empty() &&
        !last_work.cached_live_bytes, "incomplete fold cannot populate cache or expose Current");
    same_page(cached.read_current(access(), conversation()), baseline.read_current(access(), conversation()));
    expect(!last_work.cache_hit, "retry fully folds after input-budget refusal");
    am::ConversationReadLimits output;
    output.max_items = 0;
    same_page(cached.read_current(access(), conversation(), output), baseline.read_current(access(), conversation(), output));
    output.max_items = 1;
    output.max_output_bytes = 0;
    const auto oversized = cached.read_current(access(), conversation(), output);
    same_page(oversized, baseline.read_current(access(), conversation(), output));
    expect(oversized.status == am::ConversationReadStatus::OversizedItem && oversized.continuation,
        "cache preserves first-item oversized semantics");
    output.max_output_bytes = kMiB;
    const auto retry = cached.read_current(access(), conversation(), output, oversized.continuation);
    expect(last_work.cache_hit && retry.messages.front().origin.entry == am::EntryId{std::uint64_t{1}},
        "oversized continuation does not skip an item");

    // A cached page must be sized from admitted folds, never the caller's
    // item limit alone. A one-byte shortage stops before the second item.
    const auto full = baseline.read_current(access(), conversation());
    output.max_items = 64;
    output.max_output_bytes = full.output_bytes;
    same_page(cached.read_current(access(), conversation(), output), full);
    expect(last_work.cache_hit && full.messages.size() == 2 && full.output_bytes > retry.output_bytes,
        "exact cached output admits the complete page");
    --output.max_output_bytes;
    const auto prefix = cached.read_current(access(), conversation(), output);
    same_page(prefix, baseline.read_current(access(), conversation(), output));
    expect(last_work.cache_hit && prefix.status == am::ConversationReadStatus::Partial &&
        prefix.continuation && prefix.messages.size() == 1 && prefix.output_bytes == retry.output_bytes,
        "cached output stops at the last complete item");
    output.max_output_bytes = full.output_bytes - prefix.output_bytes;
    const auto tail = cached.read_current(access(), conversation(), output, prefix.continuation);
    expect(last_work.cache_hit && tail.status == am::ConversationReadStatus::Complete &&
        tail.messages.size() == 1 && tail.messages.front().origin == full.messages.back().origin &&
        tail.output_bytes == output.max_output_bytes && !tail.continuation,
        "the exact remaining budget resumes at the second item");
}

void source_state_prefixes_and_exact_content_are_cached_losslessly() {
    Fixture fixture;
    cd::MdbxConversationDurable baseline(fixture.options(true));
    create(baseline);
    auto options = fixture.options();
    options.max_current_cache_bytes = kMiB;
    cd::MdbxConversationDurable cached(options, hooks());
    const auto check_prefix = [&] {
        const auto expected = baseline.read_current(access(), conversation());
        same_page(cached.read_current(access(), conversation()), expected);
        same_page(cached.read_current(access(), conversation()), expected);
        expect(last_work.cache_hit, "every completed source-state prefix can be reused");
    };
    const auto original = admit(baseline, observation(1, "original"));
    check_prefix();
    auto edit = observation(2);
    edit.payload = am::ConversationEdited{original, {std::string{"edited"}, {am::ArtifactBindingId{"immutable-output"}}}};
    const auto edited = admit(baseline, edit);
    check_prefix();
    auto deletion = observation(3);
    deletion.payload = am::ConversationTombstoned{edited};
    const auto deleted = admit(baseline, deletion);
    check_prefix();
    auto restore = observation(4);
    restore.payload = am::ConversationRestored{deleted, original};
    const auto restored = admit(baseline, restore);
    check_prefix();
    auto second_deletion = observation(5);
    second_deletion.payload = am::ConversationTombstoned{restored};
    const auto second_deleted = admit(baseline, second_deletion);
    auto second_restore = observation(6);
    second_restore.payload = am::ConversationRestored{second_deleted, restored};
    const auto second_restored = admit(baseline, second_restore);
    check_prefix();
    auto correction = am::copy_conversation_envelope(baseline.read_exact(access(), original).records.front().envelope);
    correction.metadata.ref.revision = am::EventRevision{std::uint64_t{2}};
    std::get<am::ConversationSnapshotObserved>(std::get<am::ConversationPayload>(correction.payload)).content.text = "corrected-original";
    expect(baseline.correct(access(), correction, original.revision, "source-representation").status ==
        am::ConversationWriteStatus::Applied, "historical representation corrected after Restore");
    check_prefix();
    const auto frozen = cached.read_current(access(), conversation());
    expect(frozen.messages.front().state == second_restored && frozen.messages.front().content_ref == original &&
        frozen.messages.front().content->text == "original", "cached Restore-to-Restore freezes the exact old content");
    auto sibling = observation(7);
    sibling.payload = am::ConversationEdited{original, {std::string{"sibling"}, {}}};
    admit(baseline, sibling);
    check_prefix();
    const auto ambiguous = cached.read_current(access(), conversation());
    expect(ambiguous.messages.front().status == am::ConversationMessageState::Ambiguous &&
        !ambiguous.messages.front().content, "cached sibling ambiguity never selects a branch");
}

void restore_edit_across_growth_and_correction() {
    Fixture fixture;
    cd::MdbxConversationDurable store(fixture.options(true));
    create(store);
    const auto root = admit(store, observation(1, "origin"));
    auto edit = observation(2);
    edit.payload = am::ConversationEdited{root, {std::string{"exact edit"}, {}}};
    const auto edited = admit(store, edit);
    for(std::uint64_t id = 3; id <= 32; ++id) admit(store, observation(id));

    auto deletion = observation(33);
    deletion.payload = am::ConversationTombstoned{edited};
    const auto deleted = admit(store, deletion);
    auto restore = observation(34);
    restore.payload = am::ConversationRestored{deleted, edited};
    const auto first_restore = admit(store, restore);
    for(std::uint64_t id = 35; id <= 64; ++id) admit(store, observation(id));
    auto another_deletion = observation(65);
    another_deletion.payload = am::ConversationTombstoned{first_restore};
    const auto deleted_again = admit(store, another_deletion);
    auto another_restore = observation(66);
    another_restore.payload = am::ConversationRestored{deleted_again, first_restore};
    const auto last_restore = admit(store, another_restore);

    am::ConversationReadLimits page;
    page.max_items = 1;
    const auto frozen = store.read_current(access(), conversation(), page);
    expect(frozen.status == am::ConversationReadStatus::Partial && frozen.messages.size() == 1 &&
        frozen.continuation && frozen.messages.front().origin == root &&
        frozen.messages.front().state == last_restore && frozen.messages.front().content_ref == edited &&
        frozen.messages.front().content && frozen.messages.front().content->text == "exact edit",
        "restore of restore names the original edit across intervening roots");
    auto correction = am::copy_conversation_envelope(store.read_exact(access(), edited).records.front().envelope);
    correction.metadata.ref.revision = am::EventRevision{std::uint64_t{2}};
    std::get<am::ConversationEdited>(std::get<am::ConversationPayload>(correction.payload)).replacement.text =
        "corrected representation";
    expect(store.correct(access(), correction, edited.revision, "edit-representation").status ==
        am::ConversationWriteStatus::Applied, "correct the retained edit");
    const auto after = store.read_current(access(), conversation(), page);
    expect(after.commit_generation > frozen.commit_generation && after.messages.size() == 1 &&
        after.messages.front().content_ref == edited && after.messages.front().content &&
        after.messages.front().content->text == "exact edit", "correction cannot retarget the restore");
    const auto pinned = store.read_current(access(), conversation(), page, frozen.continuation);
    expect(pinned.commit_generation == frozen.commit_generation && pinned.messages.size() == 1 &&
        pinned.messages.front().origin.entry == am::EntryId{std::uint64_t{3}},
        "old cursor skips non-root occurrences and stays on its frontier");
    expect(after.visited_records >= 66, "complete fold includes every occurrence");
    page.max_visited_records = after.visited_records - 1;
    const auto short_read = store.read_current(access(), conversation(), page);
    expect(short_read.status == am::ConversationReadStatus::BudgetExhausted && short_read.messages.empty(),
        "one missing input cannot expose a prefix");
    page.max_visited_records = after.visited_records;
    auto options = fixture.options();
    options.max_current_cache_bytes = kMiB;
    cd::MdbxConversationDurable cached(options, hooks());
    same_page(cached.read_current(access(), conversation(), page), after);
    same_page(cached.read_current(access(), conversation(), page), after);
    expect(last_work.cache_hit, "the admitted exact edit survives cache promotion");
}

void live_capacity_falls_back_without_skipping_output() {
    Fixture fixture;
    cd::MdbxConversationDurable writer(fixture.options(true));
    create(writer);
    for(std::uint64_t i = 1; i <= 32; ++i) admit(writer, observation(i, std::string(4096, 'r')));
    create(writer, conversation(2));
    auto other = observation(1);
    other.conversation = conversation(2);
    admit(writer, other);
    const auto expected = writer.read_current(access(), conversation());
    std::uint64_t low = 0, high = kMiB;
    while(low < high) {
        const auto middle = low + (high - low) / 2;
        auto options = fixture.options();
        options.max_live_bytes = middle;
        cd::MdbxConversationDurable bounded(options);
        if(bounded.read_current(access(), conversation()).status == am::ConversationReadStatus::Complete) high = middle;
        else low = middle + 1;
    }
    auto options = fixture.options();
    options.max_live_bytes = low;
    options.max_current_cache_bytes = kMiB;
    cd::MdbxConversationDurable cached(options, hooks());
    evict_on_report = &cached;
    did_evict_on_report = false;
    same_page(cached.read_current(access(), conversation()), expected);
    expect(did_evict_on_report && !evict_on_report,
        "competing reader evicts cache before attempt-local baseline retry");
    expect(!last_work.cache_hit && !last_work.cached_live_bytes && last_work.peak_live_bytes <= low,
        "cache/output overlap that exceeds live budget evicts and retries original seek using baseline");
    same_page(cached.read_current(access(), conversation()), expected);
}

void baseline_vector_growth_charges_old_and_new_storage() {
    Fixture fixture;
    cd::MdbxConversationDurable store(fixture.options(true), hooks());
    create(store);
    for(std::uint64_t i = 1; i <= 128; ++i) admit(store, observation(i));
    am::ConversationReadLimits limits;
    limits.max_items = 64;
    expect(store.read_current(access(), conversation(), limits).messages.size() == 64, "sixty-four baseline outputs");
    const auto smaller_peak = last_work.peak_live_bytes;
    limits.max_items = 65;
    expect(store.read_current(access(), conversation(), limits).messages.size() == 65, "sixty-five baseline outputs");
    // Growing 32->64 retains 96 slots transiently; growing 64->65 retains
    // 129. Charging only the retained capacity delta would increase by one.
    expect(last_work.peak_live_bytes >= smaller_peak + 32U * sizeof(am::ConversationMessageView),
        "baseline vector reallocation preflights simultaneously live old/new buffers");
}

void conversation_keys_concurrent_hits_and_owning_results() {
    Fixture fixture;
    auto options = fixture.options(true);
    options.max_current_cache_bytes = kMiB;
    auto cached = std::make_unique<cd::MdbxConversationDurable>(options, hooks());
    create(*cached);
    create(*cached, conversation(2));
    admit(*cached, observation(1, "first-conversation"));
    auto second = observation(2, "second-conversation");
    second.conversation = conversation(2);
    admit(*cached, second);
    static_cast<void>(cached->read_current(access(), conversation()));
    const auto different = cached->read_current(access(), conversation(2));
    expect(!last_work.cache_hit && different.messages.front().content->text == "second-conversation",
        "same generation in different conversations cannot alias");
    const auto expected = cached->read_current(access(), conversation());
    std::atomic<bool> success{true};
    std::vector<std::thread> readers;
    for(int i = 0; i < 4; ++i) readers.emplace_back([&] {
        try {
            for(int j = 0; j < 20; ++j) {
                same_page(cached->read_current(access(), conversation()), expected);
                if(!last_work.cache_hit) success = false;
            }
        } catch(...) { success = false; }
    });
    for(auto& reader : readers) reader.join();
    expect(success.load(), "concurrent callers share one bounded immutable cache safely");
    auto owning = cached->read_current(access(), conversation());
    cached.reset();
    same_page(owning, expected);
}

void profile_is_revalidated_before_cache_hit() {
    Fixture fixture;
    auto options = fixture.options(true);
    options.max_current_cache_bytes = kMiB;
    cd::MdbxConversationDurable cached(options, hooks());
    create(cached);
    admit(cached, observation(1));
    static_cast<void>(cached.read_current(access(), conversation()));
    {
        auto txn = fixture.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
        MDBX_dbi meta{};
        checked(mdbx_dbi_open(txn.handle(), "agent_memory_conversation_meta_v1", MDBX_DB_DEFAULTS, &meta));
        const auto key_bytes = cd::encode_profile_key();
        MDBX_val key{const_cast<std::uint8_t*>(key_bytes.data()), key_bytes.size()}, value{};
        checked(mdbx_get(txn.handle(), meta, &key, &value));
        auto profile = cd::decode_profile_value({static_cast<const std::uint8_t*>(value.iov_base), value.iov_len});
        profile.incarnation[0] ^= 1;
        const auto body = cd::encode_profile(profile);
        const auto wrapped = cd::wrap_value(profile, cd::TableKind::Metadata, {key_bytes.data(), key_bytes.size()},
            {body.data(), body.size()});
        value = {const_cast<std::uint8_t*>(wrapped.data()), wrapped.size()};
        checked(mdbx_put(txn.handle(), meta, &key, &value, MDBX_UPSERT));
        txn.commit();
    }
    try { static_cast<void>(cached.read_current(access(), conversation())); }
    catch(const cd::CodecError& error) {
        expect(error.code() == cd::CodecCode::UnsupportedSchema, "incarnation replacement remains unsupported");
        return;
    }
    throw std::runtime_error("cached result must not hide fresh profile replacement");
}

void allocation_failure_keeps_cached_views_immutable_and_retryable() {
#if defined(_MSC_VER) && _ITERATOR_DEBUG_LEVEL > 0
    std::cerr << "SKIP cache allocation sweep: MSVC checked STL allocation paths are not bounded by this fixture\n";
    return;
#else
    Fixture fixture;
    auto options = fixture.options(true);
    options.max_current_cache_bytes = kMiB;
    cd::MdbxConversationDurable cached(options, hooks());
    create(cached);
    auto input = observation(1, std::string(8192, 'c'));
    input.source.adapter_recipe = std::string(128, 'r');
    input.source.event->provider = std::string(64, 'p');
    input.source.event->parent_key = am::ExternalObjectKey{std::string(128, 'p')};
    input.source.event->object_key = am::ExternalObjectKey{std::vector<am::ExternalIdentityComponent>{
        {"record", std::string(128, 'k')}, {"sequence", std::uint64_t{1}}}};
    admit(cached, input);
    const auto expected = cached.read_current(access(), conversation());
    allocation_probe::count = 0;
    allocation_probe::fail_at = std::numeric_limits<std::size_t>::max();
    allocation_probe::enabled = true;
    try { static_cast<void>(cached.read_current(access(), conversation())); }
    catch(...) { allocation_probe::enabled = false; throw; }
    allocation_probe::enabled = false;
    const auto allocations = allocation_probe::count;
    expect(allocations && allocations < 512, "finite cache-hit allocation sweep");
    for(std::size_t ordinal = 0; ordinal < allocations; ++ordinal) {
        allocation_probe::count = 0;
        allocation_probe::fail_at = ordinal;
        allocation_probe::enabled = true;
        bool failed = false;
        try { static_cast<void>(cached.read_current(access(), conversation())); }
        catch(const std::bad_alloc&) { failed = true; }
        catch(...) { allocation_probe::enabled = false; throw; }
        allocation_probe::enabled = false;
        expect(failed, "every measured cache-hit allocation failure propagates safely");
        same_page(cached.read_current(access(), conversation()), expected);
        expect(last_work.cache_hit, "failed owning-result copy cannot mutate or invalidate cached views");
    }
    std::cout << "cache_hit_allocation_ordinals=" << allocations << '\n';
#endif
}
void phase_diagnostics_are_opt_in_and_preserve_pages() {
    Fixture fixture;
    auto options = fixture.options(true);
    options.max_current_cache_bytes = kMiB;
    cd::MdbxConversationDurable baseline(options, hooks());
    create(baseline);
    const auto root = admit(baseline, observation(1));
    auto edit = observation(2);
    edit.payload = am::ConversationEdited{root, {"replacement", {}}};
    admit(baseline, edit);
    const auto expected = baseline.read_current(access(), conversation());
    expect(last_work.phase_clock_reads == 0, "default path must not sample phase clocks");
    for(const auto duration : last_work.phase_nanoseconds)
        expect(duration == 0, "default path must not report phase timing");
    auto profiled_hooks = hooks();
    profiled_hooks.profile_current_phases = true;
    cd::MdbxConversationDurable profiled(options, profiled_hooks);
    same_page(profiled.read_current(access(), conversation()), expected);
    expect(last_work.frame_decodes == 2 && last_work.phase_clock_reads > 2 && !last_work.cache_hit,
        "profiled miss retains full decode work");
    expect(last_work.physical_rows == 6 && last_work.digest_calls == 4,
        "Current visits each selected revision and generation once, retaining both digests");
    expect(last_work.phase_nanoseconds[static_cast<std::size_t>(cd::CurrentReadPhase::RevisionGet)] == 0 &&
        last_work.phase_nanoseconds[static_cast<std::size_t>(cd::CurrentReadPhase::FrameCopy)] == 0,
        "Current borrows cursor frames without duplicate gets or intermediate owning frame copies");
    std::uint64_t total = 0;
    for(const auto duration : last_work.phase_nanoseconds) total += duration;
    expect(total > 0 && total <= last_work.transaction_nanoseconds, "diagnostic phases are exclusive");
    same_page(profiled.read_current(access(), conversation()), expected);
    expect(last_work.cache_hit && !last_work.frame_decodes && last_work.phase_clock_reads > 2,
        "profiled hit does not decode frames");
    expect(last_work.physical_rows == 2 && last_work.digest_calls == 0,
        "profiled hit charges profile and metadata without counting event digests");
}
} // namespace

int main(int argc, char** argv) {
    try {
        const auto run = [&](const char* name, void (*test)()) {
            if(argc == 1 || (argc == 2 && std::string{argv[1]} == name)) {
                std::cerr << "Current cache case: " << name << std::endl;
                test();
            }
        };
        run("default", disabled_default_and_bounded_hits);
        run("frontier", frontier_correction_eviction_and_read_authority);
        run("limits", output_limits_and_complete_input_before_cache);
        run("source", source_state_prefixes_and_exact_content_are_cached_losslessly);
        run("growth", restore_edit_across_growth_and_correction);
        run("fallback", live_capacity_falls_back_without_skipping_output);
        run("vector", baseline_vector_growth_charges_old_and_new_storage);
        run("concurrent", conversation_keys_concurrent_hits_and_owning_results);
        run("profile", profile_is_revalidated_before_cache_hit);
        run("allocation", allocation_failure_keeps_cached_views_immutable_and_retryable);
        run("phases", phase_diagnostics_are_opt_in_and_preserve_pages);
        std::cout << "Bounded immutable Current cache tests passed\n";
        return 0;
    } catch(const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
