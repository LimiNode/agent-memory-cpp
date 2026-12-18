// Modify only a newly created synthetic fixture. Leave its bytes in place so
// independent readers can repeat the cold refusal after the process exits.
void inject(Store& store, bool generation, bool missing) {
    auto txn = store.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    MDBX_dbi dbi{};
    require(mdbx_dbi_open(txn.handle(), "agent_memory_conversation_events_v1",
        MDBX_DB_DEFAULTS, &dbi) == MDBX_SUCCESS, "events table");
    auto id = generation ? cd::encode_generation_key(129) :
        cd::encode_revision_key({conversation().id, am::EntryId{Id{128}}, am::EventRevision{Id{1}}});
    MDBX_val key{id.data(), id.size()}, raw{};
    require(mdbx_get(txn.handle(), dbi, &key, &raw) == MDBX_SUCCESS && raw.iov_len, "fault target");
    if(missing) {
        require(mdbx_del(txn.handle(), dbi, &key, nullptr) == MDBX_SUCCESS, "row removal");
    } else {
        const auto* begin = static_cast<const std::uint8_t*>(raw.iov_base);
        std::vector<std::uint8_t> damaged(begin, begin + raw.iov_len);
        damaged.back() ^= 1U;
        MDBX_val value{damaged.data(), damaged.size()};
        require(mdbx_put(txn.handle(), dbi, &key, &value, MDBX_UPSERT) == MDBX_SUCCESS, "byte damage");
    }
    txn.commit();
}
void must_reject(Store& store, const Config& cfg) {
    reset();
    try { (void)store.sink->read_current(access(), conversation(), cfg.budget()); }
    catch(const cd::CodecError& e) {
        if(e.code() == cd::CodecCode::Corruption && !work.cache_hit && !work.cached_live_bytes) return;
        throw;
    }
    throw std::runtime_error("off-page damage not detected on miss");
}
void integrity(const Config& cfg, bool generation, bool missing) {
    require(cfg.roots == 128 && cfg.cache && cfg.extended && cfg.visits == 262144, "fault parameters");
    {
        Store store(cfg.path, true, true, cfg.cache * kMiB, cfg.fixture());
        auto& sink = *store.sink;
        constexpr auto applied = am::ConversationWriteStatus::Applied;
        require(sink.create_conversation(access(), conversation()).status == applied, "create");
        for(Id i = 1; i <= 128; ++i)
            require(sink.import_observation(access(), observation(i, "body")).status == applied, "seed");
        reset();
        auto first = sink.read_current(access(), conversation(), cfg.budget());
        require(first.status == ReadStatus::Partial && first.continuation && !work.cache_hit &&
            work.cached_live_bytes && current_experiment::verified == (cfg.width ? 128U : 0U), "cache fill");
        inject(store, generation, missing);
        // Existing hit semantics revalidate the context, not every event.
        reset();
        auto hit = sink.read_current(access(), conversation(), cfg.budget());
        require(work.cache_hit && work.physical_rows == 2, "cache contract drift");
        require_current_page_equal(hit, first, "hot content");
        auto other = access();
        other.policy_binding += "-new";
        require(sink.read_current(other, conversation(), cfg.budget(), first.continuation).status ==
            ReadStatus::InvalidContinuation, "policy change admitted stale token");
        auto prefix = sink.read_current_at(access(), conversation(), cfg.budget(), 2);
        require(prefix.messages.size() == 1 && prefix.status == ReadStatus::Complete, "prefix eviction");
        must_reject(store, cfg);
        must_reject(store, cfg);
    }
    Store reopened(cfg.path, false, true, cfg.cache * kMiB, cfg.fixture());
    must_reject(reopened, cfg);
    std::cout << "{\"generation_row\":" << generation << ",\"missing\":" << missing
        << ",\"hot_hit_skipped_damage\":true,\"after_eviction_refusals\":2,\"reopen_refused\":true}\n";
}

// A token is a frontier/output seek, not an authenticated partially folded map.
void retry(const Config& cfg, Id required) {
    require(required > 4096 && required <= 262144 && cfg.visits == 4096, "retry parameters");
    Store store(cfg.path, false, cfg.extended, cfg.cache * kMiB, cfg.fixture());
    Id frontier = 0;
    Token token;
    for(unsigned i = 0; i <= 12; ++i) {
        auto budget = cfg.budget();
        if(i == 11) budget.max_visited_records = required;
        reset();
        auto page = store.sink->read_current(access(), conversation(), budget, token);
        if(!i) frontier = page.commit_generation;
        require(frontier && page.commit_generation == frontier && page.continuation, "retry pin");
        if(i < 11 || (i == 12 && !cfg.cache)) {
            require(page.status == ReadStatus::BudgetExhausted && page.messages.empty() &&
                work.physical_rows == 8196 && page.visited_records == 4096 && !work.cached_live_bytes &&
                !current_experiment::verified, "retry changed progress or cache");
        } else {
            const bool hit = i == 12;
            require(page.status == ReadStatus::Partial && page.messages.size() == kPage &&
                page.messages.front().origin.entry.value() == (hit ? kPage + 1 : 1) &&
                hit == work.cache_hit && work.physical_rows == (hit ? 2 : 2 * required + 2),
                "retry failed to resume");
        }
        std::cout << "{\"attempt\":" << i << ",\"budget\":" << budget.max_visited_records;
        report(page);
        std::cout << "}\n";
        token = std::move(page.continuation);
    }
}
