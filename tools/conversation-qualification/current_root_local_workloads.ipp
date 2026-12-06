// Included inside root_local_experiment after RootLocal is defined. Run only on
// disposable copies of the oracle-verified 2048/edit8 preparation.
constexpr std::uint64_t kWriteFixtureRoots = 2048;
constexpr std::uint64_t kWriteFixtureEdits = 8;
constexpr std::uint64_t kWriteFixtureEntries = (kWriteFixtureEdits + 1) * kWriteFixtureRoots;
constexpr std::size_t kWriteFixtureSourceOffset = 1000000;
constexpr std::size_t kWriteProbeMaxOps = 128;
constexpr std::size_t kWriteProbePage = 32;

struct WriteProbeSample final {
    std::uint64_t root = 0;
    std::uint64_t entry = 0;
    std::uint64_t revision = 0;
    std::uint64_t generation = 0;
    std::uint64_t allocations = 0;
    std::uint64_t allocated_bytes = 0;
    std::uint64_t process_write_bytes = 0;
    std::uint64_t affected_roots = 0;
    std::uint64_t chain_entries = 0;
    std::uint64_t canonical_rows = 0;
    std::uint64_t derived_rows = 0;
    std::uint64_t derived_puts = 0;
    std::uint64_t derived_put_bytes = 0;
    double write_ms = 0;
    double post_read_ms = 0;
};

struct WriteProbeRoot final {
    am::EntryRef origin;
    am::EntryRef state;
    std::string text;
};

struct WriteProbeAllocationScope final {
    WriteProbeAllocationScope() {
        g_allocations = g_allocated_bytes = 0;
        g_count_allocations = true;
    }
    ~WriteProbeAllocationScope() { g_count_allocations = false; }
};

am::EntryRef write_fixture_ref(std::uint64_t entry, am::EventRevision revision = am::EventRevision{std::uint64_t{1}}) {
    return {conversation(), am::EntryId{entry}, revision};
}

am::ConversationEnvelope read_probe_exact(RootLocal& store, const am::EntryRef& ref, std::uint64_t generation) {
    auto result = store.sink->read_exact(access(), ref);
    require(result.status == am::ConversationReadStatus::Complete && result.records.size() == 1 &&
        result.commit_generation == generation && result.records.front().envelope.metadata.ref == ref,
        "write workload expected exact canonical revision at the selected generation");
    return std::move(result.records.front().envelope);
}

WriteProbeRoot write_fixture_root(RootLocal& store, std::uint64_t root) {
    // AuthoredReplay admits every root first, then whole-conversation edit
    // rounds in root order. Verify the sampled references outside all timers.
    const auto origin = write_fixture_ref(root);
    const auto head = write_fixture_ref(kWriteFixtureEdits * kWriteFixtureRoots + root);
    const auto original = read_probe_exact(store, origin, kWriteFixtureEntries + 1);
    const auto selected = read_probe_exact(store, head, kWriteFixtureEntries + 1);
    const auto* create = std::get_if<am::ConversationMessageCreated>(&std::get<am::ConversationPayload>(original.payload));
    const auto* edit = std::get_if<am::ConversationEdited>(&std::get<am::ConversationPayload>(selected.payload));
    const auto original_text = "root-" + std::to_string(root) + std::string(64, 'x');
    const auto expected_text = "edit-" + std::to_string(kWriteFixtureEdits - 1) + std::string(64, 'y');
    require(create && create->content.text == original_text && edit && edit->replacement.text == expected_text &&
        edit->affected == write_fixture_ref((kWriteFixtureEdits - 1) * kWriteFixtureRoots + root),
        "write workload requires the authored 2048/edit8 fixture");
    return {origin, head, expected_text};
}

template <typename Write>
am::ConversationWriteResult measure_probe_write(RootLocal& store, bool use_projection, WriteProbeSample& sample, Write write) {
    const auto bytes_before = written_bytes();
    auto result = [&] {
        const WriteProbeAllocationScope track;
        const auto start = Clock::now();
        auto value = write();
        sample.write_ms = elapsed_ms(start);
        return value;
    }();
    sample.process_write_bytes = written_bytes() - bytes_before;
    sample.allocations = g_allocations;
    sample.allocated_bytes = g_allocated_bytes;
    if(use_projection) {
        const auto& work = store.write_work;
        sample.affected_roots = work.roots;
        sample.chain_entries = work.chain_entries;
        sample.canonical_rows = work.canonical_rows;
        sample.derived_rows = work.derived_rows;
        sample.derived_puts = work.derived_puts;
        sample.derived_put_bytes = work.derived_put_bytes;
    }
    require(result.status == am::ConversationWriteStatus::Applied && result.ref.has_value(), "write workload refused");
    sample.entry = result.ref->entry.value();
    sample.revision = result.ref->revision.value();
    sample.generation = result.commit_generation;
    return result;
}

void measure_probe_post_read(RootLocal& store, bool use_projection, const WriteProbeRoot& expected, WriteProbeSample& sample) {
    // Each timed read starts at the modified root (including newly created tail
    // roots), so every sample actually observes the write it follows. A
    // separate runner measures ordinary first-page and complete pagination.
    const auto seek = expected.origin.entry.value() - 1;
    const auto start = Clock::now();
    const auto result = use_projection ? store.read(sample.generation, seek, false, kWriteProbePage) :
        store.canonical_read(sample.generation, seek, kWriteProbePage);
    sample.post_read_ms = elapsed_ms(start);
    require((result.status == am::ConversationReadStatus::Complete || result.status == am::ConversationReadStatus::Partial) &&
        result.commit_generation == sample.generation && !result.messages.empty(), "post-write Current refused or stale");
    const auto& message = result.messages.front();
    require(message.origin == expected.origin && message.state == expected.state &&
        message.content_ref == expected.state && message.status == am::ConversationMessageState::Live &&
        message.content && message.content->text == expected.text && message.content->attachments.empty(),
        "post-write Current returned the wrong root, revision or text");
}

void print_probe_samples(const char* name, const char* read_name, const std::vector<WriteProbeSample>& samples) {
    std::vector<double> writes, reads;
    writes.reserve(samples.size());
    reads.reserve(samples.size());
    for(const auto& item : samples) {
        writes.push_back(item.write_ms);
        reads.push_back(item.post_read_ms);
    }
    const auto print_times = [](const std::string& field, const std::vector<double>& values) {
        std::cout << ",\"" << field << "\":[";
        for(std::size_t i = 0; i < values.size(); ++i) {
            if(i) std::cout << ',';
            std::cout << values[i];
        }
        std::cout << ']';
    };
    print_times(std::string{name} + "_samples_ms", writes);
    print_times(std::string{read_name} + "_samples_ms", reads);
    std::cout << ",\"" << name << "_max_ms\":" << *std::max_element(writes.begin(), writes.end())
        << ",\"" << read_name << "_max_ms\":" << *std::max_element(reads.begin(), reads.end()) << ',';
    latency(name, writes); std::cout << ','; latency(read_name, reads);
    std::cout << ",\"" << name << "_work\":[";
    for(std::size_t i = 0; i < samples.size(); ++i) {
        if(i) std::cout << ',';
        const auto& item = samples[i];
        std::cout << "{\"root_entry\":" << item.root << ",\"entry\":" << item.entry
            << ",\"revision\":" << item.revision << ",\"generation\":" << item.generation
            << ",\"allocations\":" << item.allocations << ",\"allocated_bytes\":" << item.allocated_bytes
            << ",\"process_write_bytes\":" << item.process_write_bytes << ",\"affected_roots\":" << item.affected_roots
            << ",\"chain_entries\":" << item.chain_entries << ",\"root_local_canonical_rows\":" << item.canonical_rows
            << ",\"derived_rows\":" << item.derived_rows << ",\"derived_puts\":" << item.derived_puts
            << ",\"derived_put_bytes\":" << item.derived_put_bytes << '}';
    }
    std::cout << ']';
}

void write_probe(const std::string& path, std::size_t count, bool use_projection, const std::string& workload,
    std::uint64_t cache_bytes) {
    const bool is_create = workload == "create";
    const bool is_different_roots = workload == "different-roots";
    require(is_create || is_different_roots || workload == "long-chain", "unknown root-local write workload");
    require(count > 0 && count <= kWriteProbeMaxOps && cache_bytes <= 64 * kMiB, "write workload budget exceeded");

    RootLocal store(path, false, use_projection, cache_bytes);
    const auto live_before = store.live_pages();
    std::vector<WriteProbeRoot> roots;
    const auto touched = is_different_roots ? count : std::size_t{1};
    roots.reserve(touched);
    for(std::size_t i = 0; i < touched; ++i) roots.push_back(write_fixture_root(store, i + 1));

    std::uint64_t generation = kWriteFixtureEntries + 1;
    std::uint64_t admission_writes = 0, correction_writes = 0, derived_puts = 0, derived_put_bytes = 0;
    std::vector<WriteProbeSample> admissions(count), corrections(count);
    for(std::size_t i = 0; i < count; ++i) {
        auto& root = roots[is_different_roots ? i : 0];
        const auto text = "root-local-admission-" + std::to_string(i) + std::string(64, 'y');
        auto input = observation(kWriteFixtureSourceOffset + i, text);
        if(!is_create) input.payload = am::ConversationEdited{root.state, {text, {}}};
        auto& sample = admissions[i];
        const auto result = measure_probe_write(store, use_projection, sample, [&] {
            return store.sink->import_observation(access(), input);
        });
        require(*result.ref == write_fixture_ref(kWriteFixtureEntries + 1 + i) && sample.generation == ++generation,
            "write workload admission changed the expected allocation/frontier");
        if(!is_create) { root.state = *result.ref; root.text = text; }
        const WriteProbeRoot created{*result.ref, *result.ref, text};
        const auto& expected = is_create ? created : root;
        sample.root = expected.origin.entry.value();
        admission_writes += sample.process_write_bytes;
        derived_puts += sample.derived_puts;
        derived_put_bytes += sample.derived_put_bytes;
        measure_probe_post_read(store, use_projection, expected, sample);
    }

    for(std::size_t i = 0; i < count; ++i) {
        auto& root = roots[is_different_roots ? i : 0];
        const auto previous = root.origin.revision;
        auto envelope = read_probe_exact(store, root.origin, generation);
        const auto revision = am::EventRevision{previous.value() + 1};
        envelope.metadata.ref.revision = revision;
        auto& payload = std::get<am::ConversationMessageCreated>(std::get<am::ConversationPayload>(envelope.payload));
        payload.content.text = "root-local-correction-" + std::to_string(i) + std::string(64, 'x');
        auto& sample = corrections[i];
        const auto result = measure_probe_write(store, use_projection, sample, [&] {
            return store.sink->correct(access(), envelope, previous, "screen-correction");
        });
        require(*result.ref == write_fixture_ref(root.origin.entry.value(), revision) && sample.generation == ++generation,
            "write workload correction changed the expected identity/frontier");
        root.origin = *result.ref;
        sample.root = root.origin.entry.value();
        correction_writes += sample.process_write_bytes;
        derived_puts += sample.derived_puts;
        derived_put_bytes += sample.derived_put_bytes;
        measure_probe_post_read(store, use_projection, root, sample);
    }

    std::cout << "{\"mode\":\"projection-write\",\"interval\":2,\"publish\":" << use_projection
        << ",\"workload\":\"" << workload << "\",\"cache_capacity_bytes\":" << cache_bytes
        << ",\"post_read\":\"just-committed frontier after each write, page at affected root\""
        << ",\"read_policy\":\"" << (use_projection ? "projection" : "canonical") << '"'
        << ",\"page_size\":" << kWriteProbePage << ",\"initial_generation\":" << kWriteFixtureEntries + 1
        << ",\"final_generation\":" << generation << ",\"admission_process_write_bytes\":" << admission_writes
        << ",\"correction_process_write_bytes\":" << correction_writes << ",\"projection_put_rows\":" << derived_puts
        << ",\"projection_put_bytes\":" << derived_put_bytes << ",\"live_before_bytes\":" << live_before
        << ",\"live_after_bytes\":" << store.live_pages();
    print_probe_samples("admission", "post_admission_read", admissions);
    print_probe_samples("correction", "post_correction_read", corrections);
    std::cout << "}\n";
}
