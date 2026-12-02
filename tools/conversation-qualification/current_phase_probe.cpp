#include <agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <string>

// Diagnostic only. Validate the fixture with the independent oracle process
// before running this probe. Phase instrumentation is not serving-gate timing.
namespace am = agent_memory;
namespace cd = am::detail::conversation_durable;
namespace {
using Clock = std::chrono::steady_clock;
constexpr std::uint64_t kMiB = 1024U * 1024U;
cd::CurrentReadWork g_work;
void observe(const cd::CurrentReadWork& work) noexcept {
    g_work.physical_rows += work.physical_rows;
    g_work.frame_decodes += work.frame_decodes;
    g_work.raw_bytes += work.raw_bytes;
    g_work.phase_clock_reads += work.phase_clock_reads;
    g_work.transaction_nanoseconds += work.transaction_nanoseconds;
    g_work.digest_calls += work.digest_calls;
    g_work.digest_bytes += work.digest_bytes;
    g_work.cursor_set_range += work.cursor_set_range;
    g_work.cursor_prev += work.cursor_prev;
    g_work.cursor_last += work.cursor_last;
    g_work.discarded_seek_results += work.discarded_seek_results;
    for(std::size_t index = 0; index < work.phase_nanoseconds.size(); ++index)
        g_work.phase_nanoseconds[index] += work.phase_nanoseconds[index];
}
double milliseconds(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
void require(bool condition, const char* message) {
    if(!condition) throw std::runtime_error(message);
}
} // namespace

int main(int argc, char** argv) {
    try {
        require(argc >= 5 && argc <= 7, "usage: current-phase-probe DB CACHE_MIB PROFILE_0_OR_1 PAGE [FRONTIER] [full|physical|decode]");
        const auto cache_mib = std::stoull(argv[2]);
        const auto profile = std::stoul(argv[3]);
        const auto page = std::stoull(argv[4]);
        const auto frontier = argc >= 6 ? std::stoull(argv[5]) : 0;
        const std::string mode = argc == 7 ? argv[6] : "full";
        require(mode == "full" || mode == "physical" || mode == "decode", "invalid diagnostic mode");
        require(cache_mib <= 64 && profile <= 1 && page > 0 && page <= 65536, "invalid probe settings");
        const am::ConversationRef conversation{"current-screen", am::ConversationId{std::uint64_t{1}}};
        const am::ConversationStoreAccess access{am::ScopeId{"screen"}, "screen-host-policy"};
        const auto open_start = Clock::now();
        mdbxc::Config config;
        config.pathname = argv[1]; config.no_subdir = true; config.relative_to_exe = false;
        config.max_dbs = 96; config.size_upper = 256 * kMiB; config.growth_step = kMiB;
        config.sync_durable = true; config.writemap_mode = false;
        auto context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
        MDBX_envinfo info{};
        require(mdbx_env_info_ex(context->connection()->env_handle(), nullptr, &info, sizeof(info)) == MDBX_SUCCESS,
            "environment geometry unavailable");
        cd::DurableOptions options(context, conversation.allocation_namespace,
            {4, 65536, 1024, 256 * kMiB, 65536, 256 * kMiB}, {info.mi_geo.upper, info.mi_geo.grow});
        options.max_live_bytes = options.max_read_raw_bytes = 256 * kMiB;
        options.max_current_cache_bytes = cache_mib * kMiB;
        cd::QualificationHooks hooks;
        hooks.after_current_read = observe;
        hooks.profile_current_phases = profile != 0;
        hooks.current_diagnostic = mode == "physical" ? cd::CurrentDiagnosticMode::PhysicalOnly :
            mode == "decode" ? cd::CurrentDiagnosticMode::DecodeOnly : cd::CurrentDiagnosticMode::None;
        cd::MdbxConversationDurable durable(std::move(options), hooks);
        const auto open_ms = milliseconds(open_start);
        am::ConversationReadLimits limits;
        limits.max_items = static_cast<std::size_t>(page);
        limits.max_visited_records = 262144; limits.max_decoded_bytes = 256 * kMiB;
        const auto read_start = Clock::now();
        const auto result = frontier ? durable.read_current_at(access, conversation, limits, frontier) :
            durable.read_current(access, conversation, limits);
        const auto read_ms = milliseconds(read_start);
        require(result.status == am::ConversationReadStatus::Complete || result.status == am::ConversationReadStatus::Partial,
            "probe read refused; not successful-workload evidence");
        const auto phase_total = std::accumulate(g_work.phase_nanoseconds.begin(), g_work.phase_nanoseconds.end(),
            std::uint64_t{0});
        require(phase_total <= g_work.transaction_nanoseconds, "exclusive phase durations overlap");
        require(profile || (!phase_total && !g_work.phase_clock_reads), "disabled profiler read phase clocks");
        constexpr const char* names[] = {"setup", "row_lookup", "row_validation", "frame_decode", "fold",
            "cache_promotion", "output", "cursor_lifetime", "cursor_seek", "revision_get", "generation_lookup",
            "digest", "physical_framing", "revision_framing", "frame_copy", "generation_validation"};
        static_assert(std::size(names) == static_cast<std::size_t>(cd::CurrentReadPhase::Count));
        std::cout << "{\"mode\":\"phase-probe\",\"profile_enabled\":" << profile << ",\"open_ms\":" << open_ms
            << ",\"diagnostic\":\"" << mode << "\",\"cursor_set_range\":" << g_work.cursor_set_range
            << ",\"cursor_prev\":" << g_work.cursor_prev << ",\"cursor_last\":" << g_work.cursor_last
            << ",\"discarded_seek_results\":" << g_work.discarded_seek_results
            << ",\"read_ms\":" << read_ms << ",\"messages\":" << result.messages.size()
            << ",\"generation\":" << result.commit_generation << ",\"physical_rows\":" << g_work.physical_rows
            << ",\"frame_decodes\":" << g_work.frame_decodes << ",\"raw_bytes\":" << g_work.raw_bytes
            << ",\"phase_clock_reads\":" << g_work.phase_clock_reads
            << ",\"digest_calls\":" << g_work.digest_calls << ",\"digest_bytes\":" << g_work.digest_bytes
            << ",\"transaction_ns\":" << g_work.transaction_nanoseconds << ",\"phase_ns\":{";
        for(std::size_t index = 0; index < std::size(names); ++index) {
            if(index) std::cout << ',';
            std::cout << '"' << names[index] << "\":" << g_work.phase_nanoseconds[index];
        }
        std::cout << "}}\n";
    } catch(const std::exception& error) {
        std::cerr << "current-phase-probe: " << error.what() << '\n';
        return 1;
    }
}
