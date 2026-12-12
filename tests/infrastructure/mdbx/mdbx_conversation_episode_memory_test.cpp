#include <agent_memory/infrastructure/mdbx/MdbxConversationEpisodeMemory.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxConversationImportSink.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitTypedStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxProjectionStore.hpp>
#include <mdbx_containers/common.hpp>

#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {
namespace am = agent_memory;
namespace ex = am::experimental;
using State = ex::EpisodeReadStatus;

const am::ConversationStoreAccess access{am::ScopeId{"episode-scope"}, "episode-test-policy"};
const am::ConversationRef conversation{"episode-test", am::ConversationId{std::uint64_t{1}}};
constexpr std::uint64_t kMapUpper = 64U * 1024U * 1024U;
constexpr std::uint64_t kMapGrowth = 1024U * 1024U;
constexpr char kPrefix[] = "episode_memory";

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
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

std::shared_ptr<am::MdbxStorageContext> context(const Scratch& scratch) {
    mdbxc::Config config;
    config.pathname = (scratch.directory / "episode.mdbx").string();
    config.no_subdir = true;
    config.relative_to_exe = false;
    config.page_size = 4096;
    config.max_dbs = 32;
    config.size_upper = kMapUpper;
    config.growth_step = kMapGrowth;
    return am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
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
        require(memory.search(sink->history(), access, {reversed}, "orbit").empty(),
            "marker without exact projection leaked as current");
    }
    {
        auto env = context(scratch);
        auto sink = am::open_mdbx_conversation_import_sink(env, profile);
        ex::MdbxConversationEpisodeMemory memory(env, kPrefix);
        auto query = [&](std::string_view text) { return memory.search(sink->history(), access, {original}, text); };
        const auto hits = query("CALIBRATION orbit");
        require(hits.size() == 1 && hits.front().unit == original && hits.front().revision == 1 &&
            hits.front().body == "Orbit analysis\nCalibration complete" && hits.front().sources.size() == 2 &&
            hits.front().sources[0].content == first && hits.front().sources[0].state == first &&
            hits.front().sources[1].content == second && hits.front().sources[1].state == second,
            "reopened consumer did not return ordered exact evidence");
        require(query("unmatched").empty(), "nonmatching query returned an episode");
        require(memory.inspect(sink->history(), {am::ScopeId{"elsewhere"}, "policy"}, original).status == State::Denied,
            "foreign scope obtained episode evidence");
        static_cast<void>(admit(*sink, observation("third", "Unrelated task")));
        require(!query("calibration").empty() &&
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
        require(stale.status == State::Stale && !stale.hit && query("orbit").empty() &&
            historical.status == State::Historical && historical.hit && historical.hit->sources[0].content == first,
            "correction did not distinguish historical evidence from current search");
        const auto replacement = memory.publish(sink->history(), access, conversation, {first.entry, second.entry});
        require(replacement != original && memory.search(sink->history(), access, {replacement}, "lunar").size() == 1,
            "fresh corrective episode not independently searchable");

        auto tombstone = observation("delete");
        tombstone.payload = am::ConversationTombstoned{*corrected.ref};
        const auto gone = admit(*sink, std::move(tombstone));
        require(memory.inspect(sink->history(), access, replacement).status == State::Stale,
            "tombstone did not invalidate search eligibility");
        auto restore = observation("restore");
        restore.payload = am::ConversationRestored{gone, first};
        const auto restored = admit(*sink, std::move(restore));
        require(query("orbit").empty(), "original state silently reactivated after Restore");
        const auto restored_unit = memory.publish(sink->history(), access, conversation, {first.entry, second.entry});
        const auto restored_hits = memory.search(sink->history(), access, {restored_unit}, "orbit");
        require(restored_unit != original && restored_hits.size() == 1 &&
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
} // namespace

int main() try {
    check();
    return 0;
} catch (const std::exception& error) {
    std::cerr << "conversation episode memory: " << error.what() << '\n';
    return 1;
}
