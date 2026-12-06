// Included only in the experimental qualification executable after the legacy
// checkpoint implementation and the independent oracle comparator.
namespace projection_experiment {

void checkpoint_prepare_controls(const std::string& path, unsigned interval) {
    require(interval == 128 || interval == 1024, "checkpoint controls require interval 128 or 1024");
    require(!std::filesystem::exists(path), "checkpoint controls require a fresh environment");
    constexpr std::size_t page = 32;
    const auto read_limits = limits(page, true);
    am::InMemoryConversationImportSink oracle(oracle_options());
    std::map<std::uint64_t, am::ConversationReadResult> expected;
    am::EntryRef root, restored_origin, edited, corrected_root;
    std::uint64_t generation = 1;
    std::size_t source = 0;
    {
        // Only canonical history is written here. No projection callback or DBI
        // is installed before both representation Corrections have committed.
        Store canonical(path, true);
        const auto a = canonical.sink->create_conversation(access(), conversation());
        const auto b = oracle.create_conversation(access(), conversation());
        require(a.status == am::ConversationWriteStatus::Applied && b.status == a.status &&
            a.commit_generation == generation && b.commit_generation == generation, "checkpoint control create");
        const auto remember = [&] {
            auto first = oracle.history().read_current(access(), conversation(), read_limits);
            require(first.status == am::ConversationReadStatus::Complete ||
                first.status == am::ConversationReadStatus::Partial, "checkpoint oracle Current refused");
            expected.emplace(generation, std::move(first));
        };
        const auto admit = [&](const am::ConversationSourceObservation& input) {
            const auto actual = canonical.sink->import_observation(access(), input);
            const auto reference = oracle.import_observation(access(), input);
            require(actual.status == am::ConversationWriteStatus::Applied && reference.status == actual.status &&
                actual.ref && reference.ref == actual.ref && actual.commit_generation == generation + 1 &&
                reference.commit_generation == actual.commit_generation, "checkpoint control admission");
            generation = actual.commit_generation;
            return *actual.ref;
        };
        const auto correct = [&](const am::EntryRef& target, const char* text) {
            auto exact = canonical.sink->read_exact(access(), target);
            require(exact.records.size() == 1, "checkpoint control original missing");
            auto corrected = std::move(exact.records.front().envelope);
            corrected.metadata.ref.revision = am::EventRevision{target.revision.value() + 1};
            auto& payload = std::get<am::ConversationPayload>(corrected.payload);
            if(auto* message = std::get_if<am::ConversationMessageCreated>(&payload)) message->content.text = text;
            else std::get<am::ConversationEdited>(payload).replacement.text = text;
            const auto actual = canonical.sink->correct(access(), corrected, target.revision, "checkpoint-control");
            const auto reference = oracle.correct(access(), corrected, target.revision, "checkpoint-control");
            require(actual.status == am::ConversationWriteStatus::Applied && reference.status == actual.status &&
                actual.ref && reference.ref == actual.ref && actual.commit_generation == generation + 1 &&
                reference.commit_generation == actual.commit_generation, "checkpoint control correction");
            generation = actual.commit_generation;
            return *actual.ref;
        };
        const auto fill_until = [&](std::uint64_t frontier) {
            while(generation < frontier) static_cast<void>(admit(observation(++source, "unrelated-root")));
        };

        remember();
        root = admit(observation(++source, "original-root"));
        restored_origin = admit(observation(++source, "restore-origin"));
        auto input = observation(++source, "");
        input.payload = am::ConversationEdited{restored_origin, {"retained-edit-v1", {}}};
        edited = admit(input);
        input = observation(++source, "");
        input.payload = am::ConversationTombstoned{edited};
        const auto deleted = admit(input);
        input = observation(++source, "");
        input.payload = am::ConversationRestored{deleted, edited};
        const auto restored = admit(input);
        input = observation(++source, "");
        input.payload = am::ConversationTombstoned{restored};
        const auto deleted_again = admit(input);
        input = observation(++source, "");
        input.payload = am::ConversationRestored{deleted_again, restored};
        static_cast<void>(admit(input));
        fill_until(interval - 1);
        remember();
        fill_until(interval);
        remember();
        corrected_root = correct(root, "corrected-root");
        remember();
        static_cast<void>(correct(edited, "new-edit-representation"));
        remember();
        fill_until(interval + 3);
        remember();
        fill_until(2 * interval - 1);
        remember();
        fill_until(2 * interval);
        remember();
    }
    prepare(path, interval, false);
    Projection projection(path, interval, false);
    {
        auto txn = projection.context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto profile = projection.profile(txn.handle());
        for(const auto correction : {interval + 1, interval + 2}) {
            const auto row = projection.selected(txn.handle(), profile, 1, 0, correction);
            require(row && row->first == correction, "prepared correction checkpoint missing");
        }
    }
    std::size_t pages_checked = 0;
    for(const bool is_strict : {false, true}) for(const auto& item : expected) {
        const auto frontier = item.first;
        const auto actual = projection.read(frontier, 0, is_strict, page);
        require_current_page_equal(actual, item.second, "corrected-history checkpoint disagrees with oracle");
        if(frontier >= interval - 1) {
            const bool is_corrected = frontier > interval;
            require(actual.messages.size() >= 2 && actual.messages[0].origin == (is_corrected ? corrected_root : root) &&
                actual.messages[0].content && actual.messages[0].content->text ==
                    (is_corrected ? "corrected-root" : "original-root"), "incorrect pinned root representation");
            const auto& retained = actual.messages[1];
            require(retained.origin == restored_origin && retained.content_ref == edited && retained.content &&
                retained.content->text == "retained-edit-v1", "Restore chain lost its frozen exact revision");
        }
        ++pages_checked;
    }
    std::cout << "{\"mode\":\"projection-checkpoint-prepare-controls\",\"interval\":" << interval
        << ",\"final_generation\":" << generation << ",\"preexisting_corrections\":2,\"oracle_pages\":" << pages_checked
        << ",\"exact_retained_content\":true,\"passed\":true}\n";
}

} // namespace projection_experiment
