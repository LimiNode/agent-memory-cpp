#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxConversationEpisodeMemory.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxConversationImportSink.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitTypedStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxProjectionStore.hpp>
#include <mdbx_containers/KeyValueTable.hpp>
#include <mdbx_containers/common.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>

namespace {
namespace am = agent_memory;
namespace ex = am::experimental;
using State = ex::EpisodeReadStatus;
using Search = ex::EpisodeSearchStatus;

const am::ConversationStoreAccess access{am::ScopeId{"episode-scope"}, "episode-test-policy"};
const am::ConversationRef conversation{"episode-test", am::ConversationId{std::uint64_t{1}}};
constexpr std::uint64_t kMapUpper = 64U * 1024U * 1024U;
constexpr std::uint64_t kMapGrowth = 1024U * 1024U;
constexpr char kPrefix[] = "episode_memory";

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

bool complete_empty(const ex::ConversationEpisodeSearchResult& result) {
    return result.status == Search::Complete && result.hits.empty();
}

bool unavailable(const ex::ConversationEpisodeSearchResult& result) {
    return result.status == Search::Unavailable && result.hits.empty();
}

/// A bound dependency disappears after publication. This is not a missing candidate.
class MissingRequiredSource final : public am::IConversationHistory {
public:
    MissingRequiredSource(const am::IConversationHistory& source, am::EntryRef target, bool fold)
        : m_source(source), m_target(std::move(target)), m_fold(fold) {}
    am::ConversationReadResult read_exact(const am::ConversationStoreAccess& request_access,
        const am::EntryRef& ref, const am::ConversationReadLimits& limits) const override {
        auto result = m_source.read_exact(request_access, ref, limits);
        if(!m_fold && ref == m_target && result.status == am::ConversationReadStatus::Complete) {
            result.status = am::ConversationReadStatus::NotFound;
            result.records.clear();
        }
        return result;
    }
    am::ConversationReadResult read_history(const am::ConversationStoreAccess& request_access,
        const am::ConversationRef& ref, const am::ConversationReadLimits& limits,
        const std::optional<am::ConversationContinuation>& continuation) const override {
        return m_source.read_history(request_access, ref, limits, continuation);
    }
    am::ConversationReadResult read_current(const am::ConversationStoreAccess& request_access,
        const am::ConversationRef& ref, const am::ConversationReadLimits& limits,
        const std::optional<am::ConversationContinuation>& continuation) const override {
        auto result = m_source.read_current(request_access, ref, limits, continuation);
        if(m_fold && ref == m_target.conversation && result.status == am::ConversationReadStatus::Complete) {
            result.status = am::ConversationReadStatus::NotFound;
            result.messages.clear();
            result.continuation.reset();
        }
        return result;
    }
private:
    const am::IConversationHistory& m_source;
    const am::EntryRef m_target;
    const bool m_fold;
};

void add_usage(ex::ConversationEpisodeSourceLimits& total, const am::ConversationReadResult& result, std::size_t count) {
    require(result.status == am::ConversationReadStatus::Complete && !result.continuation,
        "could not measure charges for complete source evidence");
    total.max_visited_records += count * result.visited_records;
    total.max_decoded_bytes += count * result.decoded_bytes;
    total.max_output_bytes += count * result.output_bytes;
}

struct Scratch final {
    std::filesystem::path directory;
    Scratch() {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned i = 0; i != 64; ++i) {
            const auto candidate = std::filesystem::temp_directory_path() /
                ("am-searchable-episode-" + std::to_string(nonce) + "-" + std::to_string(i));
            if (std::filesystem::create_directory(candidate)) { directory = candidate; return; }
        }
        throw std::runtime_error("cannot create scratch environment");
    }
    ~Scratch() {
        std::error_code ignored;
        std::filesystem::remove(directory / "episode.mdbx", ignored);
        std::filesystem::remove(directory / "episode.mdbx-lck", ignored);
        std::filesystem::remove(directory, ignored);
    }
};

std::shared_ptr<am::MdbxStorageContext> open_episode_db(const std::filesystem::path& path) {
    mdbxc::Config config;
    config.pathname = path.string();
    config.no_subdir = true;
    config.relative_to_exe = false;
    config.page_size = 4096;
    config.max_dbs = 32;
    config.size_upper = kMapUpper;
    config.growth_step = kMapGrowth;
    return am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
}

std::shared_ptr<am::MdbxStorageContext> context(const Scratch& scratch) {
    return open_episode_db(scratch.directory / "episode.mdbx");
}
am::ConversationSourceObservation observation(std::string id, std::string text = {}) {
    am::ConversationSourceObservation result;
    result.conversation = conversation;
    result.scope = access.scope;
    result.producer = "episode-fixture";
    result.source.identity = am::ConversationSourceIdentity::ExternalEvent;
    result.source.event = am::ExternalObjectRef{"fixture", "local", "episode", "message", std::nullopt,
        am::ExternalObjectKey{id}};
    result.source.revision = am::SourceRevisionId{"transcript-revision-1"};
    result.source.adapter_recipe = "episode-fixture-v1";
    result.source.evidence = {am::ArtifactBindingId{"retained-transcript"}, std::move(id)};
    result.payload = am::ConversationSourceMessage{am::ConversationSourceMessageKind::Created, {std::move(text), {}}};
    return result;
}

am::EntryRef admit(am::IConversationImportSink& sink, am::ConversationSourceObservation source) {
    const auto result = sink.import_observation(access, source);
    require(result.status == am::ConversationWriteStatus::Applied && result.ref, "source admission failed");
    return *result.ref;
}

void check() {
    const Scratch scratch;
    am::ConversationDurableProfileOptions profile{
        "episode-test", {16, 128, 8, 1024U * 1024U, 128, 1024U * 1024U}, kMapUpper, kMapGrowth};
    profile.other_profile_peak_dbis = 7; // Five typed-unit tables, one projection and one derived-publication table.
    am::KnowledgeUnitId original;
    am::EntryRef first, second;
    {
        auto env = context(scratch);
        auto sink = am::create_mdbx_conversation_import_sink(env, profile);
        require(sink->create_conversation(access, conversation).status == am::ConversationWriteStatus::Applied,
            "conversation creation failed");
        first = admit(*sink, observation("first", "Orbit analysis"));
        second = admit(*sink, observation("second", "Calibration complete"));
        ex::MdbxConversationEpisodeMemory memory(env, kPrefix);
        original = memory.publish(sink->history(), access, conversation, {first.entry, second.entry});
        require(memory.publish(sink->history(), access, conversation, {first.entry, second.entry}) == original,
            "equal source evidence did not reuse the unit");
        const auto reversed = memory.publish(sink->history(), access, conversation, {second.entry, first.entry});
        require(reversed != original,
            "reordered dependencies deduplicated to the same unit");

        am::MdbxProjectionStoreOptions projection_options;
        projection_options.context = env;
        projection_options.table_prefix = kPrefix;
        am::MdbxProjectionStore projection(projection_options);
        require(projection.delete_revision(access.scope, reversed, am::ProjectionKind::Summary, 1),
            "fixture did not remove the exact projection");
        for (const bool historical : {false, true}) {
            const auto incomplete = memory.inspect(sink->history(), access, reversed, historical);
            require(incomplete.status == State::Unavailable && !incomplete.hit,
                "published episode without its projection looked stale or absent");
        }
        for (const auto& candidates : {std::vector{reversed}, std::vector{original, reversed},
                                       std::vector{reversed, original}})
            require(unavailable(memory.search(sink->history(), access, candidates, "orbit")),
                "incomplete destination yielded complete or partial results");
    }
    {
        auto env = context(scratch);
        auto sink = am::open_mdbx_conversation_import_sink(env, profile);
        ex::MdbxConversationEpisodeMemory memory(env, kPrefix);
        auto query = [&](std::string_view text) { return memory.search(sink->history(), access, {original}, text); };
        const auto result = query("CALIBRATION orbit");
        const auto& hits = result.hits;
        require(result.status == Search::Complete && hits.size() == 1 &&
            hits.front().unit == original && hits.front().revision == 1 &&
            hits.front().body == "Orbit analysis\nCalibration complete" && hits.front().sources.size() == 2 &&
            hits.front().sources[0].content == first && hits.front().sources[0].state == first &&
            hits.front().sources[1].content == second && hits.front().sources[1].state == second,
            "reopened consumer did not return ordered exact evidence");
        require(complete_empty(query("unmatched")), "nonmatching query did not complete without hits");
        const am::ConversationStoreAccess foreign{am::ScopeId{"elsewhere"}, "policy"};
        require(memory.inspect(sink->history(), foreign, original).status == State::Denied &&
            complete_empty(memory.search(sink->history(), foreign, {original}, "orbit")),
            "foreign scope obtained episode evidence");
        const am::KnowledgeUnitId missing{999};
        require(memory.inspect(sink->history(), access, missing).status == State::NotFound &&
            complete_empty(memory.search(sink->history(), access, {missing}, "orbit")),
            "absent candidate did not complete without hits");
        const auto present_and_missing = memory.search(sink->history(), access, {original, missing}, "orbit");
        require(present_and_missing.status == Search::Complete && present_and_missing.hits.size() == 1,
            "absent candidate refused a verifiable hit");

        const am::ConversationRef crowded{"episode-test", am::ConversationId{std::uint64_t{2}}};
        require(sink->create_conversation(access, crowded).status == am::ConversationWriteStatus::Applied,
            "secondary conversation creation failed");
        const auto add_crowded_message = [&](unsigned i) {
            auto source = observation("crowded-" + std::to_string(i), "Orbit note");
            source.conversation = crowded;
            return admit(*sink, std::move(source));
        };
        const auto crowded_ref = add_crowded_message(0);
        const auto crowded_unit = memory.publish(sink->history(), access, crowded, {crowded_ref.entry});
        for(const bool fold : {false, true}) {
            const MissingRequiredSource missing_source(sink->history(), first, fold);
            for(const auto& candidates : {std::vector{original, crowded_unit}, std::vector{crowded_unit, original}})
                require(unavailable(memory.search(missing_source, access, candidates, "orbit")),
                    "missing required source evidence became successful absence or partial hits");
            const auto historical = memory.inspect(missing_source, access, original, true);
            require(historical.status == (fold ? State::Historical : State::Unavailable),
                "historical exact evidence was confused with the availability of fresh Current");
        }
        for (unsigned i = 1; i < 64; ++i) static_cast<void>(add_crowded_message(i));
        const am::ConversationReadLimits fold_limit{64, 512U * 1024U, 2048, 8U * 1024U * 1024U};
        const auto at_cap = sink->history().read_current(access, crowded, fold_limit);
        require(at_cap.status == am::ConversationReadStatus::Complete && at_cap.messages.size() == 64 &&
            !at_cap.continuation && memory.inspect(sink->history(), access, crowded_unit).status == State::Current,
            "episode must be verifiable with exactly 64 live messages");

        ex::ConversationEpisodeSourceLimits combined{0, 0, 0};
        const auto& history = sink->history();
        add_usage(combined, history.read_current(access, conversation, fold_limit), 1);
        const auto chosen = history.read_current_roots(access, crowded, {crowded_ref.entry}, fold_limit);
        require(chosen.visited_records == at_cap.visited_records && chosen.decoded_bytes == at_cap.decoded_bytes &&
            chosen.output_bytes == 3 * history.read_exact(access, crowded_ref).output_bytes &&
            chosen.output_bytes < at_cap.output_bytes,
            "selected Current must charge all inputs but only the requested output");
        add_usage(combined, chosen, 1);
        // Each live creation plays both content and state roles. Search reads both
        // roles during retained validation and again after the fresh Current fold.
        for (const auto& ref : {first, second, crowded_ref}) {
            const auto exact = history.read_exact(access, ref, {1, 128U * 1024U, 1, 128U * 1024U});
            require(exact.records.size() == 1, "wrong exact source charge fixture");
            add_usage(combined, exact, 4);
        }
        require(combined.max_visited_records != 0 && combined.max_decoded_bytes != 0 &&
            combined.max_output_bytes != 0, "combined budget fixture must charge all three dimensions");
        const auto forwards = memory.search(history, access, {original, original, crowded_unit}, "orbit", combined);
        const auto backwards = memory.search(history, access, {crowded_unit, original}, "orbit", combined);
        require(forwards.status == Search::Complete && forwards.hits.size() == 2 &&
            forwards.hits[0].unit == original && forwards.hits[1].unit == crowded_unit &&
            backwards.status == Search::Complete && backwards.hits.size() == 2 &&
            backwards.hits[0].unit == crowded_unit && backwards.hits[1].unit == original,
            "exact combined source budget must admit both hits in candidate order without charging duplicates");
        for (const auto dimension : {&ex::ConversationEpisodeSourceLimits::max_visited_records,
             &ex::ConversationEpisodeSourceLimits::max_decoded_bytes, &ex::ConversationEpisodeSourceLimits::max_output_bytes}) {
            auto short_budget = combined;
            --(short_budget.*dimension);
            for (const auto id : {original, crowded_unit}) {
                const auto alone = memory.search(history, access, {id}, "orbit", short_budget);
                require(alone.status == Search::Complete && alone.hits.size() == 1,
                    "each candidate must fit independently before testing combined exhaustion");
            }
            require(unavailable(memory.search(history, access, {original, crowded_unit}, "orbit", short_budget)) &&
                unavailable(memory.search(history, access, {crowded_unit, original}, "orbit", short_budget)),
                "combined source exhaustion must discard provisional hits in either candidate order");
        }
        require(unavailable(memory.search(history, access, {original}, "orbit", {0, 0, 0})) &&
            complete_empty(memory.search(history, access, {missing}, "orbit", {0, 0, 0})),
            "zero source allowance must refuse required evidence but not a destination-only miss");

        // Measure each complete path independently, then prove a single shared
        // allowance admits their sum but not sum-minus-one in either order.
        ex::ConversationEpisodeReadLimits operation_sum{0, 0, 0};
        for(const auto dimension : {&ex::ConversationEpisodeReadLimits::max_visited_records,
             &ex::ConversationEpisodeReadLimits::max_decoded_bytes, &ex::ConversationEpisodeReadLimits::max_output_bytes}) {
            for(const auto id : {original, crowded_unit}) {
                ex::ConversationEpisodeReadLimits generous;
                std::size_t lo = 0, hi = generous.*dimension;
                while(lo < hi) {
                    const auto mid = lo + (hi - lo) / 2;
                    auto limited = generous;
                    limited.*dimension = mid;
                    const auto found = memory.search(history, access, {id}, "orbit", {}, limited);
                    if(found.status == Search::Complete && found.hits.size() == 1) hi = mid;
                    else { require(unavailable(found), "boundary search returned inconsistent evidence"); lo = mid + 1; }
                }
                operation_sum.*dimension += lo;
            }
        }
        require(operation_sum.max_visited_records > combined.max_visited_records &&
            operation_sum.max_decoded_bytes > combined.max_decoded_bytes &&
            operation_sum.max_output_bytes > combined.max_output_bytes,
            "whole-operation allowance did not include destination metadata");
        const auto all_fit = memory.search(history, access, {original, original, crowded_unit}, "orbit", {}, operation_sum);
        require(all_fit.status == Search::Complete && all_fit.hits.size() == 2,
            "exact combined source/destination allowance refused complete evidence");
        for(const auto dimension : {&ex::ConversationEpisodeReadLimits::max_visited_records,
             &ex::ConversationEpisodeReadLimits::max_decoded_bytes, &ex::ConversationEpisodeReadLimits::max_output_bytes}) {
            auto short_limit = operation_sum;
            --(short_limit.*dimension);
            require(unavailable(memory.search(history, access, {original, crowded_unit}, "orbit", {}, short_limit)) &&
                unavailable(memory.search(history, access, {crowded_unit, original}, "orbit", {}, short_limit)),
                "source/destination aggregate exhaustion leaked provisional hits");
        }
        require(unavailable(memory.search(history, access, {missing}, "orbit", {}, {0, 0, 0})),
            "absence without even a destination lookup allowance became Complete");

        const auto last = add_crowded_message(64);
        const auto beyond_cap = sink->history().read_current(access, crowded, fold_limit);
        require(beyond_cap.status == am::ConversationReadStatus::Partial && beyond_cap.continuation &&
            memory.inspect(sink->history(), access, crowded_unit).status == State::Current &&
            memory.publish(history, access, crowded, {crowded_ref.entry}) == crowded_unit,
            "pagination of unrelated messages invalidated a selected live root");
        const auto full_fold = sink->history().read_current(access, crowded, {65, 512U * 1024U, 2048, 8U * 1024U * 1024U});
        require(full_fold.status == am::ConversationReadStatus::Complete && full_fold.messages.size() == 65,
            "the boundary fixture must have 65 actual live messages");
        const auto tail_unit = memory.publish(history, access, crowded, {last.entry});
        require(memory.inspect(history, access, tail_unit).status == State::Current,
            "a live root outside the first page was not selectable");
        const MissingRequiredSource page_only(history, last, false);
        for (const auto& candidates : {std::vector{crowded_unit}, std::vector{original, crowded_unit},
                                       std::vector{crowded_unit, original}}) {
            const auto selected = memory.search(history, access, candidates, "orbit");
            require(selected.status == Search::Complete && selected.hits.size() == candidates.size(),
                "selected roots lost a verifiable hit");
            require(unavailable(memory.search(page_only, access, candidates, "orbit")),
                "fallback trusted an incomplete ordinary page");
        }
        static_cast<void>(admit(*sink, observation("third", "Unrelated task")));
        const auto still_current = query("calibration");
        require(still_current.status == Search::Complete && still_current.hits.size() == 1 &&
            memory.publish(sink->history(), access, conversation, {first.entry, second.entry}) == original,
            "unrelated message advanced episode identity or invalidated the episode");

        auto envelope = sink->history().read_exact(access, first).records.at(0).envelope;
        envelope.metadata.ref.revision = am::EventRevision{std::uint64_t{2}};
        envelope.payload = am::ConversationPayload{am::ConversationMessageCreated{{std::string{"Lunar analysis"}, {}}}};
        const auto corrected = sink->correct(access, envelope, first.revision, "fixture");
        require(corrected.status == am::ConversationWriteStatus::Applied && corrected.ref,
            "correction failed");
        const auto stale = memory.inspect(sink->history(), access, original);
        const auto historical = memory.inspect(sink->history(), access, original, true);
        require(stale.status == State::Stale && !stale.hit && complete_empty(query("orbit")) &&
            historical.status == State::Historical && historical.hit && historical.hit->sources[0].content == first,
            "correction did not distinguish historical evidence from current search");
        const auto replacement = memory.publish(sink->history(), access, conversation, {first.entry, second.entry});
        const auto replaced = memory.search(sink->history(), access, {original, replacement}, "lunar");
        require(replacement != original && replaced.status == Search::Complete && replaced.hits.size() == 1 &&
            replaced.hits.front().unit == replacement,
            "fresh corrective episode not independently searchable");

        auto tombstone = observation("delete");
        tombstone.payload = am::ConversationTombstoned{*corrected.ref};
        const auto gone = admit(*sink, std::move(tombstone));
        require(memory.inspect(sink->history(), access, replacement).status == State::Stale,
            "tombstone did not invalidate search eligibility");
        auto restore = observation("restore");
        restore.payload = am::ConversationRestored{gone, first};
        const auto restored = admit(*sink, std::move(restore));
        require(complete_empty(query("orbit")), "original state silently reactivated after Restore");
        const auto restored_unit = memory.publish(sink->history(), access, conversation, {first.entry, second.entry});
        const auto restored_result = memory.search(sink->history(), access, {restored_unit}, "orbit");
        const auto& restored_hits = restored_result.hits;
        require(restored_unit != original && restored_result.status == Search::Complete && restored_hits.size() == 1 &&
            restored_hits[0].sources[0].state == restored && restored_hits[0].sources[0].content == first,
            "Restore did not retain the separate source and observed state references");

        am::MdbxKnowledgeUnitTypedStoreOptions unit_options;
        unit_options.context = env;
        unit_options.table_prefix = kPrefix;
        am::MdbxKnowledgeUnitTypedStore units(unit_options);
        const auto canonical = units.find(restored_unit);
        require(canonical && canonical->kind == am::KnowledgeUnitKind::ConversationEpisode &&
            canonical->primary_text == restored_hits[0].body && canonical->sources.empty(),
            "episode was not stored as a canonical unit with separately typed provenance");
    }
}
void check_concurrent_roots(am::IConversationImportSink& sink, const am::EntryRef& root,
    const am::EntryRef& last, std::uint64_t generation) {
    // Each correction advances the commit and the first root's revision together.
    // Exercise the history primitive, not an unserialized multi-operation episode.
    const auto& history = sink.history();
    std::atomic<unsigned> ready{0};
    std::atomic<bool> start{false}, ok{true};
    const auto reader = [&] {
        ++ready;
        while(!start) std::this_thread::yield();
        try {
            for(unsigned pass = 0; pass != 12; ++pass) {
                const auto read = history.read_current_roots(access, conversation, {root.entry, last.entry});
                if(read.status != am::ConversationReadStatus::Complete || read.messages.size() != 2 ||
                    read.commit_generation < generation ||
                    read.messages[0].state.revision.value() != read.commit_generation - generation + 1 ||
                    read.messages[0].content_ref != read.messages[0].state ||
                    read.messages[1].status != am::ConversationMessageState::Ambiguous) ok = false;
            }
        } catch(...) { ok = false; }
    };
    auto change = history.read_exact(access, root).records.at(0).envelope;
    std::thread a(reader), b(reader);
    while(ready != 2) std::this_thread::yield();
    start = true;
    try {
        for(std::uint64_t revision = 2; revision <= 13; ++revision) {
            change.metadata.ref.revision = am::EventRevision{revision};
            change.payload = am::ConversationPayload{am::ConversationMessageCreated{
                {"revision " + std::to_string(revision), {}}}};
            if(sink.correct(access, change, am::EventRevision{revision - 1}, "overlap").status !=
                am::ConversationWriteStatus::Applied) ok = false;
        }
    } catch(...) { ok = false; }
    a.join();
    b.join();
    require(ok && history.read_current_roots(access, conversation, {root.entry}).commit_generation == generation + 12,
        "concurrent readers mixed generations or a writer failed");
}

void check_selected_roots(bool cached) {
    using Read = am::ConversationReadStatus;
    const Scratch scratch;
    am::ConversationDurableProfileOptions profile{
        "episode-test", {4, 5000, 64, 8U << 20, 5000, 8U << 20}, kMapUpper, kMapGrowth};
    profile.other_profile_peak_dbis = 7;
    if(cached) profile.max_current_cache_bytes = 16U << 20;
    const am::ConversationReadLimits budget{64, 512U * 1024U, 2048, 8U << 20};
    am::EntryRef first, last;
    am::KnowledgeUnitId original, pair;
    {
        auto env = context(scratch);
        auto sink = am::create_mdbx_conversation_import_sink(env, profile);
        require(sink->create_conversation(access, conversation).status == am::ConversationWriteStatus::Applied,
            "long conversation creation failed");
        const auto& history = sink->history();
        ex::MdbxConversationEpisodeMemory memory(env, kPrefix);
        for(unsigned n = 1; n <= 1024; ++n) {
            // The unselected bodies alone exceed the entire episode output allowance.
            last = admit(*sink, observation(std::to_string(n), n > 65 && n < 320
                ? std::string(2400, 'x') : "Orbit " + std::to_string(n)));
            if(n == 1) {
                first = last;
                original = memory.publish(history, access, conversation, {first.entry});
            }
            if(n != 64 && n != 65 && n != 341 && n != 342 && n != 512 && n != 1024) continue;
            const std::vector<am::EntryId> roots{last.entry, first.entry};
            auto short_input = budget;
            short_input.max_visited_records = n - 1;
            const auto incomplete = history.read_current_roots(access, conversation, {first.entry}, short_input);
            require(incomplete.status == Read::BudgetExhausted && incomplete.visited_records == n - 1 &&
                incomplete.messages.empty() && !incomplete.continuation, "early match hid incomplete input");
            const auto cold = history.read_current_roots(access, conversation, roots, budget);
            require(cold.status == Read::Complete && !cold.continuation && cold.messages.size() == 2 &&
                cold.messages[0].state == first && cold.messages[1].state == last && cold.visited_records == n,
                "selected roots did not share one complete cold fold");
            auto full_limits = budget;
            full_limits.max_items = 1024;
            full_limits.max_output_bytes = 8U << 20;
            const auto full = history.read_current(access, conversation, full_limits);
            require(full.status == Read::Complete && full.messages.size() == n && full.visited_records == n &&
                full.commit_generation == cold.commit_generation && full.decoded_bytes == cold.decoded_bytes &&
                full.messages.front().content_ref == cold.messages.front().content_ref &&
                full.messages.back().content_ref == cold.messages.back().content_ref &&
                (n < 341 || full.output_bytes > budget.max_output_bytes),
                "selective fold poisoned full cache or diverged from Current");
            const auto warm = history.read_current_roots(access, conversation, roots, budget);
            require(warm.status == Read::Complete && warm.messages.size() == 2 &&
                warm.messages[0].state == first && warm.messages[1].state == last &&
                warm.visited_records == (cached ? 0U : n) && warm.output_bytes == cold.output_bytes,
                "cache changed the selected result or its output charge");
            auto short_output = budget;
            short_output.max_output_bytes = cold.output_bytes - 1;
            const auto refused = history.read_current_roots(access, conversation, roots, short_output);
            require(refused.status == Read::BudgetExhausted && refused.messages.empty() && !refused.continuation,
                "an output limit leaked a partial selected set");
            short_output.max_output_bytes = 1;
            const auto oversized = history.read_current_roots(access, conversation, roots, short_output);
            require(oversized.status == Read::OversizedItem && oversized.messages.empty() && !oversized.continuation,
                "selected oversized view was skipped");
            pair = memory.publish(history, access, conversation, roots);
            const auto tail = memory.publish(history, access, conversation, {last.entry});
            const auto found = memory.search(history, access, {original, tail, pair}, "orbit");
            require(memory.publish(history, access, conversation, {first.entry}) == original &&
                memory.publish(history, access, conversation, roots) == pair &&
                memory.inspect(history, access, original).status == State::Current &&
                found.status == Search::Complete && found.hits.size() == 3 &&
                found.hits[2].body == "Orbit " + std::to_string(n) + "\nOrbit 1" &&
                found.hits[2].sources[0].content == last && found.hits[2].sources[1].content == first,
                "long conversation lost a live episode, input order or publication identity");
            std::cout << "roots=" << n << " cache=" << cached << " cold=" << cold.visited_records
                      << " warm=" << warm.visited_records << " selected_bytes=" << cold.output_bytes
                      << " full_bytes=" << full.output_bytes << " hits=" << found.hits.size() << std::endl;
        }
    }
    auto env = context(scratch);
    auto sink = am::open_mdbx_conversation_import_sink(env, profile);
    const auto& history = sink->history();
    ex::MdbxConversationEpisodeMemory memory(env, kPrefix);
    require(memory.inspect(history, access, pair).status == State::Current, "pair not current after reopen");
    const am::ConversationReadLimits half{512, 8U << 20, 2048, 8U << 20};
    const auto page = history.read_current(access, conversation, half);
    require(page.continuation && page.messages.size() == 512, "expected half-page snapshot");
    auto changed = history.read_exact(access, last).records.at(0).envelope;
    changed.metadata.ref.revision = am::EventRevision{std::uint64_t{2}};
    changed.payload = am::ConversationPayload{am::ConversationMessageCreated{{"Orbit revised", {}}}};
    const auto correction = sink->correct(access, changed, last.revision, "selected");
    require(correction.status == am::ConversationWriteStatus::Applied && correction.ref,
        "tail correction failed");
    const auto tail = history.read_current(access, conversation, half, page.continuation);
    const auto fresh = history.read_current_roots(access, conversation, {last.entry}, budget);
    require(tail.status == Read::Complete && tail.messages.size() == 512 &&
        tail.commit_generation == page.commit_generation && tail.messages.back().state == last &&
        fresh.commit_generation == correction.commit_generation && fresh.messages.at(0).state == *correction.ref &&
        memory.inspect(history, access, pair).status == State::Stale &&
        memory.inspect(history, access, pair, true).status == State::Historical,
        "selected fresh roots followed the pinned page or reactivated historical evidence");
    auto erase = observation("erase");
    erase.payload = am::ConversationTombstoned{*correction.ref};
    const auto removed = admit(*sink, std::move(erase));
    const auto deleted = history.read_current_roots(access, conversation, {last.entry}, budget);
    require(deleted.messages.at(0).status == am::ConversationMessageState::Deleted &&
        !deleted.messages[0].content && deleted.messages[0].state == removed, "selected tombstone ignored");
    auto restore = observation("restore");
    restore.payload = am::ConversationRestored{removed, last};
    const auto restored = admit(*sink, std::move(restore));
    const auto recovered = memory.publish(history, access, conversation, {last.entry});
    const auto restored_hit = memory.inspect(history, access, recovered);
    require(restored_hit.hit && restored_hit.hit->sources[0].state == restored &&
        restored_hit.hit->sources[0].content == last && restored_hit.hit->body == "Orbit 1024",
        "restore substituted the corrected revision for the retained revision");
    auto branch = observation("sibling");
    branch.payload = am::ConversationEdited{last, {"sibling", {}}};
    static_cast<void>(admit(*sink, std::move(branch)));
    const auto ambiguous = history.read_current_roots(access, conversation, {last.entry}, budget);
    require(ambiguous.messages.at(0).status == am::ConversationMessageState::Ambiguous &&
        !ambiguous.messages[0].content && !ambiguous.messages[0].content_ref &&
        memory.inspect(history, access, recovered).status == State::Stale &&
        memory.inspect(history, access, original).status == State::Current,
        "late branch silently selected a winner or affected another root");
    check_concurrent_roots(*sink, first, last, ambiguous.commit_generation);
    const auto after_change = memory.publish(history, access, conversation, {first.entry});
    require(memory.inspect(history, access, after_change).status == State::Current,
        "updated first root not current before the large-history test");
    if(!cached) return;

    // Both readers can use the same completed 4096-event history. Only this
    // fixture needs to commit it; caches belong to the sink, not the environment.
    for(unsigned i = 1028; i <= 4096; ++i)
        last = admit(*sink, observation(std::to_string(i), "Orbit large"));
    profile.max_current_cache_bytes = 0;
    const auto uncached = am::open_mdbx_conversation_import_sink(env, profile);
    const auto check_large = [&](const am::IConversationHistory& reader, bool cache_enabled) {
        const auto cold = reader.read_current_roots(access, conversation, {last.entry, first.entry}, budget);
        require(cold.status == Read::BudgetExhausted && cold.visited_records == budget.max_visited_records &&
            cold.messages.empty() && !cold.continuation &&
            memory.inspect(reader, access, after_change).status == State::Unavailable &&
            unavailable(memory.search(reader, access, {after_change}, "revision")),
            "4096-event cold read silently exceeded the fixed episode budget");
        const am::ConversationReadLimits oracle{4096, 8U << 20, 4097, 8U << 20};
        const auto full = reader.read_current(access, conversation, oracle);
        require(full.status == Read::Complete && full.visited_records == 4097 &&
            full.messages.back().state == last, "long oracle did not charge exact restore content");
        const auto retry = reader.read_current_roots(access, conversation, {last.entry, first.entry}, budget);
        require(cache_enabled ? retry.status == Read::Complete && retry.visited_records == 0 &&
                retry.messages.size() == 2 && retry.messages.back().state == last &&
                memory.inspect(reader, access, after_change).status == State::Current
            : retry.status == Read::BudgetExhausted && retry.messages.empty(),
            "4096-event retry did not distinguish an exact completed cache from the cold limit");
        std::cout << "events=4096 cache=" << cache_enabled << " cold=" << cold.visited_records
                  << " oracle=" << full.visited_records << " retry=" << retry.visited_records << std::endl;
    };
    check_large(history, true);
    check_large(uncached->history(), false);
}

template<class Key, class Value>
void print_table_bytes(const std::shared_ptr<am::MdbxStorageContext>& env, const char* suffix) {
    mdbxc::KeyValueTable<Key, Value> table(env->connection(), std::string(kPrefix) + "_" + suffix);
    std::vector<std::pair<Key, Value>> rows;
    table.load(rows);
    require(!rows.empty(), "compatibility fixture missing expected rows");
    const auto frame = [](am::Sha256Accumulator& hasher, const auto& input) {
        std::string_view bytes;
        if constexpr (std::is_same_v<std::decay_t<decltype(input)>, std::string>) bytes = input;
        else bytes = {reinterpret_cast<const char*>(&input), sizeof(input)};
        hasher.update(std::to_string(bytes.size()) + ":");
        hasher.update(bytes);
    };
    am::Sha256Accumulator hasher;
    for (const auto& pair : rows) {
        frame(hasher, pair.first);
        frame(hasher, pair.second);
    }
    constexpr char hex[] = "0123456789abcdef";
    std::cout << suffix << ' ' << rows.size() << ' ';
    for (const auto byte : hasher.finish()) std::cout << hex[byte >> 4U] << hex[byte & 15U];
    std::cout << '\n';
}

void check_replay_bytes(bool create, const std::filesystem::path& path) {
    const auto env = open_episode_db(path);
    am::ConversationDurableProfileOptions profile{
        "episode-test", {16, 128, 8, 1024U * 1024U, 128, 1024U * 1024U}, kMapUpper, kMapGrowth};
    profile.other_profile_peak_dbis = 7;
    auto sink = create ? am::create_mdbx_conversation_import_sink(env, profile)
                       : am::open_mdbx_conversation_import_sink(env, profile);
    const am::EntryId first{std::uint64_t{1}}, second{std::uint64_t{2}};
    if (create) {
        require(sink->create_conversation(access, conversation).status == am::ConversationWriteStatus::Applied,
            "compatibility fixture could not create the conversation");
        require(admit(*sink, observation("first", "Orbit analysis")).entry == first &&
            admit(*sink, observation("second", "Calibration complete")).entry == second,
            "compatibility fixture allocated different source identities");
    }
    ex::MdbxConversationEpisodeMemory memory(env, kPrefix);
    const auto id = memory.publish(sink->history(), access, conversation, {first, second});
    const auto found = memory.inspect(sink->history(), access, id);
    require(id.value() == 1 && found.status == State::Current && found.hit &&
        found.hit->body == "Orbit analysis\nCalibration complete", "compatibility replay changed the episode");
    print_table_bytes<std::uint64_t, std::string>(env, "ku_typed_v1");
    print_table_bytes<std::uint64_t, std::string>(env, "ku_typed_v1_used");
    print_table_bytes<std::string, std::string>(env, "ku_typed_v1_meta");
    print_table_bytes<std::string, std::uint64_t>(env, "ku_typed_v1_kind");
    print_table_bytes<std::string, std::uint64_t>(env, "ku_typed_v1_content");
    print_table_bytes<std::string, std::string>(env, "unit_projections");
}

} // namespace

int main(int argc, char** argv) try {
    if(argc == 2) {
        const std::string_view mode(argv[1]);
        require(mode == "roots" || mode == "roots-off" || mode == "roots-on", "unknown roots mode");
        if(mode != "roots-on") check_selected_roots(false);
        if(mode != "roots-off") check_selected_roots(true);
        return 0;
    }
    if (argc != 1) {
        require(argc == 3 && (std::string_view(argv[1]) == "seed" || std::string_view(argv[1]) == "replay"),
            "expected seed|replay DATABASE");
        check_replay_bytes(std::string_view(argv[1]) == "seed", argv[2]);
    } else check();
    return 0;
} catch (const std::exception& error) {
    std::cerr << "conversation episode memory: " << error.what() << '\n';
    return 1;
}
