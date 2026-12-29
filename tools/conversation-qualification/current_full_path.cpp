// Linux, isolated synthetic inputs. Link once to the untouched static library
// (control) and once to the build-only reader variant (1, 2, 4 or 8 lanes).
#include "current_probe_support.hpp"
#include "current_lanes.hpp"
#include <sys/resource.h>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace {
using ReadStatus = am::ConversationReadStatus;
using Page = am::ConversationReadResult;
using Token = std::optional<am::ConversationContinuation>;
thread_local cd::CurrentReadWork work;
thread_local Id attempts = 0;
void collect(const cd::CurrentReadWork& delta) noexcept {
    ++attempts;
    work.physical_rows += delta.physical_rows;
    work.raw_bytes += delta.raw_bytes;
    work.frame_decodes += delta.frame_decodes;
    work.decoded_bytes += delta.decoded_bytes;
    work.transaction_nanoseconds += delta.transaction_nanoseconds;
    work.peak_live_bytes = std::max(work.peak_live_bytes, delta.peak_live_bytes);
    work.cached_live_bytes = delta.cached_live_bytes;
    work.cache_hit = delta.cache_hit;
}
void reset() {
    work = {};
    attempts = current_experiment::predecoded = current_experiment::verified = 0;
}
double millis(timeval v) { return v.tv_sec * 1000. + v.tv_usec * .001; }
struct Usage final {
    rusage data{};
    Usage() { require(!getrusage(RUSAGE_SELF, &data), "CPU counters"); }
    double cpu() const { return millis(data.ru_utime) + millis(data.ru_stime); }
};
Id anon_kib() {
    std::ifstream status("/proc/self/status");
    std::string label;
    while(status >> label) {
        if(label == "RssAnon:") { Id value; status >> value; return value; }
        std::getline(status, label);
    }
    throw std::runtime_error("missing RssAnon");
}

struct Config final {
    std::string path;
    Id roots = 0, cache = 0, visits = 0;
    unsigned width = 0;
    bool extended = false, scale = false;
    bool large() const { return roots == 65536 || roots == 131072; }
    void install() const {
        current_experiment::lanes = width;
        current_experiment::scale = scale;
    }
    FixtureOptions fixture() const {
        FixtureOptions f{large(), scale};
        f.hooks.after_current_read = collect;
        return f;
    }
    am::ConversationReadLimits budget() const {
        auto result = limits(kPage, extended);
        result.max_visited_records = visits;
        return result;
    }
};
Config parameters(char** a, bool fresh) {
    Config cfg;
    cfg.path = a[0];
    if(fresh) require(!std::filesystem::exists(cfg.path) && !std::filesystem::exists(cfg.path + "-lck"),
        "fresh fixture required");
    else require(std::filesystem::is_regular_file(cfg.path), "missing fixture");
    cfg.roots = std::stoull(a[1]);
    const Id width = std::stoull(a[2]);
    const std::string profile(a[3]);
    cfg.cache = std::stoull(a[4]);
    cfg.visits = std::stoull(a[5]);
    cfg.extended = profile != "default";
    cfg.scale = profile == "scale";
    require(!cfg.extended || cfg.scale || profile == "extended", "unknown profile");
    require(!cfg.scale || cfg.large(), "explicit scale inputs only");
    require(cfg.roots && cfg.roots <= 131072 && cfg.cache <= (cfg.scale ? 256U : 64U), "size limit");
#ifdef CURRENT_FULL_EXPERIMENT
    require(width == 1 || width == 2 || width == 4 || width == 8 || (!width && cfg.scale),
        "experimental width or explicit scale control required");
#else
    require(!width && !cfg.scale, "control binary has no experiment or scale override");
#endif
    cfg.width = static_cast<unsigned>(width);
    cfg.install();
    return cfg;
}
const char* status(ReadStatus code) {
    switch(code) {
        case ReadStatus::Complete: return "Complete";
        case ReadStatus::Partial: return "Partial";
        case ReadStatus::BudgetExhausted: return "BudgetExhausted";
        default: throw std::runtime_error("unexpected read refusal: " + std::to_string(int(code)));
    }
}
void report(const Page& page) {
    std::cout << ",\"status\":\"" << status(page.status) << "\",\"generation\":" << page.commit_generation
        << ",\"messages\":" << page.messages.size() << ",\"continuation\":" << bool(page.continuation)
        << ",\"visits\":" << page.visited_records << ",\"rows\":" << work.physical_rows
        << ",\"attempts\":" << attempts << ",\"frame_decodes\":" << work.frame_decodes
        << ",\"bytes\":" << work.raw_bytes << ",\"output_bytes\":" << page.output_bytes
        << ",\"decoded_bytes\":" << work.decoded_bytes << ",\"peak_logical_bytes\":" << work.peak_live_bytes
        << ",\"cache_bytes\":" << work.cached_live_bytes << ",\"hit\":" << work.cache_hit
        << ",\"batch_verified\":" << current_experiment::verified
        << ",\"txn_ns\":" << work.transaction_nanoseconds;
}
void walk(Store& store, const Config& cfg, Id max_pages, double open, double open_cpu, int trial) {
    auto& sink = *store.sink;
    const auto lim = cfg.budget();
    Token token;
    Page first;
    cd::CurrentReadWork first_work;
    Id seen = 0, pages = 0, hits = 0, max_next = 0, first_verified = 0, first_predecoded = 0, first_attempts = 0;
    Id rows = 0, decoded = 0, first_gen = 0, total_verified = 0;
    double initial = 0, first_cpu = 0;
    std::vector<Id> page_ns;
    page_ns.reserve((cfg.roots + kPage - 1) / kPage);
    const Usage before;
    const auto start = Clock::now();
    for(;;) {
        reset();
        const auto call = Clock::now();
        auto page = sink.read_current(access(), conversation(), lim, token);
        page_ns.push_back(static_cast<Id>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            Clock::now() - call).count()));
        if(!pages) {
            initial = elapsed(start);
            first_cpu = Usage().cpu() - before.cpu();
            first_gen = page.commit_generation;
            first_work = work;
            first_attempts = attempts;
            first_verified = current_experiment::verified;
            first_predecoded = current_experiment::predecoded;
        } else max_next = std::max(max_next, work.physical_rows);
        ++pages;
        rows += work.physical_rows;
        decoded += work.frame_decodes;
        total_verified += current_experiment::verified;
        hits += work.cache_hit;
        require(page.commit_generation == first_gen && attempts, "lost pin or callback");
        if(page.status == ReadStatus::BudgetExhausted) {
            require(pages == 1 && page.messages.empty() && page.continuation, "partial input leaked");
        } else {
            const auto remaining = cfg.roots - seen;
            require(page.messages.size() == std::min(kPage, remaining), "wrong page size");
            seen += page.messages.size();
            require(page.status == (seen == cfg.roots ? ReadStatus::Complete : ReadStatus::Partial)
                && bool(page.continuation) == (seen < cfg.roots), "broken pagination");
        }
        token = page.continuation;
        const bool ended = !token || max_pages == pages || page.status == ReadStatus::BudgetExhausted;
        if(pages == 1) first = std::move(page);
        if(ended) break;
    }
    const auto wall = elapsed(start);
    const Usage after;
    work = first_work;
    attempts = first_attempts;
    current_experiment::verified = first_verified;
    std::cout << "{\"trial\":" << trial << ",\"open_ms\":" << open << ",\"open_cpu_ms\":" << open_cpu
        << ",\"read_ms\":" << initial << ",\"read_cpu_ms\":" << first_cpu
        << ",\"walk_ms\":" << wall << ",\"walk_cpu_ms\":" << after.cpu() - before.cpu()
        << ",\"walk_rows\":" << rows << ",\"walk_decoded\":" << decoded
        << ",\"pages\":" << pages << ",\"seen\":" << seen << ",\"hits\":" << hits
        << ",\"walk_batch_verified\":" << total_verified << ",\"max_next_rows\":" << max_next
        << ",\"rss_high_kib\":" << after.data.ru_maxrss << ",\"anon_kib\":" << anon_kib();
#ifdef CURRENT_SMALL_AMCE
    require(first_predecoded == first_verified, "unexpected scalar frame fallback");
    std::cout << ",\"predecoded\":" << first_predecoded;
#else
    require(!first_predecoded, "unexpected predecode");
#endif
    report(first);
    std::cout << ",\"page_ns\":[";
    for(std::size_t i = 0; i < page_ns.size(); ++i) {
        if(i) std::cout << ',';
        std::cout << page_ns[i];
    }
    std::cout << "]}\n";
}
// Untimed check against independently authored refs, metadata, frames and
// content. This does not depend on raising the 65,536-entry RAM oracle cap.
am::EntryRef ref_for(Id id) { return {conversation(), am::EntryId{id}, am::EventRevision{Id{1}}}; }
am::ConversationEnvelope authored(Id id, Id edits, Id roots) {
    am::ConversationEnvelope env;
    env.metadata.ref = ref_for(id);
    env.metadata.scope = access().scope;
    env.metadata.source = am::copy_conversation_source_binding(observation(id, "").source);
    env.metadata.llm_role = am::ConversationLlmRole::User;
    if(edits) {
        const auto text = "edit-" + std::to_string(edits - 1) + std::string(64, 'y');
        env.payload = am::ConversationPayload{am::ConversationEdited{ref_for(id - roots), {text, {}}}};
    } else {
        const auto text = "root-" + std::to_string(id) + std::string(64, 'x');
        env.payload = am::ConversationPayload{am::ConversationMessageCreated{{text, {}}}};
    }
    return env;
}
void verify(const Config& cfg, Id edits) {
    require(!edits || (cfg.roots == 2048 && edits == 8), "unknown authored fixture");
    Store store(cfg.path, false, cfg.extended, cfg.cache * kMiB, cfg.fixture());
    Id seen = 0, pages = 0, rows = 0;
    Token token;
    const auto count = cfg.roots * (edits + 1);
    do {
        reset();
        auto page = store.sink->read_current(access(), conversation(), cfg.budget(), token);
        require(page.commit_generation == count + 1 && page.records.empty() &&
            page.messages.size() == std::min(kPage, cfg.roots - seen), "page shape");
        require(pages ? work.cache_hit && work.physical_rows == 2 :
            !work.cache_hit && work.physical_rows == count * 2 + 2 && page.visited_records == count &&
            current_experiment::verified == (cfg.width ? count : 0), "unexpected verification path");
#ifdef CURRENT_SMALL_AMCE
        require(current_experiment::predecoded == current_experiment::verified, "unexpected scalar decode");
#endif
        Id bytes = 0;
        for(const auto& item : page.messages) {
            const auto root = ++seen, latest = root + edits * cfg.roots;
            require(item.origin == ref_for(root) && item.state == ref_for(latest) &&
                item.content_ref == item.state && item.status == Status::Live && !item.is_snapshot_origin &&
                item.content && item.content->attachments.empty(), "incorrect message state");
            const auto text = edits ? "edit-7" + std::string(64, 'y') :
                "root-" + std::to_string(root) + std::string(64, 'x');
            require(item.content->text == text, "wrong visible content");
            auto expected = authored(root, 0, cfg.roots);
            const auto frame = am::serialize_conversation_envelope(expected);
            expected.metadata = am::copy_conversation_metadata(item.origin_metadata);
            require(am::serialize_conversation_envelope(expected) == frame, "wrong origin metadata");
            bytes += frame.size() + 2 * (edits ?
                am::serialize_conversation_envelope(authored(latest, edits, cfg.roots)).size() : frame.size());
        }
        require(page.output_bytes == bytes && (seen < cfg.roots) == bool(page.continuation) &&
            page.status == (seen == cfg.roots ? ReadStatus::Complete : ReadStatus::Partial), "page charges");
        token = std::move(page.continuation);
        ++pages;
        rows += work.physical_rows;
    } while(token);
    require(seen == cfg.roots, "short traversal");
    std::cout << "{\"pages\":" << pages << ",\"verified\":" << seen << ",\"rows\":" << rows << "}\n";
}

#include "current_integrity.ipp"
#include "current_contention.ipp"

void sample(const Config& cfg, Id pages, int warmups, int count) {
    require(warmups >= 0 && warmups <= 100 && count > 0 && count <= 1000, "walk counts");
    // Prevent accidental quadratic walks when a large fold cannot be cached.
    require(pages || (cfg.cache && (!cfg.large() || cfg.cache == 256)), "explicit page bound required");
    const Usage before;
    const auto start = Clock::now();
    Store store(cfg.path, false, cfg.extended, cfg.cache * kMiB, cfg.fixture());
    const auto open = elapsed(start);
    const auto cpu = Usage().cpu() - before.cpu();
    for(int i = -warmups; i < count; ++i) {
        walk(store, cfg, pages, i == -warmups ? open : 0, i == -warmups ? cpu : 0, i);
    }
}
} // namespace

int main(int argc, char** argv) try {
    require(argc >= 8, "MODE DB ROOTS LANES default|extended|scale CACHE_MIB VISITS [PAGES WARMUPS REPEATS]");
    std::cout << std::setprecision(12);
    const std::string mode(argv[1]);
    const auto cfg = parameters(argv + 2, mode == "integrity");
    if(mode == "sample" && argc == 11) sample(cfg, std::stoull(argv[8]), std::stoi(argv[9]), std::stoi(argv[10]));
    else if(mode == "verify" && argc == 9) verify(cfg, std::stoull(argv[8]));
    else if(mode == "integrity" && argc == 10) integrity(cfg, std::stoi(argv[8]), std::stoi(argv[9]));
    else if(mode == "retry" && argc == 9) retry(cfg, std::stoull(argv[8]));
    else if(mode == "concurrent" && argc == 10) concurrent(cfg, std::stoul(argv[8]), argv[9]);
    else throw std::invalid_argument("invalid action or parameters");
    return 0;
} catch(const std::exception& e) {
    std::cerr << "full Current: " << e.what() << '\n';
    return 1;
}
