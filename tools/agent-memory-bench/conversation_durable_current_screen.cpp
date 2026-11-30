#include <agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>
#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#include "../conversation-qualification/windows_working_set_probe.hpp"
#else
#include <sys/resource.h>
#include <unistd.h>
#endif

// Private qualification tool. Fixture/admission and oracle checks are outside
// query timers. No unsafe sync flags, persisted projection or database cleanup.
namespace am = agent_memory;
namespace cd = agent_memory::detail::conversation_durable;
namespace {
using Clock = std::chrono::steady_clock;
constexpr std::uint64_t kMiB = 1024 * 1024;
bool g_count_allocations = false;
std::uint64_t g_allocations = 0, g_allocated_bytes = 0;
#if AGENT_MEMORY_QUALIFICATION_READ_METRICS
cd::CurrentReadWork g_read_work;
void observe_read(const cd::CurrentReadWork& work) noexcept {
    g_read_work.physical_rows += work.physical_rows; g_read_work.raw_bytes += work.raw_bytes;
    g_read_work.frame_decodes += work.frame_decodes; g_read_work.decoded_bytes += work.decoded_bytes;
    g_read_work.peak_live_bytes = std::max(g_read_work.peak_live_bytes, work.peak_live_bytes);
    g_read_work.transaction_nanoseconds += work.transaction_nanoseconds;
#if AGENT_MEMORY_QUALIFICATION_CURRENT_CACHE
    // Count the attempt that ultimately serves the page, not an earlier cache
    // match that failed and then fell back to the baseline.
    g_read_work.cache_hit = work.cache_hit;
    g_read_work.cached_live_bytes = std::max(g_read_work.cached_live_bytes, work.cached_live_bytes);
#endif
}
#endif
void* allocate(std::size_t size) {
    if(g_count_allocations) { ++g_allocations; g_allocated_bytes += size; }
    if(void* pointer = std::malloc(size ? size : 1)) return pointer;
    throw std::bad_alloc{};
}
void require(bool condition, const char* message) {
    if(!condition) throw std::runtime_error(message);
}
double elapsed_ms(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
std::uint64_t peak_rss() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS counters{};
    require(GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) != 0, "RSS unavailable");
    return counters.PeakWorkingSetSize;
#else
    rusage usage{};
    require(getrusage(RUSAGE_SELF, &usage) == 0, "RSS unavailable");
    return static_cast<std::uint64_t>(usage.ru_maxrss) * 1024;
#endif
}
std::uint64_t written_bytes() {
#if defined(_WIN32)
    IO_COUNTERS counters{};
    require(GetProcessIoCounters(GetCurrentProcess(), &counters) != 0, "IO counters unavailable");
    return counters.WriteTransferCount;
#else
    std::ifstream counters("/proc/self/io");
    std::string name;
    std::uint64_t value = 0;
    while(counters >> name >> value) if(name == "write_bytes:") return value;
    throw std::runtime_error("Linux process write_bytes unavailable");
#endif
}
am::ConversationRef conversation() { return {"current-screen", am::ConversationId{std::uint64_t{1}}}; }
am::ConversationStoreAccess access() { return {am::ScopeId{"screen"}, "screen-host-policy"}; }
am::ConversationSourceObservation observation(std::size_t id, const std::string& text) {
    am::ConversationSourceObservation result;
    result.conversation = conversation(); result.scope = access().scope; result.producer = "authored-screen-v1";
    result.source.identity = am::ConversationSourceIdentity::ExternalEvent;
    result.source.event = am::ExternalObjectRef{"fixture", "current-screen", "run", "event", std::nullopt,
        am::ExternalObjectKey{std::to_string(id)}};
    result.source.revision = am::SourceRevisionId{"authored-v1"};
    result.source.adapter_recipe = "current-screen-v1";
    result.source.evidence = {am::ArtifactBindingId{"authored-screen"}, "records/" + std::to_string(id)};
    result.llm_role = am::ConversationLlmRole::User;
    result.payload = am::ConversationSourceMessage{am::ConversationSourceMessageKind::Created, {text, {}}};
    return result;
}
struct Store final {
    std::shared_ptr<am::MdbxStorageContext> context;
    std::unique_ptr<cd::MdbxConversationDurable> sink;
    Store(const std::string& path, bool initialize, bool extended = true, std::uint64_t cache_bytes = 0) {
        mdbxc::Config config;
        config.pathname = path; config.no_subdir = true; config.relative_to_exe = false;
        config.max_dbs = 96; config.size_upper = 256 * kMiB; config.growth_step = kMiB;
        config.sync_durable = true; config.writemap_mode = false;
        context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
        MDBX_envinfo info{};
        require(mdbx_env_info_ex(context->connection()->env_handle(), nullptr, &info, sizeof(info)) == MDBX_SUCCESS,
            "environment geometry unavailable");
        cd::DurableOptions options(context, conversation().allocation_namespace,
            {4, 65536, 1024, 256 * kMiB, 65536, 256 * kMiB}, {info.mi_geo.upper, info.mi_geo.grow});
        options.allow_initialize = initialize;
        if(extended) { options.max_live_bytes = 256 * kMiB; options.max_read_raw_bytes = 256 * kMiB; }
#if AGENT_MEMORY_QUALIFICATION_CURRENT_CACHE
        options.max_current_cache_bytes = cache_bytes;
#else
        require(cache_bytes == 0, "this historical executable has no cache option");
#endif
        cd::QualificationHooks hooks;
#if AGENT_MEMORY_QUALIFICATION_READ_METRICS
        hooks.after_current_read = observe_read;
#endif
        sink = std::make_unique<cd::MdbxConversationDurable>(std::move(options), hooks);
    }
};
am::ConversationImportOptions oracle_options() {
    am::ConversationImportOptions result;
    result.store.allocation_namespace = conversation().allocation_namespace;
    result.store.max_entries = 65536; result.store.max_revisions_per_entry = 1024;
    result.store.max_storage_bytes = 256 * kMiB;
    result.max_mappings = 65536; result.max_mapping_bytes = 256 * kMiB;
    return result;
}
am::ConversationReadLimits limits(std::size_t page, bool extended) {
    am::ConversationReadLimits result;
    result.max_items = page;
    if(extended) { result.max_visited_records = 262144; result.max_decoded_bytes = 256 * kMiB; }
    return result;
}
double percentile(std::vector<double> values, double fraction) {
    if(values.empty()) return 0;
    std::sort(values.begin(), values.end());
    return values[static_cast<std::size_t>(fraction * static_cast<double>(values.size() - 1))];
}
void latency(const char* name, const std::vector<double>& samples) {
    std::cout << '"' << name << "\":{\"count\":" << samples.size() << ",\"median_ms\":"
        << percentile(samples, .5) << ",\"p95_ms\":" << percentile(samples, .95)
        << ",\"p99_ms\":" << percentile(samples, .99) << '}';
}
void build(const std::string& path, std::size_t roots, const std::string& regime, std::uint64_t cache_bytes) {
    require(regime == "plain" || regime == "edit8" || regime == "edit64" || regime == "restore" ||
        regime == "branches" || regime == "mixed", "unknown authored fixture regime");
    require(!std::filesystem::exists(path), "refuse to overwrite existing fixture");
    Store durable(path, true, true, cache_bytes);
    am::InMemoryConversationImportSink oracle(oracle_options());
    require(durable.sink->create_conversation(access(), conversation()).status == am::ConversationWriteStatus::Applied,
        "durable create failed");
    require(oracle.create_conversation(access(), conversation()).status == am::ConversationWriteStatus::Applied,
        "oracle create failed");
    std::vector<am::EntryRef> latest, originals;
    std::vector<double> admission_ms;
    std::uint64_t canonical_bytes = 0, admissions = 0;
    const auto before_writes = written_bytes();
    auto admit = [&](am::ConversationSourceObservation input) {
        const auto expected = oracle.import_observation(access(), input);
        const auto start = Clock::now();
        const auto actual = durable.sink->import_observation(access(), input);
        admission_ms.push_back(elapsed_ms(start));
        require(actual.status == am::ConversationWriteStatus::Applied && actual.ref == expected.ref &&
            actual.commit_generation == expected.commit_generation, "admission oracle mismatch");
        const auto row = durable.sink->read_exact(access(), *actual.ref);
        require(row.status == am::ConversationReadStatus::Complete && row.records.size() == 1, "admitted row missing");
        canonical_bytes += am::serialize_conversation_envelope(row.records[0].envelope).size();
        ++admissions;
        return *actual.ref;
    };
    for(std::size_t root = 0; root < roots; ++root) {
        auto input = observation(root + 1, "root-" + std::to_string(root + 1) + std::string(64, 'x'));
        if(regime == "mixed" && root % 5 == 0)
            std::get<am::ConversationSourceMessage>(input.payload).kind = am::ConversationSourceMessageKind::Snapshot;
        const auto ref = admit(std::move(input));
        latest.push_back(ref); originals.push_back(ref);
    }
    if(regime == "mixed") {
        for(std::size_t root = 0; root < roots; root += 10) {
            auto call = observation(admissions + 2, "");
            call.payload = am::ConversationSourceToolCall{{0, 255, static_cast<std::uint8_t>(root)}, "authored-tool",
                am::ArtifactBindingId{"original-arguments"}, am::ArtifactBindingId{"effective-arguments"}};
            auto result = observation(admissions + 1, "");
            result.payload = am::ConversationSourceToolResult{
                am::ConversationSourceTarget{call.conversation, call.scope, am::copy_conversation_source_binding(call.source)},
                {0, 255, static_cast<std::uint8_t>(root)}, am::ConversationSourceResultOrigin::Reported,
                am::ConversationToolOutcome::Succeeded, am::ArtifactBindingId{"immutable-result"}, false, std::int64_t{0}};
            (void)admit(std::move(result)); // Unresolved result remains frozen after the late call.
            (void)admit(std::move(call));
        }
    }
    const std::size_t changes = regime == "edit8" ? 8 : regime == "edit64" ? 64 : 0;
    for(std::size_t change = 0; change < changes; ++change) {
        for(std::size_t root = 0; root < roots; ++root) {
            auto input = observation(admissions + 1, "");
            input.payload = am::ConversationEdited{latest[root], {"edit-" + std::to_string(change) + std::string(64, 'y'), {}}};
            latest[root] = admit(std::move(input));
        }
    }
    if(regime == "restore" || regime == "branches") {
        for(std::size_t root = 0; root < roots; root += 10) {
            auto input = observation(admissions + 1, "");
            input.payload = am::ConversationTombstoned{latest[root]};
            latest[root] = admit(std::move(input));
            input = observation(admissions + 1, "");
            input.payload = am::ConversationRestored{latest[root], originals[root]};
            latest[root] = admit(std::move(input));
            if(regime == "branches") {
                for(std::size_t branch = 0; branch < 4; ++branch) {
                    input = observation(admissions + 1, "");
                    input.payload = am::ConversationEdited{originals[root], {"sibling", {}}};
                    (void)admit(std::move(input));
                }
            }
        }
    }
    // Full semantic parity before timing; the oracle itself is unchanged.
    auto read_limits = limits(128, true);
    std::optional<am::ConversationContinuation> a, b;
    std::size_t count = 0;
    do {
        const auto actual = durable.sink->read_current(access(), conversation(), read_limits, a);
        const auto expected = oracle.history().read_current(access(), conversation(), read_limits, b);
        require(actual.status == expected.status && actual.messages.size() == expected.messages.size() &&
            actual.commit_generation == expected.commit_generation && actual.output_bytes == expected.output_bytes,
            "Current oracle page mismatch");
        for(std::size_t i = 0; i < actual.messages.size(); ++i) {
            const auto& x = actual.messages[i]; const auto& y = expected.messages[i];
            require(x.origin == y.origin && x.state == y.state && x.content_ref == y.content_ref &&
                x.status == y.status && x.is_snapshot_origin == y.is_snapshot_origin &&
                x.content.has_value() == y.content.has_value(), "Current oracle identity mismatch");
            if(x.content) require(x.content->text == y.content->text && x.content->attachments == y.content->attachments,
                "Current oracle content mismatch");
            am::ConversationEnvelope x_metadata, y_metadata;
            x_metadata.metadata = am::copy_conversation_metadata(x.origin_metadata);
            y_metadata.metadata = am::copy_conversation_metadata(y.origin_metadata);
            x_metadata.payload = am::ConversationPayload{am::ConversationSnapshotObserved{{"metadata-probe", {}}}};
            y_metadata.payload = am::ConversationPayload{am::ConversationSnapshotObserved{{"metadata-probe", {}}}};
            require(am::serialize_conversation_envelope(x_metadata) == am::serialize_conversation_envelope(y_metadata),
                "Current oracle metadata mismatch");
        }
        count += actual.messages.size(); a = actual.continuation; b = expected.continuation;
    } while(a);
    require(count == roots, "Current oracle total mismatch");
    std::cout << "{\"mode\":\"build\",\"roots\":" << roots << ",\"admissions\":" << admissions
        << ",\"canonical_bytes\":" << canonical_bytes << ",\"file_bytes\":" << std::filesystem::file_size(path)
        << ",\"process_write_bytes\":" << written_bytes() - before_writes << ",\"peak_rss_bytes\":" << peak_rss() << ',';
    latency("admission", admission_ms); std::cout << "}\n";
}
void query(const std::string& path, std::size_t roots, std::size_t page, std::size_t warmups,
    std::size_t repeats, bool extended, std::size_t page_limit, std::uint64_t cache_bytes,
    std::uint64_t frontier) {
    const auto open_start = Clock::now();
    Store durable(path, false, extended, cache_bytes);
    const auto open_ms = elapsed_ms(open_start);
    const auto rss_before = peak_rss();
    auto read_limits = limits(page, extended);
    std::vector<double> pages_ms, sequences_ms;
    std::uint64_t decodes = 0, decoded_bytes = 0, allocations = 0, allocated_bytes = 0;
    std::uint64_t refused = 0;
    std::uint64_t physical_rows = 0, raw_bytes = 0, peak_live_bytes = 0;
    std::uint64_t cache_hits = 0, cached_live_bytes = 0;
    std::uint64_t max_repeated_page_rows = 0, max_repeated_page_decoded_bytes = 0;
    std::vector<double> transaction_ms;
    for(std::size_t sequence = 0; sequence < warmups + repeats; ++sequence) {
        std::optional<am::ConversationContinuation> token;
        std::size_t count = 0;
        std::size_t pages = 0;
        const bool timed = sequence >= warmups;
        bool is_refused = false;
        const auto sequence_start = Clock::now();
        do {
            g_allocations = g_allocated_bytes = 0;
#if AGENT_MEMORY_QUALIFICATION_READ_METRICS
            g_read_work = {};
#endif
            const auto start = Clock::now();
            g_count_allocations = timed;
            auto result = !token && frontier ? durable.sink->read_current_at(access(), conversation(), read_limits, frontier) :
                durable.sink->read_current(access(), conversation(), read_limits, token);
            g_count_allocations = false;
            const auto ms = elapsed_ms(start);
            if(timed) {
                pages_ms.push_back(ms);
                allocations += g_allocations; allocated_bytes += g_allocated_bytes;
#if AGENT_MEMORY_QUALIFICATION_READ_METRICS
                decodes += g_read_work.frame_decodes; decoded_bytes += g_read_work.decoded_bytes;
                physical_rows += g_read_work.physical_rows; raw_bytes += g_read_work.raw_bytes;
                if(token) {
                    max_repeated_page_rows = std::max(max_repeated_page_rows, g_read_work.physical_rows);
                    max_repeated_page_decoded_bytes = std::max(max_repeated_page_decoded_bytes, g_read_work.decoded_bytes);
                }
                peak_live_bytes = std::max(peak_live_bytes, g_read_work.peak_live_bytes);
                transaction_ms.push_back(static_cast<double>(g_read_work.transaction_nanoseconds) / 1000000.0);
#if AGENT_MEMORY_QUALIFICATION_CURRENT_CACHE
                cache_hits += g_read_work.cache_hit ? 1 : 0;
                cached_live_bytes = std::max(cached_live_bytes, g_read_work.cached_live_bytes);
#endif
#else
                decodes += result.visited_records; decoded_bytes += result.decoded_bytes;
#endif
            }
            if(result.status != am::ConversationReadStatus::Complete && result.status != am::ConversationReadStatus::Partial) {
                if(timed) ++refused;
                is_refused = true;
                require(result.messages.empty(), "refused input fold leaked Current output");
                break;
            }
            count += result.messages.size(); token = result.continuation;
            if(page_limit && ++pages >= page_limit) break;
        } while(token);
        if(timed) sequences_ms.push_back(elapsed_ms(sequence_start));
        const auto expected = frontier ? std::min<std::uint64_t>(roots, frontier - 1) : roots;
        if(!is_refused && !page_limit) require(count == expected, "pagination lost roots");
    }
    std::cout << "{\"mode\":\"query\",\"roots\":" << roots << ",\"page_size\":" << page
        << ",\"warmups\":" << warmups << ",\"repeats\":" << repeats << ",\"extended\":" << extended
        << ",\"page_limit\":" << page_limit << ",\"frontier\":" << frontier << ",\"refused\":" << refused << ",\"open_ms\":" << open_ms
        << ",\"cache_capacity_bytes\":" << cache_bytes
        << ",\"cache_hit_pages\":" << cache_hits << ",\"cached_live_bytes\":" << cached_live_bytes
        << ",\"complete_decodes\":" << decodes << ",\"decoded_bytes\":" << decoded_bytes
        << ",\"allocations\":" << allocations << ",\"cumulative_requested_bytes\":" << allocated_bytes
        << ",\"peak_rss_before_bytes\":" << rss_before << ",\"peak_rss_bytes\":" << peak_rss() << ',';
#if AGENT_MEMORY_QUALIFICATION_READ_METRICS
    std::cout << "\"raw_metrics_available\":true,\"physical_rows\":" << physical_rows << ",\"raw_bytes\":" << raw_bytes
        << ",\"peak_logical_live_bytes\":" << peak_live_bytes
        << ",\"max_repeated_page_rows\":" << max_repeated_page_rows
        << ",\"max_repeated_page_decoded_bytes\":" << max_repeated_page_decoded_bytes << ',';
#else
    std::cout << "\"raw_metrics_available\":false,\"physical_rows\":null,\"raw_bytes\":null,\"peak_logical_live_bytes\":null,";
#endif
    latency("page", pages_ms); std::cout << ','; latency("sequence", sequences_ms); std::cout << ',';
    latency("transaction", transaction_ms); std::cout << "}\n";
}

#if defined(_WIN32) && AGENT_MEMORY_QUALIFICATION_READ_METRICS && AGENT_MEMORY_QUALIFICATION_CURRENT_CACHE
void memory(const std::string& path, std::size_t roots, std::size_t page,
    std::size_t warm_sequences, std::uint64_t cache_bytes) {
    require(cache_bytes && warm_sequences, "memory qualification needs a nonzero cache and warm sequence count");
    Store durable(path, false, true, cache_bytes);
    am::qualification::WorkingSetMonitor monitor(path);
    const auto baseline = monitor.baseline();
    auto read_limits = limits(page, true);
    g_read_work = {};
    monitor.begin(1);
    {
        const auto first = durable.sink->read_current(access(), conversation(), read_limits);
        require(first.status == am::ConversationReadStatus::Complete || first.status == am::ConversationReadStatus::Partial,
            "cold fold refused; memory evidence is not an accepted workload");
        require(first.messages.size() == std::min(page, roots), "cold fold root count mismatch");
    }
    const auto cold_database_ex = monitor.end();
    const auto cold_work = g_read_work;
    require(!cold_work.cache_hit && cold_work.cached_live_bytes, "cold fold must build the bounded immutable cache");
    std::uint64_t warm_reads = 0, warm_decodes = 0;
    monitor.begin(2);
    for(std::size_t sequence = 0; sequence < warm_sequences; ++sequence) {
        std::optional<am::ConversationContinuation> token;
        std::size_t count = 0;
        do {
            g_read_work = {};
            const auto result = durable.sink->read_current(access(), conversation(), read_limits, token);
            require((result.status == am::ConversationReadStatus::Complete || result.status == am::ConversationReadStatus::Partial) &&
                g_read_work.cache_hit, "warm-cache memory sequence refused or unexpectedly rebuilt");
            count += result.messages.size();
            token = result.continuation;
            ++warm_reads;
            warm_decodes += g_read_work.frame_decodes;
        } while(token);
        require(count == roots, "warm-cache memory pagination lost roots");
    }
    const auto warm_database_ex = monitor.end();
    const auto print_phase = [&](const char* name, unsigned phase, std::uint64_t resident_ex) {
        const auto& samples = monitor.phase(phase);
        const auto additional = samples.peak_non_database_bytes > baseline.non_database_bytes() ?
            samples.peak_non_database_bytes - baseline.non_database_bytes() : 0;
        std::cout << '"' << name << "\":{\"samples\":" << samples.samples
            << ",\"observed_peak_non_database_bytes\":" << samples.peak_non_database_bytes
            << ",\"observed_incremental_non_database_bytes\":" << additional
            << ",\"observed_incremental_within_64_mib\":" << (additional <= 64 * kMiB ? "true" : "false")
            << ",\"resident_at_non_database_peak_bytes\":" << samples.resident_at_non_database_peak
            << ",\"database_resident_at_non_database_peak_bytes\":" << samples.database_at_non_database_peak
            << ",\"database_resident_checkpoint_query_working_set_bytes\":" << samples.checkpoint_database_resident_bytes
            << ",\"database_resident_checkpoint_query_working_set_ex_bytes\":" << resident_ex
            << ",\"peak_private_committed_bytes\":" << samples.peak_private_committed_bytes
            << ",\"process_peak_private_committed_bytes\":" << samples.process_peak_private_committed_bytes
            << ",\"process_peak_resident_bytes\":" << samples.process_peak_resident_bytes
            << ",\"max_sample_duration_nanoseconds\":" << samples.max_sample_nanoseconds
            << ",\"max_sample_gap_nanoseconds\":" << samples.max_sample_gap_nanoseconds << '}';
    };
    std::cout << "{\"mode\":\"memory\",\"roots\":" << roots << ",\"page_size\":" << page
        << ",\"extended\":true,\"cache_capacity_bytes\":" << cache_bytes
        << ",\"cold_frame_decodes\":" << cold_work.frame_decodes
        << ",\"cached_logical_live_bytes\":" << cold_work.cached_live_bytes
        << ",\"warm_sequences\":" << warm_sequences << ",\"warm_reads\":" << warm_reads
        << ",\"warm_frame_decodes\":" << warm_decodes
        << ",\"memory_threshold_bytes\":" << 64 * kMiB
        << ",\"cold_cache\":\"NOT RUN\",\"input_fixture_in_process\":false"
        << ",\"sampling_is_not_unsampled_peak_proof\":true"
        << ",\"method\":\"QueryWorkingSet resident-page snapshots; VirtualQuery/exact NT mapped-file identity; QueryWorkingSetEx checkpoint cross-check\""
        << ",\"database_file_bytes_not_subtracted\":" << std::filesystem::file_size(path)
        << ",\"database_virtual_mapping_bytes_not_subtracted\":" << monitor.database_mapping_bytes()
        << ",\"preallocated_probe_buffer_bytes_in_baseline\":" << monitor.probe_buffer_bytes()
        << ",\"baseline\":{\"resident_bytes\":" << baseline.resident_bytes
        << ",\"database_resident_bytes\":" << baseline.database_resident_bytes
        << ",\"database_resident_query_working_set_ex_bytes\":" << monitor.baseline_database_ex()
        << ",\"non_database_bytes\":" << baseline.non_database_bytes()
        << ",\"private_committed_bytes\":" << baseline.private_committed_bytes << "},";
    print_phase("cold_fold", 1, cold_database_ex);
    std::cout << ',';
    print_phase("warm_cache", 2, warm_database_ex);
    std::cout << "}\n";
}
#endif
} // namespace
void* operator new(std::size_t size) { return allocate(size); }
void* operator new[](std::size_t size) { return allocate(size); }
void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }

int main(int argc, char** argv) {
    try {
        require(argc >= 5, "usage: current-screen build|query|first DB ROOTS REGIME|PAGE [WARMUPS REPEATS EXTENDED]");
        const std::string mode = argv[1]; const auto roots = static_cast<std::size_t>(std::stoull(argv[3]));
        if(mode == "memory") {
#if defined(_WIN32) && AGENT_MEMORY_QUALIFICATION_READ_METRICS && AGENT_MEMORY_QUALIFICATION_CURRENT_CACHE
            require(argc == 7 && std::stoull(argv[6]) <= 64,
                "memory needs DB ROOTS PAGE WARM_SEQUENCES CACHE_MIB<=64; memory sampling is separate from timing");
            memory(argv[2], roots, std::stoull(argv[4]), std::stoull(argv[5]), std::stoull(argv[6]) * kMiB);
#else
            require(false, "memory mode requires Windows and current private metrics/cache hooks");
#endif
        }
        else if(mode == "build") {
            const auto cache_mib = argc == 6 ? std::stoull(argv[5]) : 0;
            require((argc == 5 || argc == 6) && cache_mib <= 64, "build needs REGIME [CACHE_MIB<=64]");
            build(argv[2], roots, argv[4], cache_mib * kMiB);
        }
        else {
            require((mode == "query" || mode == "first" || mode == "two-pages") && argc >= 8 && argc <= 10,
                "query/first/two-pages needs PAGE WARMUPS REPEATS EXTENDED [CACHE_MIB FRONTIER]");
            const auto cache_mib = argc >= 9 ? std::stoull(argv[8]) : 0;
            require(cache_mib <= 64, "cache cap is 64 MiB");
            query(argv[2], roots, std::stoull(argv[4]), std::stoull(argv[5]), std::stoull(argv[6]),
                std::stoul(argv[7]) != 0, mode == "first" ? 1 : mode == "two-pages" ? 2 : 0,
                cache_mib * kMiB, argc == 10 ? std::stoull(argv[9]) : 0);
        }
    } catch(const std::exception& error) {
        g_count_allocations = false;
        std::cerr << "current-screen: " << error.what() << '\n'; return 1;
    }
}
