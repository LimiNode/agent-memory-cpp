// Real process exits on a fresh synthetic fixture. Never resume from RAM
// after reopening; only the committed canonical observations are durable.
int crash_stage = 0;
void before(cd::WriteStep step) {
    if(crash_stage == 1 && step == cd::WriteStep::BeforeCommit) std::_Exit(71);
}
void after() noexcept {
    if(crash_stage == 2) std::_Exit(72);
}
am::ConversationSourceObservation restored() {
    auto input = observation(99, "");
    input.payload = am::ConversationRestored{Key{98, 1}.ref(), Key{97, 1}.ref()};
    return input;
}
void seed_failure(const std::string& path, int stage) {
    require(stage >= 1 && stage <= 3 && !std::filesystem::exists(path) &&
        !std::filesystem::exists(path + "-lck"), "fresh controlled path required");
    FixtureOptions f;
    f.hooks.before_commit_step = before;
    f.hooks.after_commit = after;
    Store store(path, true, true, 0, f);
    auto& sink = *store.sink;
    const auto applied = am::ConversationWriteStatus::Applied;
    require(sink.create_conversation(access(), conversation()).status == applied, "create");
    for(Id i = 1; i <= 96; ++i)
        require(sink.import_observation(access(), observation(i, "body")).status == applied, "root");
    auto edit = observation(97, "");
    edit.payload = am::ConversationEdited{Key{1, 1}.ref(), {"original edit", {}}};
    require(sink.import_observation(access(), edit).status == applied, "edit");
    auto tombstone = observation(98, "");
    tombstone.payload = am::ConversationTombstoned{Key{97, 1}.ref()};
    require(sink.import_observation(access(), tombstone).status == applied, "tombstone");
    auto result = sink.read_exact(access(), Key{97, 1}.ref());
    auto& env = result.records.at(0).envelope;
    env.metadata.ref = Key{97, 2}.ref();
    std::get<am::ConversationEdited>(std::get<am::ConversationPayload>(env.payload)).replacement.text =
        "later representation";
    require(sink.correct(access(), env, am::EventRevision{Id{1}}, "representation").status == applied, "CAS");
    auto cp = [&] {
        Read read(store);
        Checkpoint prefix(store, read);
        advance(prefix, read, 100);
        return prefix;
    }();
    crash_stage = stage;
    const auto write = sink.import_observation(access(), restored());
    require(write.status == applied && write.commit_generation == 101 && stage == 3, "missing exit boundary");
    {
        Read read(store);
        require(read.snapshot == cp.snapshot + 1 && read.profile.incarnation == cp.incarnation, "snapshot");
        Tail patch(cp, 101);
        advance(patch, read, 101);
        require(patch.events.size() == 1 && patch.roots.size() == 1, "nonlocal restore");
        for(const auto& item : patch.events) cp.put(item.first, item.second);
        for(const auto& item : patch.roots) cp.update(item.first, item.second);
        cp.frontier = patch.frontier;
        cp.snapshot = read.snapshot;
    }
    const auto page = probe(store, cp, 101, 0, Integrity::Selected, false);
    require(page.messages.front().content_ref == Key{97, 1}.ref(), "wrong retained state");
    std::_Exit(73);
}
void verify_failure(const std::string& path, int stage) {
    require(stage >= 1 && stage <= 3 && std::filesystem::is_regular_file(path), "missing interrupted fixture");
    Store store(path, false);
    auto& sink = *store.sink;
    const auto lim = limits(kPage, true);
    const auto before_retry = sink.read_current(access(), conversation(), lim);
    const bool committed = stage != 1;
    require(before_retry.commit_generation == (committed ? 101U : 100U) &&
        before_retry.messages.front().status == (committed ? Status::Live : Status::Deleted),
        "wrong recovery frontier");
    const auto start = Clock::now();
    auto cp = [&] {
        Read read(store);
        Checkpoint prefix(store, read);
        advance(prefix, read, read.profile.generation);
        require(prefix.frontier == before_retry.commit_generation && prefix.entries() == (committed ? 99U : 98U),
            "partial admission");
        return prefix;
    }();
    const auto rebuilt_ms = elapsed(start);
    const auto actual = probe(store, cp, cp.frontier, 0, Integrity::Full, false);
    require_current_page_equal(actual, before_retry, "recovery diverged");
    const auto retry = sink.import_observation(access(), restored());
    require(retry.status == (committed ? am::ConversationWriteStatus::NoChange : am::ConversationWriteStatus::Applied)
        && retry.ref == Key{99, 1}.ref() && retry.commit_generation == 101, "lost acknowledgement");
    const auto repeated = sink.import_observation(access(), restored());
    require(repeated.status == am::ConversationWriteStatus::NoChange && repeated.ref == retry.ref &&
        repeated.commit_generation == 101, "duplicate restore");
    const auto visible = sink.read_current(access(), conversation(), lim);
    require(visible.messages.front().content_ref == Key{97, 1}.ref() &&
        visible.messages.front().content->text == "original edit" && visible.commit_generation == 101,
        "recovery retargeted restore");
    const auto pinned = sink.read_current_at(access(), conversation(), lim, 100);
    require(pinned.messages.front().status == Status::Deleted, "old pin changed");
    for(Id i : {100, 101}) require(sink.import_observation(access(), observation(i, "gap")).status ==
        am::ConversationWriteStatus::Applied, "gap write");
    refused([&]{ (void)probe(store, cp, 103, 0, Integrity::Selected, false); }, "unobserved gap accepted");
    auto fresh = [&] {
        Read read(store);
        Checkpoint prefix(store, read);
        advance(prefix, read, 103);
        return prefix;
    }();
    require_current_page_equal(probe(store, fresh, 103, 0, Integrity::Full, false),
        sink.read_current(access(), conversation(), lim), "gap rebuild");
    std::cout << "{\"stage\":" << stage << ",\"survived\":" << committed
        << ",\"recovered_frontier\":" << before_retry.commit_generation << ",\"rebuild_ms\":"
        << rebuilt_ms << ",\"retry_generation\":101,\"duplicate\":false,\"gap_refused\":true}\n";
}
