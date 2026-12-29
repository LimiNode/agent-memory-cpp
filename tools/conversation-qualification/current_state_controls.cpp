// Semantic controls over real admissions and response tokens, not timings.
#include "current_probe_support.hpp"
#include "current_lanes.hpp"
#include <cstdlib>

namespace {
constexpr auto applied = am::ConversationWriteStatus::Applied;
using Token = std::optional<am::ConversationContinuation>;
thread_local cd::CurrentReadWork counter;
void observe(const cd::CurrentReadWork& delta) noexcept { counter = delta; }
void reset() { counter = {}; current_experiment::predecoded = current_experiment::verified = 0; }

void run(const std::string& path, unsigned width) {
    require(!std::filesystem::exists(path) && !std::filesystem::exists(path + "-lck"), "fresh path required");
    current_experiment::lanes = width;
    FixtureOptions options;
    options.hooks.after_current_read = observe;
    Store store(path, true, true, 64 * kMiB, options);
    auto& sink = *store.sink;
    am::InMemoryConversationImportSink oracle(oracle_options());
    require(sink.create_conversation(access(), conversation()).status == applied &&
        oracle.create_conversation(access(), conversation()).status == applied, "create");
    Id id = 0;
    const auto apply = [&](const am::ConversationSourceObservation& input) {
        const auto actual = sink.import_observation(access(), input);
        const auto expected = oracle.import_observation(access(), input);
        require(actual.status == applied && expected.status == applied && actual.ref &&
            actual.ref == expected.ref && actual.commit_generation == expected.commit_generation, "admit");
        ++id;
        return *actual.ref;
    };
    const auto change = [&](auto value) {
        auto event = observation(id + 1, "");
        event.payload = std::move(value);
        return apply(event);
    };
    std::vector<am::EntryRef> roots;
    for(Id i = 0; i < 96; ++i) {
        auto event = observation(i + 1, "body");
#ifdef CURRENT_SMALL_AMCE
        if(i == 95) event = observation(i + 1, std::string(4096, 'z'));
#endif
        roots.push_back(apply(event));
    }
    const auto lim = limits(kPage, true);
    auto prior = sink.read_current(access(), conversation(), lim);
    auto reference = oracle.history().read_current(access(), conversation(), lim);
    require_current_page_equal(prior, reference, "initial");
    require(current_experiment::verified == id, "parallel route not exercised");
    const auto edit = change(am::ConversationEdited{roots[0], {"visible", {}}});
    const auto deleted = change(am::ConversationTombstoned{edit});
    (void)change(am::ConversationRestored{deleted, edit});
    const auto another = change(am::ConversationTombstoned{roots[1]});
    (void)change(am::ConversationEdited{another, {"ambiguous", {}}});
    (void)change(am::ConversationEdited{roots[2], {"a", {}}});
    (void)change(am::ConversationEdited{roots[2], {"b", {}}});
    const auto pinned = sink.read_current(access(), conversation(), lim, prior.continuation);
    require_current_page_equal(pinned,
        oracle.history().read_current(access(), conversation(), lim, reference.continuation), "old pin");

    const auto compare = [&](bool fallback) {
        Token a, b;
        Id pages = 0;
        do {
            reset();
            auto x = sink.read_current(access(), conversation(), lim, a);
            auto y = oracle.history().read_current(access(), conversation(), lim, b);
            require_current_page_equal(x, y, "mixed state");
            require(bool(x.continuation) == bool(y.continuation), "continuation shape");
            require(current_experiment::verified == ((pages || fallback) ? 0 : id), "unexpected lane route");
#ifdef CURRENT_SMALL_AMCE
            require(current_experiment::predecoded == ((pages || fallback) ? 0 : id - 1), "large frame fallback");
#endif
            require(counter.cache_hit == (pages > 0), "incomplete cache invalidation");
            if(!pages) {
                require(x.messages[0].content_ref == edit && x.messages[0].content->text == "visible" &&
                    x.messages[1].status == Status::Ambiguous && x.messages[2].status == Status::Ambiguous,
                    "restore retargeted or branch selected");
                require(x.visited_records == id + 1, "retained revision was not charged");
            }
            a = std::move(x.continuation);
            b = std::move(y.continuation);
            ++pages;
        } while(a);
        require(pages == 3, "lost page");
    };
    compare(false);
    auto exact = sink.read_exact(access(), edit);
    auto& env = exact.records.at(0).envelope;
    env.metadata.ref.revision = am::EventRevision{Id{2}};
    std::get<am::ConversationEdited>(std::get<am::ConversationPayload>(env.payload)).replacement.text =
        "corrected representation";
    require(sink.correct(access(), env, edit.revision, "representation").status == applied &&
        oracle.correct(access(), env, edit.revision, "representation").status == applied, "correction");
    compare(true);
    reset();
    require_current_page_equal(sink.read_current(access(), conversation(), lim, prior.continuation), pinned,
        "old pin after correction");
    require(!counter.cache_hit && !current_experiment::verified, "historical fallback missing");
    // A pin is scoped to the issuing instance, not just this environment.
    MDBX_envinfo info{};
    require(mdbx_env_info_ex(store.context->connection()->env_handle(), nullptr, &info, sizeof(info)) ==
        MDBX_SUCCESS, "geometry");
    cd::DurableOptions other_options(store.context, conversation().allocation_namespace,
        {4, 65536, 1024, 256 * kMiB, 65536, 256 * kMiB}, {info.mi_geo.upper, info.mi_geo.grow});
    cd::MdbxConversationDurable other(std::move(other_options));
    require(other.read_current(access(), conversation(), lim, prior.continuation).status ==
        am::ConversationReadStatus::InvalidContinuation, "foreign token");
    std::cout << "{\"lanes\":" << width << ",\"entries\":" << id
        << ",\"restored_revision\":1,\"ambiguous\":2,\"pinned\":true,\"correction_fallback\":true}\n";
}
} // namespace

int main(int argc, char** argv) try {
    require(argc == 3, "current-state-controls DB LANES");
    run(argv[1], static_cast<unsigned>(std::stoul(argv[2])));
    return 0;
} catch(const std::exception& e) {
    std::cerr << "state controls: " << e.what() << '\n';
    return 1;
}
