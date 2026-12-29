// Concurrent cold readers use one instance, optionally sharing its one-slot
// cache. A simultaneous writer appends only to a private fixture copy.
struct Outcome final {
    double start = 0, end = 0;
    Id generation = 0, rows = 0, hits = 0, verified = 0, peak = 0;
    Token token;
    std::exception_ptr error;
};
void concurrent(const Config& cfg, unsigned readers, const std::string& copy) {
    require(readers >= 1 && readers <= 8 && cfg.extended && !cfg.large() &&
        (cfg.roots == 2048 || cfg.roots == 32768), "concurrent fixture");
    const auto writing = copy != "-";
    if(writing) require(!std::filesystem::exists(copy) && !std::filesystem::exists(copy + "-lck") &&
        std::filesystem::copy_file(cfg.path, copy), "need fresh scratch copy");
    Store store(writing ? copy : cfg.path, false, true, cfg.cache * kMiB, cfg.fixture());
    const auto lim = cfg.budget();
    const auto initial = cfg.roots == 2048 ? 18433U : 32769U;
    std::mutex m;
    std::condition_variable changed;
    unsigned arrived = 0;
    bool go = false;
    std::vector<std::thread> threads;
    std::vector<Outcome> outcomes(readers);
    threads.reserve(readers);
    auto& sink = *store.sink;
    auto begin = Clock::now();
    const auto launch = [&](Outcome& out) {
        try {
            cfg.install();
            reset();
            {
                std::unique_lock<std::mutex> lock(m);
                ++arrived;
                changed.notify_all();
                changed.wait(lock, [&]{ return go; });
            }
            out.start = elapsed(begin);
            auto first = sink.read_current(access(), conversation(), lim);
            out.end = elapsed(begin);
            require(first.status == ReadStatus::Partial && first.messages.size() == kPage &&
                first.messages.front().origin.entry.value() == 1 && first.continuation, "concurrent first");
            out.generation = first.commit_generation;
            out.token = std::move(first.continuation);
            out.rows = work.physical_rows;
            out.hits = work.cache_hit;
            out.peak = work.peak_live_bytes;
            out.verified = current_experiment::verified;
        } catch(...) { out.error = std::current_exception(); }
    };
    const auto release = [&]() {
        {
            std::lock_guard<std::mutex> lock(m);
            go = true;
        }
        changed.notify_all();
    };
    Outcome writer;
    const auto input = observation(3000000, "concurrent");
    Usage before;
    try {
        for(auto& out : outcomes) threads.emplace_back(launch, std::ref(out));
        {
            std::unique_lock<std::mutex> lock(m);
            changed.wait(lock, [&]{ return arrived == readers; });
            before = Usage{};
            begin = Clock::now();
        }
        release();
        if(writing) {
            writer.start = elapsed(begin);
            const auto admitted = sink.import_observation(access(), input);
            writer.end = elapsed(begin);
            require(admitted.status == am::ConversationWriteStatus::Applied && admitted.ref &&
                admitted.ref->entry.value() == initial && admitted.commit_generation == initial + 1U,
                "concurrent append");
        }
    } catch(...) {
        release();
        for(auto& thread : threads) thread.join();
        throw;
    }
    for(auto& thread : threads) thread.join();
    const auto wall = elapsed(begin);
    const Usage after;
    const auto anon = anon_kib();
    // Check continuations only after all contenders and the writer completed.
    for(const auto& out : outcomes) {
        if(out.error) std::rethrow_exception(out.error);
        require(out.generation == initial || (writing && out.generation == initial + 1U), "reader version");
        auto second = sink.read_current(access(), conversation(), lim, out.token);
        require(second.status == ReadStatus::Partial && second.commit_generation == out.generation &&
            second.messages.front().origin.entry.value() == kPage + 1, "reader lost pin");
    }
    if(writing) {
        const auto last = sink.read_current_at(access(), conversation(), lim, initial + 1U, cfg.roots);
        require(last.status == ReadStatus::Complete && last.messages.size() == 1 &&
            last.messages[0].origin == ref_for(initial) && last.messages[0].content &&
            last.messages[0].content->text == "concurrent", "missing committed root");
        const auto old = sink.read_current_at(access(), conversation(), lim, initial, cfg.roots);
        require(old.status == ReadStatus::Complete && old.messages.empty(), "future root on old pin");
    }
    std::cout << "{\"wall_ms\":" << wall << ",\"cpu_ms\":" << after.cpu() - before.cpu()
        << ",\"rss_high_kib\":" << after.data.ru_maxrss << ",\"anon_kib\":" << anon
        << ",\"writer\":" << writing << ",\"writer_start\":" << writer.start
        << ",\"writer_end\":" << writer.end << ",\"frontier\":" << initial << ",\"readers\":[";
    bool first = true;
    for(const auto& out : outcomes) {
        if(!first) std::cout << ',';
        first = false;
        std::cout << "{\"start\":" << out.start << ",\"end\":" << out.end
            << ",\"generation\":" << out.generation << ",\"rows\":" << out.rows
            << ",\"hit\":" << out.hits << ",\"peak_logical_bytes\":" << out.peak
            << ",\"batch_verified\":" << out.verified << '}';
    }
    std::cout << "]}\n";
}
