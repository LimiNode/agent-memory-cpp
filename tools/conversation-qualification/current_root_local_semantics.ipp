// Included inside root_local_experiment after RootLocal is defined.
constexpr std::size_t kSemanticPage = 2;
constexpr std::size_t kCrashSource = 290001;
constexpr const char* kCrashText = "root-local-atomic-crash-marker";

std::vector<am::ConversationReadResult> semantic_oracle_pages(const am::IConversationHistory& history,
    const am::ConversationRef& conv) {
    std::vector<am::ConversationReadResult> result;
    std::optional<am::ConversationContinuation> continuation;
    do {
        auto page = history.read_current(access(), conv, limits(kSemanticPage, true), continuation);
        require(page.status == am::ConversationReadStatus::Complete ||
            page.status == am::ConversationReadStatus::Partial, "root-local independent oracle refused");
        continuation = page.continuation;
        result.push_back(std::move(page));
    } while(continuation);
    return result;
}

void semantic_controls(const std::string& path) {
    require(!std::filesystem::exists(path), "root-local semantic controls require a fresh environment");
    const auto a = conversation();
    const am::ConversationRef b{a.allocation_namespace, am::ConversationId{std::uint64_t{2}}};
    am::InMemoryConversationImportSink oracle(oracle_options());
    struct Pin final {
        std::uint64_t generation;
        am::ConversationRef conv;
        std::vector<am::ConversationReadResult> pages;
    };
    std::vector<Pin> pins;
    std::uint64_t generation = 0;
    {
        RootLocal store(path, true, true, kMiB);
        const auto remember = [&](const am::ConversationRef& conv) {
            pins.push_back({generation, conv, semantic_oracle_pages(oracle.history(), conv)});
        };
        const auto applied = [&](const am::ConversationWriteResult& actual, const am::ConversationWriteResult& expected) {
            require(actual.status == am::ConversationWriteStatus::Applied && expected.status == actual.status &&
                actual.ref == expected.ref && actual.commit_generation == generation + 1 &&
                expected.commit_generation == actual.commit_generation, "root-local write/oracle identity mismatch");
            generation = actual.commit_generation;
        };
        const auto targeted = [&](std::uint64_t entries) {
            const auto& work = store.write_work;
            require(work.roots == 1 && work.chain_entries == entries && work.canonical_rows <= 8 + 8 * entries &&
                work.derived_rows <= 16 + 2 * entries && work.derived_puts <= 8,
                "root-local write visited unrelated history or exceeded targeted work");
        };
        const auto admit = [&](const am::ConversationSourceObservation& input, std::uint64_t chain_entries) {
            const auto actual = store.sink->import_observation(access(), input);
            applied(actual, oracle.import_observation(access(), input));
            require(actual.ref.has_value(), "root-local admission missing exact ref");
            targeted(chain_entries);
            return *actual.ref;
        };
        const auto edit = [&](std::size_t source, const am::EntryRef& target, const char* text, std::uint64_t n) {
            auto input = observation(source, "");
            input.conversation = target.conversation;
            input.payload = am::ConversationEdited{target, {text, {}}};
            return admit(input, n);
        };
        const auto erase = [&](std::size_t source, const am::EntryRef& target, std::uint64_t n) {
            auto input = observation(source, "");
            input.conversation = target.conversation;
            input.payload = am::ConversationTombstoned{target};
            return admit(input, n);
        };
        const auto restore = [&](std::size_t source, const am::EntryRef& target, const am::EntryRef& retained,
            std::uint64_t n) {
            auto input = observation(source, "");
            input.conversation = target.conversation;
            input.payload = am::ConversationRestored{target, retained};
            return admit(input, n);
        };
        const auto correct = [&](const am::EntryRef& ref, const char* text, std::uint64_t n) {
            auto exact = store.sink->read_exact(access(), ref);
            require(exact.records.size() == 1, "root-local original revision missing");
            auto corrected = std::move(exact.records.front().envelope);
            corrected.metadata.ref.revision = am::EventRevision{ref.revision.value() + 1};
            auto& payload = std::get<am::ConversationPayload>(corrected.payload);
            if(auto* original = std::get_if<am::ConversationMessageCreated>(&payload)) original->content.text = text;
            else std::get<am::ConversationEdited>(payload).replacement.text = text;
            const auto actual = store.sink->correct(access(), corrected, ref.revision, "root-local-control");
            applied(actual, oracle.correct(access(), corrected, ref.revision, "root-local-control"));
            require(actual.ref.has_value(), "root-local Correction missing exact ref");
            targeted(n);
            return *actual.ref;
        };
        applied(store.sink->create_conversation(access(), a), oracle.create_conversation(access(), a));
        remember(a);
        applied(store.sink->create_conversation(access(), b), oracle.create_conversation(access(), b));
        remember(b);

        auto initial = observation(1, "first-stream-root");
        const auto a_root = admit(initial, 1);
        const auto start_a = generation;
        remember(a);
        const auto first = store.read(0, 0, false, kSemanticPage, a);
        require(!store.cache_hit, "first root-local read unexpectedly hit");
        require_current_page_equal(store.read(0, 0, false, kSemanticPage, a), first, "root-local cache changed page");
        require(store.cache_hit, "second root-local read missed retained page");

        auto second = observation(1, "second-stream-root");
        second.conversation = b; // Same external key and EntryId, distinct conversation identity.
        const auto b_root = admit(second, 1);
        require(a_root.entry == b_root.entry && a_root.conversation != b_root.conversation,
            "root-local EntryIds were treated as profile-global");
        require_current_page_equal(store.read(start_a, 0, false, kSemanticPage, a), first, "unrelated write broke pin");
        require(store.cache_hit, "unrelated write discarded exact pinned cache entry");
        const auto current_a = store.read(0, 0, false, kSemanticPage, a);
        require(!store.cache_hit && current_a.commit_generation == generation && !current_a.messages.empty() &&
            current_a.messages.front().origin == a_root,
            "latest read reused a previous profile frontier");
        remember(a);
        remember(b);

        const auto dead = admit(observation(2, "deleted-then-edited"), 1);
        const auto branched = admit(observation(3, "branch-root"), 1);
        for(std::size_t index = 0; index < 16; ++index) {
            static_cast<void>(admit(observation(20 + index, "unrelated-first-stream"), 1));
            auto other = observation(20 + index, "unrelated-second-stream");
            other.conversation = b;
            static_cast<void>(admit(other, 1));
        }
        const auto saved = edit(100, a_root, "frozen-edit", 2);
        const auto deleted = erase(101, saved, 3);
        remember(a);
        const auto restored = restore(102, deleted, saved, 4);
        const auto deleted_again = erase(103, restored, 5);
        const auto restored_twice = restore(104, deleted_again, restored, 6);
        const auto restored_generation = generation;
        remember(a);
        const auto pre_correction = store.read(restored_generation, 0, false, kSemanticPage, a);
        require(pre_correction.messages.size() == kSemanticPage, "root-local pre-Correction page not populated");
        const auto corrected_root = correct(a_root, "corrected-first-stream-root", 6);
        static_cast<void>(correct(saved, "replacement-is-not-Restore-input", 6));
        const auto corrected_page = store.read(0, 0, false, kSemanticPage, a);
        require(!store.cache_hit && corrected_page.messages.size() == kSemanticPage &&
            corrected_page.messages.front().origin == corrected_root && corrected_page.messages.front().state == restored_twice &&
            corrected_page.messages.front().content_ref == saved && corrected_page.messages.front().content &&
            corrected_page.messages.front().content->text == "frozen-edit", "Correction broke frozen Restore ancestry");
        require_current_page_equal(store.read(restored_generation, 0, false, kSemanticPage, a), pre_correction,
            "Correction changed historical pinned page");
        require(store.cache_hit, "Correction discarded exact historical cache entry");
        remember(a);

        const auto dead_state = erase(105, dead, 2);
        static_cast<void>(edit(106, dead_state, "must-not-revive", 3));
        static_cast<void>(edit(107, branched, "sibling-a", 2));
        static_cast<void>(edit(108, branched, "sibling-b", 3));
        static_cast<void>(erase(109, b_root, 2));
        const auto before_rollback = pins.size();
        remember(a);
        remember(b);

        // A no-op must bypass the injection behind the derived writes. Replay
        // returns the original admission generation even after a Correction.
        store.fail_before_commit = true;
        const auto replay = store.sink->import_observation(access(), initial);
        const auto reference_replay = oracle.import_observation(access(), initial);
        require(replay.status == am::ConversationWriteStatus::NoChange && reference_replay.status == replay.status &&
            replay.ref == a_root && replay.ref == reference_replay.ref && replay.commit_generation == start_a &&
            replay.commit_generation == reference_replay.commit_generation, "root-local replay changed the original witness");
        const auto conflict = store.sink->import_observation(access(), observation(1, "same-source-different-witness"));
        require(conflict.status == am::ConversationWriteStatus::Conflict && !conflict.ref,
            "root-local conflicting replay published or leaked an identity");
        auto exact = store.sink->read_exact(access(), corrected_root);
        require(exact.records.size() == 1, "root-local NoChange Correction target missing");
        auto unchanged = std::move(exact.records.front().envelope);
        unchanged.metadata.ref.revision = am::EventRevision{corrected_root.revision.value() + 1};
        const auto no_change = store.sink->correct(access(), unchanged, corrected_root.revision, "root-local-control");
        require(no_change.status == am::ConversationWriteStatus::NoChange && no_change.ref == corrected_root &&
            no_change.commit_generation == generation, "root-local NoChange Correction published");
        auto retry_input = observation(110, "rollback-then-retry");
        bool is_rolled_back = false;
        try { static_cast<void>(store.sink->import_observation(access(), retry_input)); }
        catch(const std::runtime_error& error) { is_rolled_back = std::string{error.what()} == "injected atomic root-local rollback"; }
        require(is_rolled_back, "root-local rollback injection did not execute");
        store.fail_before_commit = false;
        require_current_page_equal(store.read(0, 0, false, kSemanticPage, a), pins[before_rollback].pages.front(),
            "root-local partial publication escaped rollback");
        static_cast<void>(admit(retry_input, 1));
        remember(a);

        auto concurrent_a = observation(111, "concurrent-first-stream");
        auto concurrent_b = observation(111, "concurrent-second-stream");
        concurrent_b.conversation = b;
        am::ConversationWriteResult out_a, out_b;
        std::exception_ptr error_a, error_b;
        auto writer_a = std::thread([&] {
            try { out_a = store.sink->import_observation(access(), concurrent_a); }
            catch(...) { error_a = std::current_exception(); }
        });
        auto writer_b = std::thread([&] {
            try { out_b = store.sink->import_observation(access(), concurrent_b); }
            catch(...) { error_b = std::current_exception(); }
        });
        writer_a.join();
        writer_b.join();
        if(error_a) std::rethrow_exception(error_a);
        if(error_b) std::rethrow_exception(error_b);
        if(out_a.commit_generation < out_b.commit_generation) {
            applied(out_a, oracle.import_observation(access(), concurrent_a));
            remember(a);
            remember(b);
            applied(out_b, oracle.import_observation(access(), concurrent_b));
        } else {
            applied(out_b, oracle.import_observation(access(), concurrent_b));
            remember(a);
            remember(b);
            applied(out_a, oracle.import_observation(access(), concurrent_a));
        }
        remember(a);
        remember(b);
    }

    std::size_t oracle_pages = 0;
    std::uint64_t one_page_capacity = 0;
    {
        RootLocal reopened(path, false, false, kMiB);
        reopened.scrub_projection(a);
        reopened.scrub_projection(b);
        for(const bool is_strict : {false, true}) for(const auto& pin : pins) {
            std::uint64_t seek = 0;
            for(const auto& expected : pin.pages) {
                const auto actual = reopened.read(pin.generation, seek, is_strict, kSemanticPage, pin.conv);
                require_current_page_equal(actual, expected, "root-local pinned multi-conversation oracle mismatch");
                if(!actual.messages.empty()) seek = actual.messages.back().origin.entry.value();
                ++oracle_pages;
            }
        }
    }
    {
        RootLocal sizing(path, false, false, kMiB);
        static_cast<void>(sizing.read(0, 0, false, 1, a));
        const auto a_bytes = sizing.cache_bytes;
        static_cast<void>(sizing.read(0, 0, false, 1, b));
        require(a_bytes && sizing.cache_bytes > a_bytes, "root-local cache did not retain both conversation keys");
        one_page_capacity = std::max(a_bytes, sizing.cache_bytes - a_bytes);
    }
    {
        RootLocal bounded(path, false, false, one_page_capacity);
        const auto first = bounded.read(0, 0, false, 1, a);
        require(!bounded.cache_hit, "empty bounded cache hit");
        static_cast<void>(bounded.read(0, 0, false, 1, a));
        require(bounded.cache_hit, "bounded cache could not hold one page");
        static_cast<void>(bounded.read(0, 0, false, 1, b));
        require(!bounded.cache_hit && bounded.cache_bytes <= one_page_capacity, "bounded cache exceeded capacity");
        const auto refetched = bounded.read(0, 0, false, 1, a);
        require(!bounded.cache_hit && bounded.cache_bytes <= one_page_capacity, "older page was not evicted");
        require_current_page_equal(refetched, first, "cache eviction changed exact root-local page");
    }
    std::cout << "{\"mode\":\"root-local-semantic-controls\",\"oracle_pages\":" << oracle_pages
        << ",\"final_generation\":" << generation << ",\"conversations\":2,\"controls\":[\"global-generation-local-entry\","
        << "\"targeted-work\",\"exact-restore-chain\",\"sibling-ambiguity\",\"edit-after-tombstone\",\"pinned-correction\","
        << "\"replay-no-change-conflict\",\"rollback-retry\",\"concurrent-writers\",\"reopen\",\"bounded-cache-eviction\"],\"passed\":true}\n";
}

void semantic_crash(const std::string& path, bool is_after) {
    require(std::filesystem::exists(path), "root-local crash control requires a prepared copy");
    RootLocal writer(path, false, true);
    writer.crash_before_commit = !is_after;
    writer.crash_after_commit = is_after;
    static_cast<void>(writer.sink->import_observation(access(), observation(kCrashSource, kCrashText)));
    throw std::runtime_error("root-local crash hook was not reached");
}

void semantic_crash_reopen(const std::string& path, std::uint64_t generation_before, bool is_after) {
    RootLocal reopened(path, false, true);
    const auto expected_generation = generation_before + (is_after ? 1 : 0);
    const auto page = reopened.read(0, 0, true, 128);
    require(page.status == am::ConversationReadStatus::Complete && page.commit_generation == expected_generation,
        "root-local crash reopen frontier mismatch");
    const auto markers = std::count_if(page.messages.begin(), page.messages.end(), [](const auto& message) {
        return message.content && message.content->text == kCrashText;
    });
    require(markers == (is_after ? 1 : 0), "root-local crash marker not atomic");
    // Test the witness as well as Current. After commit, exact replay bypasses
    // the injection. Before commit, the same source must be a fresh admission
    // and is deliberately rolled back again so this check leaves no new rows.
    reopened.fail_before_commit = true;
    bool is_witness_atomic = false;
    try {
        const auto replay = reopened.sink->import_observation(access(), observation(kCrashSource, kCrashText));
        is_witness_atomic = is_after && replay.status == am::ConversationWriteStatus::NoChange && replay.ref &&
            replay.commit_generation == expected_generation;
    } catch(const std::runtime_error& error) {
        is_witness_atomic = !is_after && std::string{error.what()} == "injected atomic root-local rollback";
    }
    require(is_witness_atomic, "root-local crash witness not atomic");
    reopened.fail_before_commit = false;
    reopened.scrub_projection();
    reopened.scrub_projection({conversation().allocation_namespace, am::ConversationId{std::uint64_t{2}}});
    std::cout << "{\"mode\":\"root-local-crash-reopen\",\"generation\":" << expected_generation
        << ",\"crash_markers\":" << markers << ",\"source_witness_atomic\":true,\"scrub_passed\":true,\"passed\":true}\n";
}
