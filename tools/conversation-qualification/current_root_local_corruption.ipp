// Included inside root_local_experiment. Every mutation is confined to a child
// copy of a freshly authored, oracle-checked experiment fixture.
struct CorruptionFixture final {
    am::EntryRef root, other, hidden, other_edit, selected;
    std::array<std::uint64_t, 3> root_versions{};
    am::ConversationReadResult current, historical;
};

struct FutureRevisionFixture final {
    am::EntryRef root, corrected, other, independent;
    std::uint64_t selected_root_generation = 0;
    std::uint64_t historical_frontier = 0;
    std::uint64_t query_frontier = 0;
    am::ConversationReadResult current, historical;
};

CorruptionFixture make_corruption_fixture(const std::string& path) {
    RootLocal store(path, true, true);
    require(store.sink->create_conversation(access(), conversation()).status ==
        am::ConversationWriteStatus::Applied, "root-local corruption fixture create");
    CorruptionFixture result;
    const auto write = [&](const am::ConversationSourceObservation& input, am::EntryRef& ref) {
        const auto written = store.sink->import_observation(access(), input);
        require(written.status == am::ConversationWriteStatus::Applied && written.ref.has_value(),
            "root-local corruption fixture import");
        ref = *written.ref;
        return written.commit_generation;
    };
    const auto edit = [&](const am::EntryRef& target, std::size_t id, const char* text, am::EntryRef& ref) {
        auto input = observation(id, "");
        input.payload = am::ConversationEdited{target, {text, {}}};
        return write(input, ref);
    };
    result.root_versions[0] = write(observation(1, "origin A"), result.root);
    write(observation(2, "origin B"), result.other);
    result.root_versions[1] = edit(result.root, 3, "older A", result.hidden);
    edit(result.other, 4, "current B", result.other_edit);
    result.root_versions[2] = edit(result.hidden, 5, "current A", result.selected);
    result.current = store.canonical_read();
    result.historical = store.canonical_read(result.root_versions[1]);
    require(result.current.messages.size() == 2 && result.historical.messages.size() == 2 &&
        result.current.messages.front().state == result.selected &&
        result.historical.messages.front().state == result.hidden,
        "root-local corruption fixture needs two roots and distinct retained A versions");
    require_current_page_equal(store.read(0, 0, false), result.current, "healthy root-local fixture differs");
    require_current_page_equal(store.read(result.root_versions[1], 0, false), result.historical,
        "healthy pinned root-local fixture differs");
    store.scrub_projection();
    return result;
}

FutureRevisionFixture make_future_revision_fixture(const std::string& path) {
    RootLocal store(path, true, true);
    require(store.sink->create_conversation(access(), conversation()).status ==
        am::ConversationWriteStatus::Applied, "future-revision fixture create");
    FutureRevisionFixture result;
    const auto write = [&](const am::ConversationSourceObservation& input, am::EntryRef& ref) {
        const auto written = store.sink->import_observation(access(), input);
        require(written.status == am::ConversationWriteStatus::Applied && written.ref.has_value(),
            "future-revision fixture import");
        ref = *written.ref;
        return written.commit_generation;
    };
    result.selected_root_generation = write(observation(1, "origin A"), result.root);
    result.historical_frontier = write(observation(2, "origin B"), result.other);

    auto exact = store.sink->read_exact(access(), result.root);
    require(exact.status == am::ConversationReadStatus::Complete && exact.records.size() == 1,
        "future-revision fixture exact origin");
    auto corrected = std::move(exact.records.front().envelope);
    corrected.metadata.ref.revision = am::EventRevision{result.root.revision.value() + 1};
    auto& payload = std::get<am::ConversationPayload>(corrected.payload);
    require(std::holds_alternative<am::ConversationMessageCreated>(payload),
        "future-revision fixture origin family");
    std::get<am::ConversationMessageCreated>(payload).content.text = "corrected A";
    const auto correction = store.sink->correct(access(), corrected, result.root.revision,
        "future-root-generation");
    require(correction.status == am::ConversationWriteStatus::Applied && correction.ref.has_value(),
        "future-revision fixture correction");
    result.corrected = *correction.ref;
    result.query_frontier = correction.commit_generation;
    write(observation(3, "independent C"), result.independent);

    result.current = store.canonical_read();
    result.historical = store.canonical_read(result.historical_frontier);
    require(result.current.messages.size() == 3 && result.historical.messages.size() == 2 &&
        result.current.messages.front().state == result.corrected &&
        result.historical.messages.front().state == result.root,
        "future-revision fixture needs retained same-entry revisions");
    require_current_page_equal(store.read(0, 0, false), result.current,
        "healthy future-revision current differs");
    require_current_page_equal(store.read(result.historical_frontier, 0, false), result.historical,
        "healthy future-revision historical differs");
    store.scrub_projection();
    return result;
}

void erase_control_row(MDBX_txn* txn, MDBX_dbi table, const Buffer& entry) {
    auto encoded = raw(bytes(entry));
    checked(mdbx_del(txn, table, &encoded, nullptr)); // Missing precondition is a test failure.
}

void alter_control_canonical_row(MDBX_txn* txn, RootLocal& store, const am::EntryRef& event) {
    const auto k = cd::encode_revision_key({event.conversation.id, event.entry, event.revision});
    auto input = raw(bytes(k)); MDBX_val value{};
    checked(mdbx_get(txn, store.events, &input, &value));
    const auto* start = static_cast<const std::uint8_t*>(value.iov_base);
    Buffer changed(start, start + value.iov_len);
    require(!changed.empty(), "empty canonical corruption fixture record");
    changed.back() ^= 1U;
    auto output = raw(bytes(changed));
    checked(mdbx_put(txn, store.events, &input, &output, MDBX_UPSERT));
}

void alter_control_index(RootLocal& store, const CorruptionFixture& fixture, const std::string& kind) {
    auto txn = store.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    auto* handle = txn.handle();
    const auto p = store.profile(handle);
    const auto slots = store.publication(handle, p, p.generation);
    require(slots.size() == 1 && slots.front().conv == conversation().id.value() &&
        slots.front().roots == 2 && p.generation == fixture.root_versions.back(),
        "unexpected corruption fixture profile");
    const auto& s = slots.front();
    const auto a = fixture.root.entry.value();
    const bool historical_future = kind == "same-root-future-revision";
    const auto version = historical_future
        ? fixture.root_versions[1]
        : store.root_version(handle, p, s, a);
    require(historical_future || version == fixture.root_versions.back(),
        "fixture root directory must select latest A");
    const auto published = key(Kind::Published, 0, 0, p.generation);
    if(kind == "all-root-versions-removed") {
        for(const auto previous : fixture.root_versions)
            erase_control_row(handle, store.dbi, key(Kind::Root, s.conv, a, previous));
    } else if(kind == "latest-root-version-removed") {
        // Verify there really is a valid, different predecessor to avoid a
        // vacuous test of a lookup that tries to fall back to an older row.
        const auto old = store.root_row(handle, p, s, a, fixture.root_versions[1]);
        require(old.state.view.state == fixture.hidden, "expected valid older A state");
        erase_control_row(handle, store.dbi, key(Kind::Root, s.conv, a, version));
    } else if(kind == "directory-node-removed") {
        erase_control_row(handle, store.dbi, key(Kind::Directory, s.conv, 1, s.directory));
    } else if(kind == "incomplete-enumeration") {
        // The modified leaf still has a valid wrapper and consistent other
        // child. Its unchanged parent commits a count that cannot be met.
        Pointer pointer{s.directory, s.roots};
        std::uint64_t heap = 1;
        for(unsigned level = 0; level < 3; ++level) {
            const auto digit = ((a - 1) >> (12 - 4 * level)) & 15;
            pointer = store.node(handle, p, s.conv, heap, pointer)[digit];
            heap = 16 * heap + digit;
        }
        auto leaf = store.node(handle, p, s.conv, heap, pointer);
        const auto digit = (a - 1) & 15;
        require(pointer.roots == 2 && leaf[digit].roots == 1, "fixture A/B must share a leaf");
        leaf[digit] = {};
        Writer body;
        for(const auto& child : leaf) { body.number(child.version); body.number(child.roots); }
        store.put(handle, p, key(Kind::Directory, s.conv, heap, pointer.version), body.data, true);
    } else if(kind == "publication-removed") {
        erase_control_row(handle, store.dbi, published);
    } else if(kind == "publication-frontier" || kind == "publication-counts") {
        Writer body;
        body.number(p.generation - (kind == "publication-frontier" ? 1 : 0));
        body.number(slots.size());
        body.number(p.entry_count + (kind == "publication-counts" ? 1 : 0));
        body.number(s.conv); body.number(s.created); body.number(s.next);
        body.number(s.roots); body.number(s.directory);
        store.put(handle, p, published, body.data, true);
    } else if(kind == "selected-membership-removed" || kind == "hidden-chain-membership-removed") {
        const auto& ref = kind == "selected-membership-removed" ? fixture.selected : fixture.hidden;
        erase_control_row(handle, store.dbi, key(Kind::Member, s.conv, ref.entry.value(), 0));
    } else if(kind == "cross-root-state") {
        auto own = store.root_row(handle, p, s, a, version);
        const auto b = fixture.other.entry.value();
        const auto foreign = store.root_row(handle, p, s, b, store.root_version(handle, p, s, b));
        require(foreign.state.view.state == fixture.other_edit && fixture.other_edit.entry.value() <= own.tail,
            "cross-root reference must pass the ordinary entry bound");
        own.state.view.state = foreign.state.view.state;
        own.state.view.content_ref = foreign.state.view.content_ref;
        own.state.state_bytes = foreign.state.state_bytes;
        own.state.content_bytes = foreign.state.content_bytes;
        Writer body;
        body.number(own.tail); body.number(own.count);
        const auto encoded = encode_root(own.state, conversation());
        body.data.insert(body.data.end(), encoded.begin(), encoded.end());
        store.put(handle, p, key(Kind::Root, s.conv, a, version), body.data, true);
    } else if(historical_future) {
        // Keep the historical root-row key and wrapper valid, but point its
        // state/content at the later same-root revision. The pinned frontier
        // must reject this by the root-publication generation predicate.
        auto historical = store.root_row(handle, p, s, a, version);
        const auto latest = store.root_row(handle, p, s, a, fixture.root_versions.back());
        historical.state.view.state = latest.state.view.state;
        historical.state.view.content_ref = latest.state.view.content_ref;
        historical.state.state_bytes = latest.state.state_bytes;
        historical.state.content_bytes = latest.state.content_bytes;
        Writer body;
        body.number(historical.tail); body.number(historical.count);
        const auto encoded = encode_root(historical.state, conversation());
        body.data.insert(body.data.end(), encoded.begin(), encoded.end());
        store.put(handle, p, key(Kind::Root, s.conv, a, version), body.data, true);
    } else {
        require(kind == "direct-canonical-event" || kind == "hidden-canonical-event", "unknown corruption control");
        alter_control_canonical_row(handle, store, kind == "direct-canonical-event" ? fixture.selected : fixture.hidden);
    }
    txn.commit();
}

void alter_future_revision_index(RootLocal& store, const FutureRevisionFixture& fixture) {
    auto txn = store.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    auto* handle = txn.handle();
    const auto p = store.profile(handle);
    const auto slots = store.publication(handle, p, fixture.query_frontier);
    require(slots.size() == 1 && slots.front().conv == conversation().id.value() &&
        p.generation > fixture.query_frontier, "future-revision publication profile");
    const auto& s = slots.front();
    const auto root = fixture.root.entry.value();
    Pointer pointer{s.directory, s.roots};
    std::uint64_t heap = 1;
    for(unsigned level = 0; level < 4; ++level) {
        const auto digit = ((root - 1) >> (12 - 4 * level)) & 15;
        auto children = store.node(handle, p, s.conv, heap, pointer);
        if(level == 3) {
            require(children[digit].version == fixture.query_frontier && children[digit].roots == 1,
                "future-revision leaf does not select query publication");
            children[digit].version = fixture.selected_root_generation;
            Writer body;
            for(const auto& child : children) { body.number(child.version); body.number(child.roots); }
            store.put(handle, p, key(Kind::Directory, s.conv, heap, s.directory), body.data, true);
        } else {
            pointer = children[digit];
            heap = 16 * heap + digit;
        }
    }
    auto historical = store.root_row(handle, p, s, root, fixture.selected_root_generation);
    require(historical.state.view.state == fixture.root && historical.tail == root,
        "future-revision historical root precondition");
    const auto corrected = store.root_row(handle, p, s, root, fixture.query_frontier);
    historical.state.view.state = corrected.state.view.state;
    historical.state.view.content_ref = corrected.state.view.content_ref;
    historical.state.state_bytes = corrected.state.state_bytes;
    historical.state.content_bytes = corrected.state.content_bytes;
    Writer body;
    body.number(historical.tail); body.number(historical.count);
    const auto encoded = encode_root(historical.state, conversation());
    body.data.insert(body.data.end(), encoded.begin(), encoded.end());
    store.put(handle, p, key(Kind::Root, s.conv, root, fixture.selected_root_generation), body.data, true);
    txn.commit();
}

template <typename Operation>
bool corruption_refused(const Operation& operation) {
    try { operation(); }
    catch(const std::runtime_error&) { return true; }
    return false;
}

template <typename Read>
bool corruption_read_refused(const Read& operation, const am::ConversationReadResult& expected) {
    am::ConversationReadResult result;
    if(corruption_refused([&] { result = operation(); })) return true;
    if(result.status != am::ConversationReadStatus::Complete && result.status != am::ConversationReadStatus::Partial) {
        require(result.messages.empty() && result.records.empty() && !result.continuation,
            "root-local refused corruption read leaked partial output");
        return true;
    }
    require_current_page_equal(result, expected, "corruption read silently changed Current output");
    return false;
}

void corruption_controls(const std::string& path) {
    require(!std::filesystem::exists(path), "root-local corruption controls require fresh environment");
    const auto fixture = make_corruption_fixture(path);
    std::cout << "{\"mode\":\"projection-corruption-controls\",\"interval\":" << kMode << ",\"cases\":[";
    bool comma = false;
    for(const std::string kind : {"all-root-versions-removed", "latest-root-version-removed", "directory-node-removed",
        "incomplete-enumeration", "publication-removed", "publication-frontier", "publication-counts",
        "selected-membership-removed", "hidden-chain-membership-removed", "cross-root-state",
        "same-root-future-revision", "direct-canonical-event", "hidden-canonical-event", "uncoordinated-canonical-writer"}) {
        if(kind == "same-root-future-revision") {
            const auto future_source = path + ".same-root-source.mdbx";
            const auto copy = path + ".same-root-future-revision.mdbx";
            require(!std::filesystem::exists(future_source), "future-revision source must be fresh");
            const auto future = make_future_revision_fixture(future_source);
            require(!std::filesystem::exists(copy) && std::filesystem::copy_file(future_source, copy),
                "future-revision corruption copy must be fresh");
            bool historical_future_refused = false;
            bool scrub_refused = false;
            {
                RootLocal cached(copy, false, false, kMiB);
                require_current_page_equal(cached.read(0, 0, false), future.current,
                    "future-revision cache priming differs");
                alter_future_revision_index(cached, future);
            }
            {
                RootLocal fresh(copy, false, false);
                require_current_page_equal(fresh.read(0, 0, false), future.current,
                    "future-revision latest read changed");
                historical_future_refused = corruption_read_refused(
                    [&] { return fresh.read(future.query_frontier, 0, false); }, future.historical);
                require(historical_future_refused,
                    "historical root accepted a later same-entry revision");
                scrub_refused = corruption_refused([&] { fresh.scrub_projection(); });
            }
            require(!scrub_refused,
                "latest-only scrub unexpectedly claimed historical-row coverage");
            if(comma) std::cout << ',';
            comma = true;
            std::cout << "{\"kind\":\"same-root-future-revision\",\"historical_future_refused\":"
                << historical_future_refused << ",\"projection_scrub_refused\":" << scrub_refused << '}';
            continue;
        }
        const auto copy = path + "." + kind + ".mdbx";
        require(!std::filesystem::exists(copy) && std::filesystem::copy_file(path, copy),
            "root-local corruption copy must be fresh");
        bool warm_refused = false, warm_hit = false, strict_refused = false, fresh_refused = false;
        bool scrub_refused = false, pinned_predecessor_ok = false, historical_future_refused = false;
        bool update_refused_without_commit = false;
        {
            RootLocal cached(copy, false, false, kMiB);
            require_current_page_equal(cached.read(0, 0, false), fixture.current, "cache priming differs");
            require(!cached.cache_hit && cached.cache_bytes, "first corruption-control read must prime cache");
            if(kind == "uncoordinated-canonical-writer") {
                require(cached.sink->import_observation(access(), observation(100, "unpublished generation")).status ==
                    am::ConversationWriteStatus::Applied, "uncoordinated writer did not commit");
                require(corruption_refused([&] {
                    static_cast<void>(cached.read(fixture.current.commit_generation, 0, false));
                }), "retained pin hid an uncoordinated writer");
            } else alter_control_index(cached, fixture, kind);
            warm_refused = corruption_read_refused([&] { return cached.read(0, 0, false); }, fixture.current);
            warm_hit = cached.cache_hit;
            strict_refused = corruption_read_refused([&] { return cached.read(0, 0, true); }, fixture.current);
        }
        {
            const bool hidden_chain = kind == "hidden-chain-membership-removed";
            RootLocal fresh(copy, false, hidden_chain);
            fresh_refused = corruption_read_refused([&] { return fresh.read(0, 0, false); }, fixture.current);
            require(!fresh.cache_hit, "fresh corruption-control read unexpectedly hit cache");
            scrub_refused = corruption_refused([&] { fresh.scrub_projection(); });
            if(kind == "latest-root-version-removed") {
                pinned_predecessor_ok = !corruption_read_refused(
                    [&] { return fresh.read(fixture.root_versions[1], 0, false); }, fixture.historical);
                require(pinned_predecessor_ok, "deleted latest row changed valid historical frontier");
            }
            if(kind == "same-root-future-revision") {
                historical_future_refused = corruption_read_refused(
                    [&] { return fresh.read(fixture.root_versions[1], 0, false); }, fixture.historical);
                require(historical_future_refused,
                    "historical root accepted a later same-root revision");
            }
            if(hidden_chain) {
                const auto before = [&] {
                    auto txn = fresh.context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
                    return fresh.profile(txn.handle());
                }();
                auto input = observation(99, "");
                input.payload = am::ConversationEdited{fixture.selected, {"must not commit", {}}};
                const bool rejected = corruption_refused(
                    [&] { static_cast<void>(fresh.sink->import_observation(access(), input)); });
                require(rejected, "affected update trusted incomplete membership chain");
                require_current_page_equal(fresh.canonical_read(), fixture.current, "refused update leaked a canonical commit");
                auto txn = fresh.context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
                const auto after = fresh.profile(txn.handle());
                require(after.generation == before.generation && after.mapping_count == before.mapping_count &&
                    after.entry_count == before.entry_count && after.revision_count == before.revision_count &&
                    !fresh.get(txn.handle(), after, key(Kind::Published, 0, 0, before.generation + 1)),
                    "refused root-local update leaked canonical counters or publication");
                update_refused_without_commit = true;
            }
        }
        const bool publication_case = kind.rfind("publication-", 0) == 0 || kind == "uncoordinated-canonical-writer";
        const bool historical_case = kind == "same-root-future-revision";
        const bool expected_strict = !historical_case && kind != "hidden-chain-membership-removed";
        const bool expected_fresh = expected_strict && kind != "hidden-canonical-event";
        const bool expected_scrub = kind != "same-root-future-revision";
        require(warm_refused == publication_case && warm_hit == !publication_case &&
            strict_refused == expected_strict && fresh_refused == expected_fresh &&
            scrub_refused == expected_scrub,
            "root-local corruption detection differed from the declared freshness/coverage boundary");
        if(comma) std::cout << ',';
        comma = true;
        std::cout << "{\"kind\":\"" << kind << "\",\"strict_refused\":" << strict_refused
            << ",\"projection_fresh_refused\":" << fresh_refused << ",\"projection_warm_refused\":" << warm_refused
            << ",\"warm_cache_hit\":" << warm_hit << ",\"projection_scrub_refused\":" << scrub_refused
            << ",\"pinned_old_read_passed\":" << pinned_predecessor_ok
            << ",\"historical_future_refused\":" << historical_future_refused
            << ",\"affected_update_refused_without_commit\":" << update_refused_without_commit << '}';
    }
    std::cout << "],\"passed\":true}\n";
}
