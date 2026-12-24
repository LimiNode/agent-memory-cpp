// Standalone C++17 measurement consumer. It never removes or replaces a database.
#include <agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace am = agent_memory;
namespace cd = am::detail::conversation_durable;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using Db = cd::MdbxConversationDurable;
using Status = am::ConversationReadStatus;
using Result = am::ConversationReadResult;
using Limits = am::ConversationReadLimits;
using Token = std::optional<am::ConversationContinuation>;

namespace {
const am::ConversationStoreAccess access{am::ScopeId{"fixture"}, "scope-v1"};
const am::ConversationRef primary{"screen", am::ConversationId{std::uint64_t{1}}};
const am::ConversationRef other{"screen", am::ConversationId{std::uint64_t{2}}};
constexpr Limits episode{64, 512U << 10, 2048, 8U << 20};
constexpr Limits wide{65536, 64U << 20, 131072, 64U << 20};
constexpr std::uint64_t upper = 512U << 20;
constexpr std::uint64_t growth = 1U << 20;

void check(bool value, const std::string& reason) {
    if(!value) throw std::runtime_error(reason);
}

struct Mode final {
    bool cached;
    explicit Mode(const std::string& name) : cached(name == "cached") {
        check(cached || name == "fold", "expected fold or cached");
    }
    void configure(cd::DurableOptions& options) const {
        if(cached) options.max_current_cache_bytes = 16U << 20;
    }
};

thread_local cd::CurrentReadWork last;
void capture(const cd::CurrentReadWork& work) noexcept { last = work; }

std::shared_ptr<am::MdbxStorageContext> context(const fs::path& path) {
    mdbxc::Config config;
    config.pathname = path.string();
    config.relative_to_exe = false;
    config.no_subdir = true;
    config.max_dbs = 96;
    config.page_size = 4096;
    config.size_upper = upper;
    config.growth_step = growth;
    return am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
}

std::unique_ptr<Db> attach(const std::shared_ptr<am::MdbxStorageContext>& env, const Mode& mode, bool create) {
    cd::DurableOptions options(env, primary.allocation_namespace,
        {8, 100000, 128, 128U << 20, 100000, 128U << 20}, {upper, growth});
    options.allow_initialize = create;
    mode.configure(options);
    cd::QualificationHooks hooks;
    hooks.after_current_read = capture;
    return std::make_unique<Db>(std::move(options), hooks);
}

am::ConversationSourceObservation observation(const am::ConversationRef& ref, std::uint64_t id) {
    am::ConversationSourceObservation input;
    const auto key = std::to_string(ref.id.value()) + "-" + std::to_string(id);
    input.conversation = ref;
    input.scope = access.scope;
    input.producer = "screen";
    input.source.identity = am::ConversationSourceIdentity::ExternalEvent;
    input.source.event = am::ExternalObjectRef{"screen", "local", "run", "message", std::nullopt,
        am::ExternalObjectKey{key}};
    input.source.revision = am::SourceRevisionId{"transcript@1"};
    input.source.adapter_recipe = "screen-v1";
    input.source.evidence = {am::ArtifactBindingId{"transcript"}, key};
    input.payload = am::ConversationSourceMessage{am::ConversationSourceMessageKind::Created, {"root " + key, {}}};
    return input;
}

am::EntryRef admit(Db& db, const am::ConversationRef& ref, std::uint64_t id) {
    const auto result = db.import_observation(access, observation(ref, id));
    check(result.status == am::ConversationWriteStatus::Applied && result.ref &&
        result.ref->entry.value() == id, "unexpected import at " + std::to_string(id));
    return *result.ref;
}

const char* status_name(Status code) {
    switch(code) {
        case Status::Complete: return "complete";
        case Status::Partial: return "partial";
        case Status::BudgetExhausted: return "budget";
        case Status::OversizedItem: return "oversized";
        default: throw std::runtime_error("unexpected read refusal: " + std::to_string(static_cast<int>(code)));
    }
}

struct Samples final {
    std::ostream& out;
    std::string mode;
    std::uint64_t n;
    void record(const char* label, std::size_t iteration, Clock::time_point start, const Result* r = nullptr) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
        const auto work = r ? last : cd::CurrentReadWork{};
        out << mode << '\t' << n << '\t' << label << '\t' << iteration << '\t' << elapsed << '\t'
            << (r ? status_name(r->status) : "ok") << '\t' << (r ? r->commit_generation : 0) << '\t'
            << (r ? r->messages.size() : 0) << '\t' << (r ? r->visited_records : 0) << '\t'
            << (r ? r->decoded_bytes : 0) << '\t' << (r ? r->output_bytes : 0) << '\t'
            << work.physical_rows << '\t' << work.raw_bytes << '\t' << work.peak_live_bytes << '\t'
            << work.cached_live_bytes << '\t' << work.cache_hit << '\t' << work.transaction_nanoseconds << '\n';
    }
    template<class Read>
    Result read(const char* label, std::size_t iteration, Read operation) {
        last = {};
        const auto start = Clock::now();
        auto result = operation();
        record(label, iteration, start, &result);
        return result;
    }
};

void expect_pair(const Result& r, const am::EntryRef& first, const am::EntryRef& tail, bool over_budget) {
    check(!r.continuation && r.records.empty(), "unexpected cursor or records");
    if(over_budget && !last.cache_hit) {
        check(r.status == Status::BudgetExhausted && r.messages.empty() &&
            r.visited_records == episode.max_visited_records, "incomplete refusal");
        return;
    }
    check(r.status == Status::Complete && r.messages.size() == 2 && r.messages.front().state == first &&
        r.messages.back().state == tail && r.messages.front().content_ref == first &&
        r.messages.back().content_ref == tail && r.messages.front().content && r.messages.back().content,
        "pair mismatch");
}

void pages(Samples& samples, Db& db, int repetitions) {
    auto limits = wide;
    limits.max_items = 32;
    Token token;
    const auto n = samples.n;
    std::uint64_t seen = 0, frontier = 0;
    const auto start = Clock::now();
    do {
        const auto page = samples.read("sequence", seen / 32, [&] {
            return db.read_current(access, primary, limits, token);
        });
        if(!seen) frontier = page.commit_generation;
        check(page.commit_generation == frontier && page.messages.size() == std::min<std::uint64_t>(32, n - seen),
            "sequence size or frontier");
        for(const auto& item : page.messages) {
            check(item.origin.entry.value() == seen + 1 &&
                item.origin.conversation == primary && item.content_ref == item.origin, "page order");
            ++seen;
        }
        token = page.continuation;
        check(page.status == (seen == n ? Status::Complete : Status::Partial) &&
            (seen < n) == token.has_value(), "bad continuation");
    } while(token);
    samples.record("sequence-total", 0, start);
    for(int i = 0; i < repetitions; ++i) {
        const auto first = samples.read("page-first", i, [&] {
            return db.read_current(access, primary, limits);
        });
        check(first.messages.size() == 32 && first.continuation, "first page");
        const auto next = samples.read("page-next", i, [&] {
            return db.read_current(access, primary, limits, first.continuation);
        });
        check(next.messages.size() == 32 && next.messages.front().origin.entry.value() == 33 &&
            next.commit_generation == first.commit_generation, "second page");
    }
}

void run(const fs::path& path, Samples& samples, const Mode& mode, int repetitions) {
    const auto n = samples.n;
    check(n >= 64 && n <= 16384 && repetitions > 0 && repetitions <= 1000, "unsupported population or repeats");
    am::EntryRef first, tail;
    auto start = Clock::now();
    {
        auto env = context(path);
        samples.record("create-env", 0, start);
        start = Clock::now();
        auto db = attach(env, mode, true);
        samples.record("create-profile", 0, start);
        for(const auto& ref : {primary, other})
            check(db->create_conversation(access, ref).status == am::ConversationWriteStatus::Applied, "create");
        for(std::uint64_t i = 1; i <= n; ++i) {
            start = Clock::now();
            tail = admit(*db, primary, i);
            samples.record("append", i, start);
            if(i == 1) first = tail;
        }
        admit(*db, other, 1);
    }
    const std::vector<am::EntryId> ids{tail.entry, first.entry};
    const std::vector<am::EntryId> single{first.entry};
    const auto may_refuse = n > episode.max_visited_records;
    const auto pair = [&](const Db& db) { return db.read_current_roots(access, primary, ids, episode); };
    std::unique_ptr<Db> db;
    for(int i = 0; i < repetitions; ++i) {
        db.reset();
        start = Clock::now();
        auto env = context(path);
        samples.record("open-env", i, start);
        start = Clock::now();
        db = attach(env, mode, false);
        samples.record("open-profile", i, start);
        const auto initial = samples.read("first-pair", i, [&] { return pair(*db); });
        expect_pair(initial, first, tail, may_refuse);
        check(initial.visited_records == std::min<std::uint64_t>(n, episode.max_visited_records),
            "unexpected cold work");
    }
    for(int i = 0; i < repetitions; ++i)
        expect_pair(samples.read("repeat-pair", i, [&] { return pair(*db); }), first, tail, may_refuse);
    const auto original = samples.read("full-oracle", 0, [&] { return db->read_current(access, primary, wide); });
    check(original.status == Status::Complete && original.messages.size() == n &&
        original.messages.front().state == first && original.messages.back().state == tail &&
        original.visited_records == n, "strict fold mismatch");
    for(int i = 0; i < repetitions; ++i) {
        const auto selected = samples.read("after-fold", i, [&] { return pair(*db); });
        expect_pair(selected, first, tail, may_refuse);
        if(selected.status == Status::Complete)
            check(selected.commit_generation == original.commit_generation &&
                selected.messages.front().content->text == original.messages.front().content->text &&
                selected.messages.back().content->text == original.messages.back().content->text, "oracle mismatch");
    }
    for(int i = 0; i < repetitions; ++i) {
        const auto neighbor = samples.read("switch-out", i, [&] {
            return db->read_current_roots(access, other, single, episode);
        });
        check(neighbor.status == Status::Complete && neighbor.messages.at(0).origin.conversation == other, "switch");
        expect_pair(samples.read("switch-back", i, [&] { return pair(*db); }), first, tail, may_refuse);
    }
    pages(samples, *db, repetitions);

    auto limits = wide;
    limits.max_items = 32;
    const auto pin = db->read_current(access, primary, limits);
    check(pin.continuation.has_value(), "no pin");
    auto tight = limits;
    tight.max_visited_records = 32;
    const auto verify_resume = [&](const Result& result) {
        check(result.commit_generation == pin.commit_generation && result.messages.size() == 32 &&
            result.status == (n == 64 ? Status::Complete : Status::Partial) &&
            result.continuation.has_value() == (n != 64), "pin lost");
        for(std::size_t i = 0; i < 32; ++i) {
            const auto& want = original.messages.at(i + 32);
            const auto& got = result.messages[i];
            check(got.origin == want.origin && got.state == want.state && got.content_ref == want.content_ref &&
                got.status == want.status && got.content && want.content && got.content->text == want.content->text,
                "historical page differs from original fold");
        }
    };
    admit(*db, other, 2);
    for(int i = 0; i < repetitions; ++i) {
        const auto resume = samples.read("cross-stream", i, [&] {
            return db->read_current(access, primary, tight, pin.continuation);
        });
        if(resume.status == Status::BudgetExhausted)
            check(resume.messages.empty() && resume.visited_records == 32, "invalid cross-stream refusal");
        else {
            check(last.cache_hit && !resume.visited_records, "unexpected uncharged history");
            verify_resume(resume);
        }
    }
    const auto target = original.messages.at(32).origin;
    auto change = db->read_exact(access, target).records.at(0).envelope;
    change.metadata.ref.revision = am::EventRevision{std::uint64_t{2}};
    change.payload = am::ConversationPayload{am::ConversationMessageCreated{{"corrected", {}}}};
    const auto correction = db->correct(access, change, target.revision, "screen");
    check(correction.status == am::ConversationWriteStatus::Applied && correction.ref, "correction");
    const auto stopped = samples.read("same-stream", 0, [&] {
        return db->read_current(access, primary, tight, pin.continuation);
    });
    const auto verify_refusal = [&](const Result& result) {
        check(result.status == Status::BudgetExhausted && result.messages.empty() &&
            result.visited_records == 32, "partial history exposed");
    };
    if(stopped.status == Status::BudgetExhausted) verify_refusal(stopped);
    else {
        check(last.cache_hit && !stopped.visited_records, "expected a completed historical cache");
        verify_resume(stopped);
        const auto evict = db->read_current(access, other, wide);
        check(evict.status == Status::Complete && evict.messages.size() == 2, "eviction fold");
        verify_refusal(samples.read("evicted-pin", 0, [&] {
            return db->read_current(access, primary, tight, pin.continuation);
        }));
    }
    verify_resume(samples.read("retry-pin", 0, [&] { return db->read_current(access, primary, limits, pin.continuation); }));
    const auto current = samples.read("fresh", 0, [&] {
        return db->read_current_roots(access, primary, {target.entry}, wide);
    });
    check(current.status == Status::Complete && current.messages.size() == 1 &&
        current.commit_generation == correction.commit_generation && current.messages.front().state == *correction.ref &&
        current.messages.front().content && current.messages.front().content->text == "corrected", "fresh generation");
}
} // namespace

int main(int argc, char** argv) try {
    check(argc == 5, "usage: current-roots-screen NEW_DIRECTORY MODE ROOTS REPEATS");
    const auto path = fs::absolute(argv[1]);
    const Mode mode(argv[2]);
    const auto n = std::stoull(argv[3]);
    const auto repeats = std::stoi(argv[4]);
    check(fs::create_directories(path), "output directory must be new");
    std::ofstream out(path / "samples.tsv");
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out << "mode\tn\tcase\titeration\telapsed_ns\tstatus\tgeneration\titems\tvisited\tdecoded\toutput"
        "\tphysical_rows\traw_bytes\tpeak_reserved\tcache_bytes\tcache_hit\ttxn_ns\n";
    Samples samples{out, argv[2], n};
    run(path / "screen.mdbx", samples, mode, repeats);
    out.close();
    std::cout << "PASS mode=" << argv[2] << " roots=" << n << " repeats=" << repeats << '\n';
    return 0;
} catch(const std::exception& e) {
    std::cerr << "FAIL: " << e.what() << '\n';
    return 1;
}
